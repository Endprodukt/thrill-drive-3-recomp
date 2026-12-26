// Nachbildung der P2IO-Platine samt serieller ACIO-Geräte (Lenkrad, Gurt).
// Antwortformate nach p2io.irx / konami_python2.irx, Geräteverhalten nach dem Python-2-Fork von PCSX2.
#include "td3_io.h"
#include "td3_outputs.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <vector>

namespace
{
    constexpr uint8_t kSync = 0xAA, kEscape = 0xFF;
    constexpr uint8_t kDipSwitch = 0x04; // wie im Emulator: Lenkradkalibrierung beim Start aus; sperrt auch die Kraftbefehle (wheelForceSet, td3_overrides.cpp)

    // ---- Eingaben ------------------------------------------------------------------------------
    // Bits im 32-Bit-Wort der Platine, 0 = gedrückt
    constexpr uint32_t kStart = 0x00000100, kGearDown = 0x00000200, kGearUp = 0x00000400;
    constexpr uint32_t kTest = 0x10000000, kCoin = 0x20000000, kService = 0x40000000;
    constexpr uint32_t kIdle = 0xF0FFFF80;

    constexpr auto kShortestPress = std::chrono::milliseconds(60); // damit kein kurzer Druck zwischen zwei Abfragen fällt

    struct Inputs
    {
        uint32_t bits = kIdle;
        uint16_t wheel = 0x8000, accel = 0, brake = 0; // Lenkrad: 0xFFFF = ganz links
    };

    std::mutex g_stateMutex;
    td3::CabinetState g_state;
    std::map<uint32_t, std::chrono::steady_clock::time_point> g_pressedUntil;
    uint16_t g_coins = 0;
    bool g_beltFastened = true;

    // Das Spiel ist auf den vollen Weg 0..0xFFFF mit der Mitte 0x8000 kalibriert (ensureCalibration, td3_overrides.cpp).
    Inputs readInputs()
    {
        const std::lock_guard lock(g_stateMutex);
        Inputs in;
        const auto now = std::chrono::steady_clock::now();
        for (const auto &[bit, until] : g_pressedUntil)
            if (now < until)
                in.bits &= ~bit;
        in.wheel = static_cast<uint16_t>(std::clamp(32768.0f - g_state.steer * 32767.0f, 0.0f, 65535.0f));
        // Prüfung des Lenkradmotors (Testmenü, Kalibrierung): das Spiel schickt Kräfte mit der Dämpfung 254 und erwartet,
        // dass das Lenkrad ihnen folgt. Wie im Emulator steht es dann dort, wohin die Kraft es drückt.
        const td3::WheelForce force = td3::wheelForce();
        if (force.damping == 254 && force.ageMs < 1500)
            in.wheel = static_cast<uint16_t>(std::clamp(32768.0f - float(force.torque) / 127.0f * 32767.0f, 0.0f, 65535.0f));
        in.accel = static_cast<uint16_t>(std::clamp(g_state.accel, 0.0f, 1.0f) * 65535.0f);
        in.brake = static_cast<uint16_t>(std::clamp(g_state.brake, 0.0f, 1.0f) * 65535.0f);
        return in;
    }

    // ---- Serielle Geräte -----------------------------------------------------------------------
    std::vector<uint8_t> g_serial; // Antworten, die das Spiel noch nicht abgeholt hat

    void queueEscaped(const std::vector<uint8_t> &data)
    {
        for (const uint8_t b : data)
        {
            if (b == kSync || b == kEscape)
                g_serial.push_back(kEscape), g_serial.push_back(static_cast<uint8_t>(~b));
            else
                g_serial.push_back(b);
        }
    }

    std::vector<uint8_t> versionReply(const char *product)
    {
        std::vector<uint8_t> r(44, 0);
        r[0] = 3, r[5] = 1, r[6] = 1;
        std::memcpy(&r[8], product, 4);
        std::memcpy(&r[12], "Oct 26 2005", 11);
        std::memcpy(&r[28], "13 : 55 : 03", 12);
        return r;
    }

    // Antwortdaten eines Geräts; Adresse 1 = Lenkrad, 2 = Gurt
    std::vector<uint8_t> deviceReply(uint8_t addr, uint16_t code)
    {
        if (addr == 0)
            return {2}; // Anzahl Geräte
        if (code == 0x0002)
            return versionReply(addr == 1 ? "HNDL" : "BELT");
        if (addr == 1 && code == 0x0120)
            return {0, 0, 0, 0};
        if (addr == 2 && code == 0x0111)
            return {0, 0, 0, 0};
        if (addr == 2 && code == 0x0113)
            return {0, 0, static_cast<uint8_t>(g_beltFastened ? 0 : 0xFF)};
        return {0};
    }

    void serialWrite(const uint8_t *tx, uint32_t size)
    {
        if (std::all_of(tx, tx + size, [](uint8_t b) { return b == kSync; }))
        {
            g_serial.insert(g_serial.end(), tx, tx + size);
            return;
        }
        std::vector<uint8_t> p; // Adresse, Code (2), Folgenummer, Länge, Daten, Prüfsumme
        for (uint32_t i = 0; i < size; ++i)
        {
            if (tx[i] == kSync)
                continue;
            if (tx[i] == kEscape && i + 1 < size)
                p.push_back(static_cast<uint8_t>(~tx[++i]));
            else
                p.push_back(tx[i]);
        }
        if (p.size() < 6 || p[0] > 2)
            return;
        std::vector<uint8_t> reply{static_cast<uint8_t>(p[0] | 0x80), p[1], p[2], p[3], 0};
        const auto data = deviceReply(p[0], static_cast<uint16_t>(p[1] << 8 | p[2]));
        reply[4] = static_cast<uint8_t>(data.size());
        reply.insert(reply.end(), data.begin(), data.end());
        uint8_t sum = 0;
        for (const uint8_t b : reply)
            sum = static_cast<uint8_t>(sum + b);
        reply.push_back(sum);
        g_serial.push_back(kSync);
        queueEscaped(reply);
    }

    uint32_t serialRead(uint8_t *rx, uint32_t max)
    {
        const uint32_t n = std::min<uint32_t>(max, static_cast<uint32_t>(g_serial.size()));
        std::copy_n(g_serial.begin(), n, rx);
        g_serial.erase(g_serial.begin(), g_serial.begin() + n);
        return n;
    }
}

namespace td3
{
    void setCabinetState(const CabinetState &state)
    {
        const std::lock_guard lock(g_stateMutex);
        const auto now = std::chrono::steady_clock::now();
        const auto press = [&](bool down, uint32_t bit) { if (down) g_pressedUntil[bit] = now + kShortestPress; };
        press(state.start, kStart);
        press(state.gearUp, kGearUp);
        press(state.gearDown, kGearDown);
        press(state.test, kTest);
        press(state.service, kService);
        press(state.coin, kCoin);
        if (state.coin && !g_state.coin)
            ++g_coins;
        if (state.beltAlways)
            g_beltFastened = true;
        else if (state.belt && !g_state.belt)
            g_beltFastened = !g_beltFastened;
        g_state = state;
    }

    bool beltFastened()
    {
        const std::lock_guard lock(g_stateMutex);
        return g_beltFastened;
    }

    namespace
    {
        std::mutex g_forceMutex;
        WheelForce g_force;
        std::chrono::steady_clock::time_point g_forceTime;
    }

    void setWheelForce(int torque, int shake, int period, int damping)
    {
        const std::lock_guard lock(g_forceMutex);
        g_force = {torque, shake, period, damping, 0};
        setOutput(Output::WheelMotor, torque);
        g_forceTime = std::chrono::steady_clock::now();
    }

    WheelForce wheelForce()
    {
        const std::lock_guard lock(g_forceMutex);
        WheelForce force = g_force;
        if (force.ageMs != INT64_MAX)
            force.ageMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - g_forceTime).count();
        return force;
    }

    int32_t p2ioCommand(uint32_t cmd, const uint8_t *in, uint8_t *out, const uint8_t *tx, uint32_t size, uint8_t *rx)
    {
        static std::mutex mutex;
        const std::lock_guard lock(mutex);

        uint8_t reply[0xC0] = {};
        const auto word = [&](uint32_t offset, uint32_t v) { std::memcpy(reply + offset, &v, 4); };
        const auto half = [&](uint32_t offset, uint16_t v) { std::memcpy(reply + offset, &v, 2); };
        const auto param = [&](uint32_t offset) { uint32_t v = 0; if (in) std::memcpy(&v, in + offset, 4); return v; };
        int32_t result = 0;

        switch (cmd)
        {
        case 0x00: // Platine bereit
            word(0, 1);
            break;
        case 0x01: // Kennung, Version, Datum von p2io.irx und konami_python2.irx
            std::memcpy(reply, "D44\0\1\6\4", 7);
            word(8, 20050112);
            word(12, 20050112);
            break;
        case 0x02: // nur Schalter
        case 0x04: // nur Analogwerte
        case 0x1A: // vollständiger Eingabebericht
        {
            const Inputs state = readInputs();
            uint8_t report[12] = {};
            std::memcpy(report, &state.bits, 4);
            std::memcpy(report + 4, &state.wheel, 2);
            std::memcpy(report + 6, &state.accel, 2);
            std::memcpy(report + 8, &state.brake, 2);
            if (cmd == 0x02)
                std::memcpy(reply, report + 1, 3);
            else if (cmd == 0x04)
                std::memcpy(reply, report + 4, 8);
            else
                std::memcpy(reply, report, 12);
            break;
        }
        case 0x05: // eingeworfene Münzen
        case 0x22:
            half(0, g_coins);
            break;
        case 0x06:
        case 0x07:
            reply[0] = kDipSwitch;
            break;
        case 0x12: // seriell lesen: Länge ist der Rückgabewert
            if (rx)
                result = static_cast<int32_t>(serialRead(rx, param(0x10)));
            word(0x3C, static_cast<uint32_t>(result));
            break;
        case 0x13: // seriell schreiben
            if (tx)
                serialWrite(tx, size);
            word(0, size);
            break;
        case 0x0D: // Lampe am Startknopf (LAMP CHECK: START): Nummer 1, an/aus
            if (param(0) == 1)
                setOutput(Output::Start, param(4) ? 1 : 0);
            break;
        case 0x0E: // Lampen links und rechts (LAMP CHECK: LEFT, RIGHT): Nummer 0 und 1, an/aus
            if (param(0) <= 1)
                setOutput(param(0) == 0 ? Output::Left : Output::Right, param(4) ? 1 : 0);
            break;
        default:
            break;
        }
        if (out)
            std::memcpy(out, reply, 0x3C); // so viel kopiert auch das Original
        return result;
    }
}
