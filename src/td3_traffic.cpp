#include "td3_traffic.h"
#include "ps2_runtime.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace td3
{
    namespace
    {
        // Eine Einheit sind 10 cm; das Spiel rechnet 30 Bilder je Sekunde.
        constexpr float kAppear = 7000.0f;     // in dieser Entfernung soll ein Auto erscheinen
        constexpr float kOnRoad = 300.0f;      // so weit neben einem Weg gehört ein Punkt noch zu dessen Straße
        constexpr float kCruise = 60.0f / 10.8f; // so weit fährt ein Auto je Bild (60 km/h, gemessen in allen drei Regionen)
        constexpr float kShortfall = 1000.0f;    // so weit darf ein Auto vorauseilen, dessen Weg für den ganzen Vorlauf zu kurz ist
        constexpr float kSlowestPlayer = 10.0f; // je Bild (108 km/h): wer steht oder schleicht, zählt für den Vorlauf so schnell

        // Je Strecke vier Listen zu 16 Byte (Name, Kopf, Sätze): Auslöser in 0 und 1, die Autos in 2
        constexpr uint32_t kLists = 0x4741a0, kCourse = 0x1eb83a0, kRecordSize = 0x120;
        constexpr uint32_t kPaths = 0x1eb94f4;                     // Wege des Verkehrs
        constexpr uint32_t kCarOfSlot = 0x1eb7ef8, kCars = 0x1ebf610; // Platz im Satz -> Auto (0x60 Byte, Bit 2: unterwegs)
        constexpr uint32_t kPlayer = 0x1ebf630;                    // Ort des eigenen Autos, dahinter der vom Bild davor
        constexpr uint32_t kArmed = 1u, kReleased = 0x40u;         // Zustand eines Satzes
        constexpr uint32_t kPlaceCall = 0x3f00e4;                  // Rücksprung, wenn das Spiel ein neues Auto auf den Weg stellt

        struct Point
        {
            float x, y, z;
        };
        struct OnPath
        {
            float aside = 1e9f, along = 0.0f, dx = 0.0f, dz = 0.0f;
        };
        struct Way // ein Weg, an dem die Auslösefläche liegt
        {
            uint32_t path;
            float along;
        };
        struct Car
        {
            uint32_t record, path;
            float start;
        };
        struct Trigger
        {
            uint32_t record;
            float radius;
            std::vector<Way> ways;
            std::vector<Car> cars;
        };

        std::atomic<bool> g_early{true};
        PS2Runtime::RecompiledFunction g_events = nullptr, g_spawn = nullptr, g_place = nullptr;
        std::vector<Trigger> g_triggers;
        uint32_t g_course = 0, g_cars = 0, g_paths = 0; // wofür g_triggers gilt
        uint32_t g_shiftedRecord = 0;          // dieses Auto kommt früher ...
        float g_shift = 0.0f, g_back = 0.0f;   // ... und so weit hinten; g_back gilt für das Auto, das gerade entsteht

        uint32_t word(const uint8_t *rdram, uint32_t a)
        {
            uint32_t v;
            std::memcpy(&v, rdram + (a & 0x01ffffffu), sizeof(v));
            return v;
        }

        float number(const uint8_t *rdram, uint32_t a)
        {
            const uint32_t v = word(rdram, a);
            float f;
            std::memcpy(&f, &v, sizeof(f));
            return f;
        }

        Point point(const uint8_t *rdram, uint32_t a) { return {number(rdram, a), number(rdram, a + 4), number(rdram, a + 8)}; }

        // Ein Weg: Nummer, Anzahl der Knoten (+8), Länge (+0x10), ab +0x40 je 32 Byte Ort und (+0x10) Strecke bis dorthin
        uint32_t pathCount(const uint8_t *rdram, uint32_t path) { return std::min(word(rdram, path + 8), 4096u); }

        std::vector<uint32_t> allPaths(const uint8_t *rdram, uint32_t base)
        {
            std::vector<uint32_t> out;
            for (uint32_t i = 0, n = std::min(word(rdram, base + 8), 512u); i < n; ++i)
                out.push_back(base + word(rdram, base + 0x10 + 4 * i));
            return out;
        }

        OnPath project(const uint8_t *rdram, uint32_t path, const Point &p)
        {
            OnPath best;
            for (uint32_t i = 1, n = pathCount(rdram, path); i < n; ++i)
            {
                const uint32_t node = path + 0x20 + 0x20 * i;
                const Point a = point(rdram, node), b = point(rdram, node + 0x20);
                const float dx = b.x - a.x, dz = b.z - a.z, length = dx * dx + dz * dz;
                if (length <= 0.0f)
                    continue;
                const float t = std::clamp(((p.x - a.x) * dx + (p.z - a.z) * dz) / length, 0.0f, 1.0f);
                const float height = p.y - a.y - (b.y - a.y) * t;
                const float aside = std::hypot(p.x - a.x - dx * t, p.z - a.z - dz * t) + (std::abs(height) > 100.0f ? std::abs(height) : 0.0f);
                if (aside >= best.aside)
                    continue;
                const float from = number(rdram, node + 0x10), to = number(rdram, node + 0x30), root = std::sqrt(length);
                best = {aside, from + (to - from) * t, dx / root, dz / root};
            }
            return best;
        }

        bool placeOnPath(const uint8_t *rdram, uint32_t path, float along, Point &out)
        {
            for (uint32_t i = 1, n = pathCount(rdram, path); i < n; ++i)
            {
                const uint32_t node = path + 0x20 + 0x20 * i;
                const float from = number(rdram, node + 0x10), to = number(rdram, node + 0x30);
                if (along < from || along > to || to <= from)
                    continue;
                const Point a = point(rdram, node), b = point(rdram, node + 0x20);
                const float t = (along - from) / (to - from);
                out = {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
                return true;
            }
            return false;
        }

        // Einmal je Strecke: welche Fläche gibt welche Autos frei, und an welchen Wegen liegt sie
        void readCourse(const uint8_t *rdram, uint32_t lists)
        {
            g_triggers.clear();
            const uint32_t carCount = word(rdram, word(rdram, lists + 0x24) + 8) / kRecordSize;
            const std::vector<uint32_t> paths = allPaths(rdram, g_paths);
            for (uint32_t list = 0; list < 2; ++list)
            {
                const uint32_t head = word(rdram, lists + 16 * list + 4), records = word(rdram, lists + 16 * list + 8);
                for (uint32_t i = 0, n = head && records ? word(rdram, head + 8) / kRecordSize : 0; i < n; ++i)
                {
                    const uint32_t record = records + kRecordSize * i;
                    if (word(rdram, record) != 0) // nur „OC ACTIVE“
                        continue;
                    const uint32_t shape = word(rdram, record + 4) >> 4 & 3;
                    Trigger trigger{record, shape == 0 || shape == 2 ? number(rdram, record + 0x50) : 0.0f, {}, {}};
                    int first = static_cast<int>(word(rdram, record + 0x10)), last = first;
                    if (first < 0)
                        first = static_cast<int>(word(rdram, record + 0x14)), last = static_cast<int>(word(rdram, record + 0x18));
                    for (int c = std::max(first, 0); c <= last && c < static_cast<int>(carCount); ++c)
                    {
                        const uint32_t car = g_cars + kRecordSize * c, node = word(rdram, car + 0x18);
                        const auto path = std::find_if(paths.begin(), paths.end(), [&](uint32_t p) { return word(rdram, p) == word(rdram, car + 0x14); });
                        if (word(rdram, car) != 1 || path == paths.end() || node >= pathCount(rdram, *path))
                            continue;
                        trigger.cars.push_back({car, *path, number(rdram, *path + 0x50 + 0x20 * node)});
                    }
                    if (trigger.cars.empty())
                        continue;
                    const Point centre = point(rdram, record + 0x30);
                    for (const uint32_t path : paths)
                        if (const OnPath at = project(rdram, path, centre); at.aside < kOnRoad)
                            trigger.ways.push_back({path, at.along});
                    if (!trigger.ways.empty())
                        g_triggers.push_back(std::move(trigger));
                }
            }
        }

        // Der Weg auf der Straße bis zur Fläche; negativ: sie liegt hinten oder an einer anderen Straße
        float distanceTo(const uint8_t *rdram, const Trigger &trigger, const Point &at, const Point &me, float dx, float dz)
        {
            for (const Way &way : trigger.ways)
            {
                const OnPath here = project(rdram, way.path, me);
                if (here.aside >= kOnRoad)
                    continue;
                const float ahead = way.along - here.along;
                return ahead * (dx * here.dx + dz * here.dz) > 0.0f ? std::abs(ahead) - trigger.radius : -1.0f;
            }
            // Kein Weg reicht bis hierher (Beginn eines Streckenteils): Luftlinie, wenn die Fläche geradeaus voraus liegt
            const float ax = at.x - me.x, az = at.z - me.z, straight = std::hypot(ax, az);
            return ax * dx + az * dz > 0.9f * straight * std::hypot(dx, dz) ? straight - trigger.radius : -1.0f;
        }

        // Höchstens ein Auto je Bild: das Spiel stellt es noch im selben Durchgang auf
        void releaseEarly(uint8_t *rdram, uint32_t gp)
        {
            g_shiftedRecord = 0;
            const uint32_t course = word(rdram, kCourse), lists = kLists + 64 * course;
            const uint32_t head = word(rdram, lists + 0x24), cars = word(rdram, lists + 0x28), paths = word(rdram, kPaths);
            if (!head || !cars || !paths)
            {
                g_cars = 0;
                return;
            }
            if (course != g_course || cars != g_cars || paths != g_paths)
            {
                g_course = course, g_cars = cars, g_paths = paths;
                readCourse(rdram, lists);
            }
            if (!g_early || word(rdram, gp - 0x698c) & 0x800) // im Verbund gibt das führende Auto den Verkehr für alle frei
                return;
            const Point me = point(rdram, kPlayer), before = point(rdram, kPlayer + 0x10);
            const float dx = me.x - before.x, dz = me.z - before.z, speed = std::hypot(dx, dz);
            if (speed < 1.0f)
                return;
            for (const Trigger &trigger : g_triggers)
            {
                const Point at = point(rdram, trigger.record + 0x30);
                if (!(word(rdram, trigger.record + 4) & kArmed) || std::hypot(at.x - me.x, at.z - me.z) > kAppear)
                    continue;
                const float ahead = distanceTo(rdram, trigger, at, me, dx, dz);
                if (ahead <= 0.0f)
                    continue;
                const float lead = kCruise * ahead / std::max(speed, kSlowestPlayer);
                for (const Car &car : trigger.cars)
                {
                    const uint32_t state = word(rdram, car.record + 4);
                    if (!(state & kArmed) || state & kReleased)
                        continue;
                    const float back = std::min(lead, car.start);
                    if (lead - back > kShortfall)
                        continue;
                    Point where;
                    if (!placeOnPath(rdram, car.path, car.start - back, where) || std::hypot(where.x - me.x, where.z - me.z) > kAppear)
                        continue;
                    // Fährt das Modell noch als anderes Auto herum, bleibt es beim Zeitpunkt des Spiels
                    const uint32_t slot = word(rdram, car.record + 0x10);
                    if (slot >= 0x40)
                        continue;
                    const int32_t model = static_cast<int32_t>(word(rdram, kCarOfSlot + 16 * slot));
                    if (model < 0 || word(rdram, kCars + 0x60 * model) & 2u)
                        continue;
                    const uint32_t released = state | kReleased;
                    std::memcpy(rdram + ((car.record + 4) & 0x01ffffffu), &released, sizeof(released));
                    g_shiftedRecord = car.record, g_shift = back;
                    return;
                }
            }
        }

        void events(uint8_t *rdram, R5900Context *ctx, PS2Runtime *rt)
        {
            releaseEarly(rdram, getRegU32(ctx, 28));
            g_events(rdram, ctx, rt);
        }

        // Ein Satz setzt sein Auto auf die Straße
        void spawn(uint8_t *rdram, R5900Context *ctx, PS2Runtime *rt)
        {
            g_back = getRegU32(ctx, 4) == g_shiftedRecord ? g_shift : 0.0f;
            g_spawn(rdram, ctx, rt);
        }

        // (Ziel, Weg, ..., f12: Strecke auf dem Weg, f13: seitlicher Versatz)
        void place(uint8_t *rdram, R5900Context *ctx, PS2Runtime *rt)
        {
            if (getRegU32(ctx, 31) == kPlaceCall)
                ctx->f[12] -= g_back;
            g_place(rdram, ctx, rt);
        }
    }

    void trafficConfigure(bool early) { g_early = early; }

    void installTraffic(PS2Runtime &rt)
    {
        g_events = rt.lookupFunction(0x37bf90);
        g_spawn = rt.lookupFunction(0x37c1c0);
        g_place = rt.lookupFunction(0x3eac20);
        rt.replaceFunction(0x37bf90, events);
        rt.replaceFunction(0x37c1c0, spawn);
        rt.replaceFunction(0x3eac20, place);
    }
}
