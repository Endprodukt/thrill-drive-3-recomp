#include "td3_textures.h"

#include "td3_settings.h"

#include "raylib.h"
#ifdef TD3_WEBP
#include "webp/decode.h"
#endif
#include "runtime/gs/gs_hd.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace td3
{
    namespace
    {
        namespace fs = std::filesystem;
        using Clock = std::chrono::steady_clock;

        struct Source // wo ein Bild eines Packs liegt
        {
            fs::path file;
            bool zipped = false;
            uint32_t header = 0; // im ZIP: Ort des Dateikopfs
            uint32_t packed = 0, size = 0;
            uint16_t method = 0;
        };
        struct Picture
        {
            uint32_t width = 0, height = 0;
            std::vector<uint32_t> pixels;
            GSHdBlocks blocks; // ein Bild, das schon BC7 ist (tex_<Hash>.dds): dann gibt es keine Pixel
            uint64_t used = 0;
            bool counted = false;
            size_t bytes() const { return pixels.size() * 4u + blocks.data.size(); }
        };
        struct Job
        {
            uint64_t hash = 0;
            uint32_t width = 0, height = 0;
            std::vector<uint32_t> pixels;
        };
        struct Pending // eine neue Textur wartet zwei Sekunden: zeigt sich ihre Stelle in der Zeit als Film, wird sie nicht geschrieben
        {
            uint64_t place = 0;
            Clock::time_point seen{};
            Job job;
        };
        struct Place // eine Stelle im Grafikspeicher: wechselt ihr Inhalt laufend, ist es ein Film
        {
            Clock::time_point since{}, last{};
            int changes = 0;
            bool moving = false;
        };

        constexpr size_t kCacheBytes = 1024u * 1024u * 1024u; // geladene Bilder der Packs
        constexpr uint32_t kLargest = 8192;
        constexpr size_t kMostJobs = 2000;

        std::mutex g_mutex; // alles Folgende bis zu den Zählern
        bool g_export = false, g_replace = false, g_started = false;
        fs::path g_root;
        std::unordered_map<uint64_t, Source> g_index;
        std::unordered_map<uint64_t, std::shared_ptr<Picture>> g_cache;
        size_t g_cacheBytes = 0;
        uint64_t g_use = 0;
        std::unordered_set<uint64_t> g_dumped;
        std::unordered_map<uint64_t, Place> g_places;
        std::deque<Pending> g_pending;
        std::unordered_set<uint64_t> g_pendingHashes;

        std::mutex g_jobMutex;
        std::condition_variable g_jobReady;
        std::deque<Job> g_jobs;
        bool g_writer = false;

        // Im Rennen gelesene Bilder der Packs (g_mutex): was gelesen werden soll und was gerade gelesen wird
        constexpr auto kWaitPerFrame = std::chrono::microseconds(2000); // so lange wartet ein Bild des Spiels höchstens darauf
        std::deque<uint64_t> g_loads;
        std::unordered_set<uint64_t> g_loading;
        std::condition_variable g_loadWanted, g_loaded;
        constexpr int kLoaders = 3; // so viele Threads lesen und entpacken zugleich
        bool g_loader = false, g_racing = false;
        std::chrono::microseconds g_waited{0};

        std::atomic<bool> g_active{false}; // einer der beiden Schalter ist an
        std::atomic<int> g_packPictures{0}, g_replaced{0}, g_exported{0}, g_known{0};

        // tex_<16 Hex-Ziffern>.png, .webp oder .dds, Groß- und Kleinschreibung egal
        bool hashOfName(std::string name, uint64_t &hash)
        {
            std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (name.size() < 24 || name.compare(0, 4, "tex_") != 0 || (name.compare(20, std::string::npos, ".png") != 0 && name.compare(20, std::string::npos, ".webp") != 0 && name.compare(20, std::string::npos, ".dds") != 0))
                return false;
            hash = 0;
            for (size_t i = 4; i < 20; ++i)
            {
                const char c = name[i];
                const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
                if (digit < 0)
                    return false;
                hash = (hash << 4) | static_cast<uint64_t>(digit);
            }
            return true;
        }

        std::string nameOfHash(uint64_t hash)
        {
            char name[32];
            std::snprintf(name, sizeof(name), "tex_%016llX.png", static_cast<unsigned long long>(hash));
            return name;
        }

        uint64_t hashPixels(uint32_t width, uint32_t height, const std::vector<uint32_t> &pixels)
        {
            uint64_t hash = 0xCBF29CE484222325ull ^ ((static_cast<uint64_t>(width) << 32) | height);
            for (const uint32_t pixel : pixels)
                hash = (hash ^ pixel) * 0x100000001B3ull;
            return hash ^ (hash >> 29);
        }

        std::vector<uint8_t> readPart(const fs::path &file, uint64_t from, size_t size)
        {
            std::vector<uint8_t> data(size);
            std::ifstream in(file, std::ios::binary);
            in.seekg(static_cast<std::streamoff>(from));
            in.read(reinterpret_cast<char *>(data.data()), static_cast<std::streamsize>(size));
            if (static_cast<size_t>(in.gcount()) != size)
                data.clear();
            return data;
        }

        template <typename T>
        T get(const std::vector<uint8_t> &data, size_t at)
        {
            T value{};
            if (at + sizeof(T) <= data.size())
                std::memcpy(&value, data.data() + at, sizeof(T));
            return value;
        }

        // Nur das Nötige des ZIP-Formats: das Verzeichnis am Ende, gespeicherte und mit Deflate gepackte Dateien
        void indexZip(const fs::path &file)
        {
            std::error_code ec;
            const uint64_t length = fs::file_size(file, ec);
            if (ec || length < 22)
                return;
            const size_t tailSize = static_cast<size_t>(std::min<uint64_t>(length, 65536u + 22u));
            const std::vector<uint8_t> tail = readPart(file, length - tailSize, tailSize);
            size_t end = tail.size() >= 22 ? tail.size() - 22 : 0;
            while (end && get<uint32_t>(tail, end) != 0x06054b50)
                --end;
            if (tail.empty() || get<uint32_t>(tail, end) != 0x06054b50)
                return;
            const uint32_t count = get<uint16_t>(tail, end + 10), size = get<uint32_t>(tail, end + 12), start = get<uint32_t>(tail, end + 16);
            const std::vector<uint8_t> directory = readPart(file, start, size);
            size_t at = 0;
            for (uint32_t i = 0; i < count && at + 46 <= directory.size() && get<uint32_t>(directory, at) == 0x02014b50; ++i)
            {
                const uint16_t nameLength = get<uint16_t>(directory, at + 28);
                Source source;
                source.file = file;
                source.zipped = true;
                source.method = get<uint16_t>(directory, at + 10);
                source.packed = get<uint32_t>(directory, at + 20);
                source.size = get<uint32_t>(directory, at + 24);
                source.header = get<uint32_t>(directory, at + 42);
                if (at + 46 + nameLength > directory.size())
                    return;
                std::string name(reinterpret_cast<const char *>(directory.data()) + at + 46, nameLength);
                name = name.substr(name.find_last_of('/') + 1);
                at += 46u + nameLength + get<uint16_t>(directory, at + 30) + get<uint16_t>(directory, at + 32);
                uint64_t hash = 0;
                if ((source.method == 0 || source.method == 8) && source.size && hashOfName(name, hash))
                    g_index.try_emplace(hash, std::move(source));
            }
        }

        size_t blocksSize(uint32_t width, uint32_t height)
        {
            return static_cast<size_t>((width + 3u) / 4u) * ((height + 3u) / 4u) * 16u;
        }

        // Lose Bilder gehen ZIP-Dateien vor; sonst gilt das zuerst gefundene (Namen in ihrer Reihenfolge).
        void scan()
        {
            g_index.clear();
            g_cache.clear();
            g_cacheBytes = 0;
            std::error_code ec;
            std::vector<fs::path> loose, zips;
            for (fs::recursive_directory_iterator it(g_root / "replace", fs::directory_options::skip_permission_denied, ec), last; !ec && it != last; it.increment(ec))
            {
                if (!it->is_regular_file(ec))
                    continue;
                std::string extension = it->path().extension().string();
                std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (extension == ".png" || extension == ".webp" || extension == ".dds")
                    loose.push_back(it->path());
                else if (extension == ".zip")
                    zips.push_back(it->path());
            }
            std::sort(loose.begin(), loose.end());
            std::sort(zips.begin(), zips.end());
            for (const fs::path &file : loose)
            {
                uint64_t hash = 0;
                if (hashOfName(file.filename().string(), hash))
                    g_index.try_emplace(hash, Source{file});
            }
            for (const fs::path &file : zips)
                indexZip(file);
            g_packPictures = static_cast<int>(g_index.size());
        }

        std::vector<uint8_t> readSource(const Source &source)
        {
            std::error_code ec;
            if (!source.zipped)
            {
                const uint64_t size = fs::file_size(source.file, ec);
                return ec || size > (256u << 20) ? std::vector<uint8_t>{} : readPart(source.file, 0, static_cast<size_t>(size));
            }
            const std::vector<uint8_t> header = readPart(source.file, source.header, 30);
            if (get<uint32_t>(header, 0) != 0x04034b50)
                return {};
            std::vector<uint8_t> data = readPart(source.file, static_cast<uint64_t>(source.header) + 30u + get<uint16_t>(header, 26) + get<uint16_t>(header, 28), source.packed);
            if (source.method == 0 || data.empty())
                return data;
            int size = 0;
            unsigned char *plain = DecompressData(data.data(), static_cast<int>(data.size()), &size);
            data.clear();
            if (plain && size == static_cast<int>(source.size))
                data.assign(plain, plain + size);
            MemFree(plain);
            return data;
        }

        // Eine DDS-Datei mit BC7 (tools/texbc7.py): die Blöcke aller Stufen, wie die Grafikkarte sie liest.
        // Alpha steht darin schon so, wie das Spiel rechnet.
        std::shared_ptr<Picture> loadBlocks(const std::vector<uint8_t> &file)
        {
            constexpr size_t kHeader = 4u + 124u + 20u;
            if (file.size() <= kHeader || std::memcmp(file.data() + 84, "DX10", 4) != 0)
                return nullptr;
            const uint32_t format = get<uint32_t>(file, 128);
            auto picture = std::make_shared<Picture>();
            GSHdBlocks &blocks = picture->blocks;
            blocks.height = get<uint32_t>(file, 12);
            blocks.width = get<uint32_t>(file, 16);
            blocks.levels = std::max<uint32_t>(get<uint32_t>(file, 28), 1u);
            if ((format != 98u && format != 99u) || !blocks.width || !blocks.height || blocks.width > kLargest || blocks.height > kLargest || blocks.levels > 14u)
                return nullptr;
            size_t size = 0;
            for (uint32_t level = 0; level < blocks.levels; ++level)
                size += blocksSize(std::max(1u, blocks.width >> level), std::max(1u, blocks.height >> level));
            if (file.size() - kHeader < size)
                return nullptr;
            blocks.data.assign(file.begin() + kHeader, file.begin() + kHeader + size);
            picture->width = blocks.width;
            picture->height = blocks.height;
            return picture;
        }

        // Das Bild füllt nur den linken oberen Teil einer größeren Textur: jede Stufe bekommt rechts und unten Blöcke dazu,
        // die ihren Rand fortsetzen.
        GSHdBlocks widened(const GSHdBlocks &from, uint32_t width, uint32_t height)
        {
            GSHdBlocks to;
            to.width = width;
            to.height = height;
            to.levels = from.levels;
            const uint8_t *row = from.data.data();
            for (uint32_t level = 0; level < from.levels; ++level)
            {
                const uint32_t across = (std::max(1u, from.width >> level) + 3u) / 4u, down = (std::max(1u, from.height >> level) + 3u) / 4u;
                const uint32_t fullAcross = (std::max(1u, width >> level) + 3u) / 4u, fullDown = (std::max(1u, height >> level) + 3u) / 4u;
                for (uint32_t y = 0; y < fullDown; ++y)
                {
                    const uint8_t *line = row + static_cast<size_t>(std::min(y, down - 1u)) * across * 16u;
                    for (uint32_t x = 0; x < fullAcross; ++x)
                        to.data.insert(to.data.end(), line + static_cast<size_t>(std::min(x, across - 1u)) * 16u, line + static_cast<size_t>(std::min(x, across - 1u)) * 16u + 16u);
                }
                row += static_cast<size_t>(across) * down * 16u;
            }
            return to;
        }

        std::shared_ptr<Picture> load(const Source &source)
        {
            const std::vector<uint8_t> file = readSource(source);
            if (file.empty())
                return nullptr;
            if (file.size() > 4 && std::memcmp(file.data(), "DDS ", 4) == 0)
                return loadBlocks(file);
            // Das Format nennt der Inhalt, nicht der Name
            Image image{};
            if (file.size() > 12 && std::memcmp(file.data(), "RIFF", 4) == 0 && std::memcmp(file.data() + 8, "WEBP", 4) == 0)
            {
#ifdef TD3_WEBP
                int width = 0, height = 0;
                if (uint8_t *rgba = WebPDecodeRGBA(file.data(), file.size(), &width, &height))
                {
                    image = GenImageColor(width, height, BLANK); // R8G8B8A8
                    if (image.data)
                        std::memcpy(image.data, rgba, static_cast<size_t>(width) * height * 4u);
                    WebPFree(rgba);
                }
#endif
            }
            else
            {
                image = LoadImageFromMemory(".png", file.data(), static_cast<int>(file.size()));
            }
            if (!image.data)
                return nullptr;
            ImageFormat(&image, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
            auto picture = std::make_shared<Picture>();
            if (image.data && image.width > 0 && image.height > 0 && image.width <= static_cast<int>(kLargest) && image.height <= static_cast<int>(kLargest))
            {
                picture->width = static_cast<uint32_t>(image.width);
                picture->height = static_cast<uint32_t>(image.height);
                picture->pixels.resize(static_cast<size_t>(image.width) * image.height);
                std::memcpy(picture->pixels.data(), image.data, picture->pixels.size() * 4u);
                // Alpha: 255 im Bild ist deckend, das Spiel rechnet mit 128
                for (uint32_t &pixel : picture->pixels)
                {
                    const uint32_t alpha = pixel >> 24;
                    pixel = (pixel & 0x00FFFFFFu) | ((alpha == 255u ? 128u : (alpha + 1u) / 2u) << 24);
                }
            }
            UnloadImage(image);
            return picture->pixels.empty() ? nullptr : picture;
        }

        auto keep(uint64_t hash, std::shared_ptr<Picture> picture)
        {
            g_cacheBytes += picture->bytes();
            picture->used = ++g_use;
            const auto cached = g_cache.emplace(hash, std::move(picture)).first;
            // Zu viel im Speicher: die am längsten nicht benutzten Bilder gehen wieder
            while (g_cacheBytes > kCacheBytes && g_cache.size() > 1)
            {
                auto oldest = g_cache.end();
                for (auto it = g_cache.begin(); it != g_cache.end(); ++it)
                    if (it != cached && (oldest == g_cache.end() || it->second->used < oldest->second->used))
                        oldest = it;
                if (oldest == g_cache.end())
                    break;
                g_cacheBytes -= oldest->second->bytes();
                g_cache.erase(oldest);
            }
            return cached;
        }

        void loadJobs()
        {
            std::unique_lock lock(g_mutex);
            for (;;)
            {
                g_loadWanted.wait(lock, [] { return !g_loads.empty(); });
                const uint64_t hash = g_loads.front();
                g_loads.pop_front();
                const auto source = g_index.find(hash);
                std::shared_ptr<Picture> picture;
                if (source != g_index.end())
                {
                    const Source from = source->second;
                    lock.unlock();
                    picture = load(from);
                    lock.lock();
                }
                g_loading.erase(hash);
                if (g_index.count(hash) && !g_cache.count(hash)) // (sonst wurde der Ordner inzwischen neu eingelesen)
                {
                    if (picture)
                        keep(hash, std::move(picture));
                    else
                        g_index.erase(hash); // nicht lesbar: nicht bei jedem Laden wieder versuchen
                }
                g_loaded.notify_all();
                GSHdTexturesArrived();
            }
        }

        std::shared_ptr<Picture> replacement(uint64_t hash, std::unique_lock<std::mutex> &lock)
        {
            const auto source = g_index.find(hash);
            if (source == g_index.end())
                return nullptr;
            auto cached = g_cache.find(hash);
            if (cached == g_cache.end() && !g_racing)
            {
                std::shared_ptr<Picture> picture = load(source->second);
                if (!picture)
                {
                    g_index.erase(source); // nicht lesbar: nicht bei jedem Laden wieder versuchen
                    return nullptr;
                }
                cached = keep(hash, std::move(picture));
            }
            else if (cached == g_cache.end())
            {
                if (g_loading.insert(hash).second)
                {
                    g_loads.push_back(hash);
                    if (!g_loader)
                    {
                        g_loader = true;
                        for (int i = 0; i < kLoaders; ++i)
                            std::thread(loadJobs).detach();
                    }
                    g_loadWanted.notify_one();
                }
                // Kleine Bilder sind gleich da: darauf wartet das Spiel kurz, damit möglichst nichts später erscheint
                if (g_waited < kWaitPerFrame)
                {
                    const auto from = Clock::now();
                    g_loaded.wait_for(lock, kWaitPerFrame - g_waited, [hash] { return g_cache.count(hash) != 0 || g_index.count(hash) == 0; });
                    g_waited += std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - from);
                }
                cached = g_cache.find(hash);
                if (cached == g_cache.end())
                {
                    if (g_index.count(hash))
                        GSHdAskAgain();
                    return nullptr;
                }
            }
            cached->second->used = ++g_use;
            if (!cached->second->counted)
            {
                cached->second->counted = true;
                ++g_replaced;
            }
            return cached->second;
        }

        void writeJobs(fs::path folder)
        {
            for (;;)
            {
                Job job;
                {
                    std::unique_lock lock(g_jobMutex);
                    g_jobReady.wait(lock, [] { return !g_jobs.empty(); });
                    job = std::move(g_jobs.front());
                    g_jobs.pop_front();
                }
                // Alpha: das Spiel rechnet mit 128 als deckend, im Bild steht 255. Mehr als 128 (heller als die Textur) gibt es im PNG nicht.
                bool above = false;
                for (uint32_t &pixel : job.pixels)
                {
                    const uint32_t alpha = pixel >> 24;
                    above = above || alpha > 128u;
                    pixel = (pixel & 0x00FFFFFFu) | ((alpha >= 128u ? 255u : alpha * 2u) << 24);
                }
                Image image{job.pixels.data(), static_cast<int>(job.width), static_cast<int>(job.height), 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
                int size = 0;
                unsigned char *png = ExportImageToMemory(image, ".png", &size);
                if (!png || size <= 0)
                {
                    MemFree(png);
                    continue;
                }
                std::error_code ec;
                fs::create_directories(folder, ec);
                const std::string name = nameOfHash(job.hash);
                const fs::path target = folder / name, part = folder / (name + ".part");
                {
                    std::ofstream out(part, std::ios::binary);
                    out.write(reinterpret_cast<const char *>(png), size);
                }
                MemFree(png);
                fs::rename(part, target, ec);
                if (ec)
                    continue;
                std::ofstream list(folder / "pictures.txt", std::ios::app);
                list << name << '\t' << job.width << 'x' << job.height << (above ? "\talpha above opaque" : "") << '\n';
                ++g_exported;
                ++g_known;
            }
        }

        // Ein Film, bis fünf Sekunden Ruhe ist: mehr als zwölf nie gesehene Inhalte an einer Stelle in zwei Sekunden. Bewegte
        // Texturen des Spiels (Blinkpfeile, Lampen) wechseln langsamer oder zwischen wenigen Bildern und kommen heraus.
        bool moving(uint64_t place)
        {
            const Clock::time_point now = Clock::now();
            Place &p = g_places[place];
            if (p.moving && now - p.last > std::chrono::seconds(5))
                p = {};
            if (now - p.since > std::chrono::seconds(2))
            {
                p.since = now;
                p.changes = 0;
            }
            p.last = now;
            if (++p.changes > 12)
                p.moving = true;
            return p.moving;
        }

        // Gibt wartende Texturen zum Schreiben frei, deren Stelle zwei Sekunden lang kein Film geworden ist.
        void releasePending()
        {
            const Clock::time_point now = Clock::now();
            while (!g_pending.empty() && now - g_pending.front().seen > std::chrono::seconds(2))
            {
                Pending pending = std::move(g_pending.front());
                g_pending.pop_front();
                g_pendingHashes.erase(pending.job.hash);
                const auto place = g_places.find(pending.place);
                if (place != g_places.end() && place->second.moving)
                    continue;
                std::lock_guard jobs(g_jobMutex);
                if (g_jobs.size() >= kMostJobs || !g_dumped.insert(pending.job.hash).second)
                    continue;
                g_jobs.push_back(std::move(pending.job));
                if (!g_writer)
                {
                    g_writer = true;
                    std::thread(writeJobs, g_root / "dump").detach();
                }
                g_jobReady.notify_one();
            }
        }

        // Der linke obere Teil eines Bildes
        std::vector<uint32_t> cut(const std::vector<uint32_t> &pixels, uint32_t width, uint32_t partWidth, uint32_t partHeight)
        {
            std::vector<uint32_t> part(static_cast<size_t>(partWidth) * partHeight);
            for (uint32_t y = 0; y < partHeight; ++y)
                std::copy_n(pixels.data() + static_cast<size_t>(y) * width, partWidth, part.data() + static_cast<size_t>(y) * partWidth);
            return part;
        }

        void filter(uint64_t place, uint32_t &width, uint32_t &height, std::vector<uint32_t> &pixels, GSHdBlocks &blocks)
        {
            if (!g_active.load(std::memory_order_relaxed) || pixels.empty())
                return;
            // Ein Vollbild (640x480): die Textur ist als 1024x512 angemeldet, ihr Puffer aber nur 640 breit. Rechts davon steht
            // dann die nächste Zeile, unter dem Bild beliebiger Speicher. Gezählt wird nur das Bild selbst, so bleibt der Name gleich.
            const uint32_t bufferWidth = static_cast<uint32_t>((place >> 14) & 0x3Fu) * 64u;
            uint32_t partWidth = width, partHeight = height;
            std::vector<uint32_t> part;
            if (bufferWidth && bufferWidth < width)
            {
                partWidth = bufferWidth;
                partHeight = std::min(height, bufferWidth * 3u / 4u);
                part = cut(pixels, width, partWidth, partHeight);
            }
            uint64_t hash = hashPixels(partWidth, partHeight, part.empty() ? pixels : part);
            std::unique_lock lock(g_mutex);
            // Ein Bild 256x192 in einer Textur 256x256 (Hintergrund des Abspanns) ist am Puffer nicht zu erkennen: gibt es für die
            // ganze Textur nichts, gilt ein Bild im Pack mit dem Namen des oberen Teils.
            if (part.empty() && g_replace && width == 256 && height == 256 && !g_index.empty() && !g_index.count(hash))
            {
                std::vector<uint32_t> upper = cut(pixels, width, 256, 192);
                const uint64_t upperHash = hashPixels(256, 192, upper);
                if (g_index.count(upperHash))
                {
                    part = std::move(upper);
                    partHeight = 192;
                    hash = upperHash;
                }
            }
            if (g_export)
            {
                if (moving(place))
                {
                    for (auto it = g_pending.begin(); it != g_pending.end();)
                    {
                        if (it->place == place)
                        {
                            g_pendingHashes.erase(it->job.hash);
                            it = g_pending.erase(it);
                        }
                        else
                        {
                            ++it;
                        }
                    }
                }
                else if (!g_dumped.count(hash) && g_pendingHashes.insert(hash).second)
                {
                    g_pending.push_back({place, Clock::now(), {hash, partWidth, partHeight, part.empty() ? pixels : part}});
                }
                releasePending();
            }
            if (g_replace)
            {
                if (const std::shared_ptr<Picture> picture = replacement(hash, lock))
                {
                    if (!picture->blocks.data.empty())
                    {
                        // Schon BC7: die Pixel des Spiels bleiben stehen, für eine Grafikkarte, die das nicht liest
                        const uint32_t fullWidth = static_cast<uint32_t>(static_cast<uint64_t>(picture->width) * width / partWidth);
                        const uint32_t fullHeight = static_cast<uint32_t>(static_cast<uint64_t>(picture->height) * height / partHeight);
                        if (part.empty())
                            blocks = picture->blocks;
                        else if (fullWidth <= 2u * kLargest && fullHeight <= 2u * kLargest)
                            blocks = widened(picture->blocks, fullWidth, fullHeight);
                    }
                    else if (part.empty())
                    {
                        width = picture->width;
                        height = picture->height;
                        pixels = picture->pixels;
                    }
                    else
                    {
                        // Das Bild füllt denselben Anteil der Textur wie das Original; der Rest setzt seinen Rand fort
                        const uint32_t fullWidth = static_cast<uint32_t>(static_cast<uint64_t>(picture->width) * width / partWidth);
                        const uint32_t fullHeight = static_cast<uint32_t>(static_cast<uint64_t>(picture->height) * height / partHeight);
                        if (fullWidth <= 2u * kLargest && fullHeight <= 2u * kLargest)
                        {
                            std::vector<uint32_t> full(static_cast<size_t>(fullWidth) * fullHeight);
                            for (uint32_t y = 0; y < fullHeight; ++y)
                            {
                                const uint32_t *from = picture->pixels.data() + static_cast<size_t>(std::min(y, picture->height - 1)) * picture->width;
                                uint32_t *to = full.data() + static_cast<size_t>(y) * fullWidth;
                                std::copy(from, from + picture->width, to);
                                std::fill(to + picture->width, to + fullWidth, from[picture->width - 1]);
                            }
                            width = fullWidth;
                            height = fullHeight;
                            pixels = std::move(full);
                        }
                    }
                }
            }
        }
    }

    namespace
    {
        // Im Regen lässt das Spiel Fenster und Straßenlampen dunkel; der Vulkan-Renderer schaltet sie hiermit ein.
        struct LitWindow
        {
            uint64_t texture;
            uint8_t area[7]; // Rechteck in 255steln, Farbe
            uint8_t kind;    // 0 = Fenster, 1 = Lampenkopf, 2 = Fenster, das die Textur schon hell zeigt
        };
        constexpr LitWindow kLitWindows[] = {
#include "td3_windows.h"
        };

        std::vector<GSHdLitArea> litAreas(uint32_t width, uint32_t height, const std::vector<uint32_t> &pixels)
        {
            std::vector<GSHdLitArea> areas;
            if (width > 256u || height > 256u || pixels.empty())
                return areas;
            const uint64_t hash = hashPixels(width, height, pixels);
            for (const LitWindow &w : kLitWindows)
                if (w.texture == hash)
                    areas.push_back({w.area[0] / 255.0f, w.area[1] / 255.0f, w.area[2] / 255.0f, w.area[3] / 255.0f, {w.area[4], w.area[5], w.area[6]}, w.kind == 1, w.kind == 2});
            return areas;
        }
    }

    void texturesInit()
    {
        std::lock_guard lock(g_mutex);
        if (g_started)
            return;
        g_started = true;
        std::error_code ec;
        g_root = fs::absolute(fs::path(settingsPath()), ec).parent_path() / "textures";
        // Was schon exportiert ist, wird nicht noch einmal geschrieben
        for (fs::directory_iterator it(g_root / "dump", ec), last; !ec && it != last; it.increment(ec))
        {
            uint64_t hash = 0;
            if (hashOfName(it->path().filename().string(), hash))
                g_dumped.insert(hash);
        }
        g_known = static_cast<int>(g_dumped.size());
        fs::create_directories(g_root / "replace", ec); // damit man sieht, wohin ein Pack gehört
        GSHdSetTextureFilter(filter);
        GSHdSetLitAreas(litAreas);
    }

    void texturesConfigure(bool exportTextures, bool usePacks)
    {
        std::lock_guard lock(g_mutex);
        if (!g_started || (exportTextures == g_export && usePacks == g_replace))
            return;
        const bool reload = usePacks != g_replace;
        g_export = exportTextures;
        g_replace = usePacks;
        if (!g_export)
        {
            g_pending.clear();
            g_pendingHashes.clear();
        }
        if (reload && usePacks)
            scan();
        g_active = g_export || g_replace;
        // Ersatz an oder aus: alle Texturen neu. Export an: auch, damit schon geladene Texturen mit herauskommen.
        GSHdReloadTextures();
    }

    void texturesFrame(bool racing)
    {
        if (!g_active.load(std::memory_order_relaxed))
            return;
        std::lock_guard lock(g_mutex);
        g_racing = racing;
        g_waited = std::chrono::microseconds(0);
        if (g_export)
            releasePending();
    }

    void texturesRescan()
    {
        std::lock_guard lock(g_mutex);
        if (!g_started || !g_replace)
            return;
        scan();
        GSHdReloadTextures();
    }

    TextureStats textureStats()
    {
        return {g_packPictures.load(), g_replaced.load(), g_exported.load(), g_known.load()};
    }

    std::string texturesFolder()
    {
        std::lock_guard lock(g_mutex);
        return g_root.string();
    }
}
