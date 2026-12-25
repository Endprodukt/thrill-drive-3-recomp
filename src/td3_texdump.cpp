#include "td3_texdump.h"

#include "td3_settings.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC // raylib und der Launcher bringen dieselben Funktionen mit
#include "stb_image_write.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#include <vector>

namespace td3
{
    namespace
    {
        namespace fs = std::filesystem;
        using Bytes = std::vector<uint8_t>;

        struct View // ein Stück einer Datei, mit geprüften Zugriffen
        {
            const uint8_t *data = nullptr;
            size_t size = 0;

            View part(size_t offset, size_t length) const
            {
                if (offset > size || length > size - offset)
                    throw std::runtime_error("cut off");
                return {data + offset, length};
            }
            View from(size_t offset) const { return part(offset, size - std::min(offset, size)); }
            uint8_t u8(size_t offset) const { return part(offset, 1).data[0]; }
            uint16_t u16(size_t offset) const { return static_cast<uint16_t>(u8(offset) | (u8(offset + 1) << 8)); }
            uint32_t u32(size_t offset) const { return u16(offset) | (static_cast<uint32_t>(u16(offset + 2)) << 16); }
            uint64_t u64(size_t offset) const { return u32(offset) | (static_cast<uint64_t>(u32(offset + 4)) << 32); }
            bool starts(const char *magic) const { return size >= 4 && std::memcmp(data, magic, 4) == 0; }
        };
        struct Picture
        {
            uint32_t width = 0, height = 0;
            std::vector<uint32_t> pixels; // wie im Grafikspeicher: R im untersten Byte, Alpha 128 deckend
        };

        std::mutex g_mutex;
        TextureDumpState g_state;

        // Farbtabelle: vier Bytes je Farbe mit Alpha oder drei ohne. CSM1: die Blöcke 8-15 und 16-23 sind vertauscht.
        std::vector<uint32_t> palette(View raw, bool csm1, size_t bytes)
        {
            std::vector<uint32_t> colours(raw.size / bytes);
            for (size_t i = 0; i < colours.size(); ++i)
            {
                const uint8_t *c = raw.data + i * bytes;
                colours[i] = c[0] | (c[1] << 8) | (c[2] << 16) | (static_cast<uint32_t>(bytes == 4 ? c[3] : 128u) << 24);
            }
            if (csm1 && colours.size() == 256)
            {
                std::vector<uint32_t> sorted(256);
                for (uint32_t i = 0; i < 256; ++i)
                    sorted[i] = colours[(i & ~0x18u) | ((i & 8u) << 1) | ((i & 16u) >> 1)];
                colours = std::move(sorted);
            }
            return colours;
        }

        Picture indexed(View pixels, const std::vector<uint32_t> &colours, uint32_t width, uint32_t height, int bits)
        {
            Picture picture{width, height, std::vector<uint32_t>(static_cast<size_t>(width) * height)};
            const size_t count = picture.pixels.size();
            if (!count || count > 4096u * 4096u || pixels.size < (bits == 4 ? (count + 1) / 2 : count))
                throw std::runtime_error("cut off");
            for (size_t i = 0; i < count; ++i)
            {
                const uint32_t index = bits == 4 ? (pixels.data[i / 2] >> ((i & 1) * 4)) & 15u : pixels.data[i];
                if (index >= colours.size())
                    throw std::runtime_error("palette");
                picture.pixels[i] = colours[index];
            }
            return picture;
        }

        // TEX: ein Upload-Paket für den Grafikchip (GIF-Tag, vier Register, Bilddaten), dazu die Farbtabelle
        Picture tex(View d)
        {
            const uint32_t psm = d.u32(16), clut = d.u32(24), image = d.u32(40);
            const int bits = psm == 0x13 ? 8 : psm == 0x14 ? 4 : 0;
            if (!bits)
                throw std::runtime_error("format");
            uint64_t trxreg = 0, bitblt = 0;
            for (int i = 0; i < 4; ++i)
            {
                const uint8_t reg = d.u8(image + 24 + 16 * i);
                const uint64_t value = d.u64(image + 16 + 16 * i);
                if (reg == 0x52)
                    trxreg = value;
                if (reg == 0x50)
                    bitblt = value;
            }
            if (((bitblt >> 56) & 0x3F) != psm)
                throw std::runtime_error("converted upload");
            // Die Längenangaben der Pakete stimmen nicht immer (zu kurz oder zu lang); Bild und benutzte Farben sind vollständig da
            const View table = d.from(clut + 0x60);
            const std::vector<uint32_t> colours = palette(table.part(0, std::min<size_t>(table.size & ~size_t{3}, bits == 8 ? 1024 : 64)), true, 4);
            const View rest = d.from(image + 0x60);
            return indexed(rest, colours, trxreg & 0xFFF, (trxreg >> 32) & 0xFFF, bits);
        }

        Picture tim2(View d)
        {
            const uint32_t imageSize = d.u32(24);
            const uint16_t head = d.u16(28);
            const uint8_t clutType = d.u8(34), imageType = d.u8(35);
            const uint32_t width = d.u16(36), height = d.u16(38);
            const View body = d.from(16 + head);
            const size_t count = static_cast<size_t>(width) * height;
            if (imageType == 3 || imageType == 2)
            {
                const size_t bytes = imageType == 3 ? 4 : 3;
                if (!count || count > 4096u * 4096u || body.size < count * bytes)
                    throw std::runtime_error("cut off");
                Picture picture{width, height, palette(body.part(0, count * bytes), false, bytes)};
                return picture;
            }
            const size_t bytes = (clutType & 0x3F) == 2 ? 3 : (clutType & 0x3F) == 3 ? 4 : 0;
            const int bits = imageType == 4 ? 4 : imageType == 5 ? 8 : 0;
            if (!bytes || !bits)
                throw std::runtime_error("format");
            return indexed(body, palette(body.part(imageSize, bytes << bits), !(clutType & 0x80), bytes), width, height, bits);
        }

        // Der Name, den das Spiel einer Textur gibt: td3_textures.cpp, hashPixels
        uint64_t gameHash(const Picture &p)
        {
            uint64_t hash = 0xCBF29CE484222325ull ^ ((static_cast<uint64_t>(p.width) << 32) | p.height);
            for (const uint32_t pixel : p.pixels)
                hash = (hash ^ pixel) * 0x100000001B3ull;
            return hash ^ (hash >> 29);
        }

        void append(void *context, void *data, int size)
        {
            Bytes &out = *static_cast<Bytes *>(context);
            out.insert(out.end(), static_cast<uint8_t *>(data), static_cast<uint8_t *>(data) + size);
        }

        bool writePng(const fs::path &target, Picture picture, bool &above)
        {
            for (uint32_t &pixel : picture.pixels) // im Bild ist 255 deckend, im Spiel 128
            {
                const uint32_t alpha = pixel >> 24;
                above = above || alpha > 128u;
                pixel = (pixel & 0x00FFFFFFu) | ((alpha >= 128u ? 255u : alpha * 2u) << 24);
            }
            Bytes png;
            if (!stbi_write_png_to_func(append, &png, static_cast<int>(picture.width), static_cast<int>(picture.height), 4, picture.pixels.data(),
                                        static_cast<int>(picture.width) * 4))
                return false;
            fs::path part = target;
            part += ".part";
            {
                std::ofstream out(part, std::ios::binary);
                out.write(reinterpret_cast<const char *>(png.data()), static_cast<std::streamsize>(png.size()));
                if (!out)
                    return false;
            }
            std::error_code ec;
            fs::rename(part, target, ec);
            return !ec;
        }

        struct Dump
        {
            fs::path out;
            std::unordered_map<uint64_t, std::vector<std::string>> lines; // Name -> Größe, Vermerk, Quellen
            std::set<std::pair<std::string, uint64_t>> placed; // (Ordner, Textur) schon geschrieben
            std::map<std::string, std::vector<uint64_t>> films;
            int failed = 0;

            void picture(const std::string &source, const std::string &film, const Picture &p)
            {
                const uint64_t hash = gameHash(p);
                char name[32];
                std::snprintf(name, sizeof(name), "tex_%016llX.png", static_cast<unsigned long long>(hash));
                std::vector<std::string> &line = lines[hash];
                const bool isNew = line.empty();
                if (isNew)
                    line.push_back(std::to_string(p.width) + "x" + std::to_string(p.height));
                if (placed.insert({film, hash}).second)
                {
                    const fs::path folder = film.empty() ? out : out / "video" / film;
                    std::error_code ec;
                    fs::create_directories(folder, ec);
                    bool above = false;
                    if (!fs::exists(folder / name, ec) && !writePng(folder / name, p, above))
                        ++failed;
                    if (isNew && above)
                        line.push_back("alpha above opaque");
                }
                line.push_back(source);
                if (!film.empty())
                    films[film].push_back(hash);
                if (isNew)
                {
                    std::lock_guard lock(g_mutex);
                    g_state.textures = static_cast<int>(lines.size());
                }
            }

            void leaves(View d, const std::string &source, const std::string &film)
            {
                const uint32_t count = d.u32(16);
                for (uint32_t i = 0; i < count; ++i)
                {
                    const uint32_t offset = d.u32(20 + 8 * i), size = d.u32(24 + 8 * i) & 0xFFFFFFu;
                    if (!size || offset > d.size || size > d.size - offset)
                        continue;
                    const View part = d.part(offset, size);
                    char number[8];
                    std::snprintf(number, sizeof(number), "_%02u", i);
                    const std::string name = source + number;
                    try
                    {
                        if (part.starts("BD1\x02"))
                            leaves(part, name, film);
                        else if (part.starts("TEX\xA5"))
                            picture(name, film, tex(part));
                        else if (part.starts("TIM2"))
                            picture(name, film, tim2(part));
                    }
                    catch (const std::exception &)
                    {
                        ++failed;
                    }
                }
            }

            void archive(const fs::path &file)
            {
                Bytes bytes;
                {
                    std::ifstream in(file, std::ios::binary | std::ios::ate);
                    const std::streamoff size = in.tellg();
                    if (size <= 0)
                        return;
                    bytes.resize(static_cast<size_t>(size));
                    in.seekg(0);
                    in.read(reinterpret_cast<char *>(bytes.data()), size);
                }
                const View d{bytes.data(), bytes.size()};
                const std::string stem = file.stem().string();
                const uint32_t count = d.u32(4), names = d.u32(8 + 8 * static_cast<size_t>(count));
                for (uint32_t i = 0; i < count; ++i)
                {
                    const uint32_t offset = d.u32(8 + 8 * i), size = d.u32(12 + 8 * i);
                    if (offset > d.size || size > d.size - offset)
                        continue;
                    const View entry = d.part(offset, size);
                    if (!entry.starts("BD1\x02"))
                        continue;
                    const View raw = d.part(names + 48 * static_cast<size_t>(i), 32);
                    std::string name(reinterpret_cast<const char *>(raw.data), strnlen(reinterpret_cast<const char *>(raw.data), 32));
                    name = name.substr(0, name.rfind('.'));
                    // Filme: Vorspann und Streckenfilme (je Region und Sprache), nummerierte Dateien sd_..._000 und folgende
                    std::string film;
                    const size_t n = name.size();
                    if (stem == "system" && n > 4 && name[n - 4] == '_' && std::all_of(name.end() - 3, name.end(), [](unsigned char c) { return c >= '0' && c <= '9'; }) &&
                        (name.rfind("sd_open_demo_", 0) == 0 || name.rfind("sd_cd_", 0) == 0))
                        film = name.substr(0, n - 4);
                    try
                    {
                        leaves(entry, stem + "/" + name, film);
                    }
                    catch (const std::exception &)
                    {
                        ++failed;
                    }
                }
            }
        };

        void run(fs::path root)
        {
            std::string message;
            try
            {
                const fs::path data = root / "data" / "game" / "data";
                std::vector<fs::path> archives;
                std::error_code ec;
                for (fs::directory_iterator it(data, ec), end; !ec && it != end; it.increment(ec))
                    if (it->path().extension() == ".afs")
                        archives.push_back(it->path());
                std::sort(archives.begin(), archives.end());
                if (archives.empty())
                    throw std::runtime_error("The game data is not there yet: start the game once first.");
                Dump dump;
                dump.out = root / "textures" / "dump";
                fs::create_directories(dump.out, ec);
                for (const fs::path &archive : archives)
                    dump.archive(archive);
                {
                    std::vector<std::string> rows;
                    for (const auto &[hash, line] : dump.lines)
                    {
                        char name[32];
                        std::snprintf(name, sizeof(name), "tex_%016llX.png", static_cast<unsigned long long>(hash));
                        std::string row = name;
                        for (const std::string &field : line)
                            row += '\t' + field;
                        rows.push_back(std::move(row));
                    }
                    std::sort(rows.begin(), rows.end());
                    std::ofstream list(dump.out / "files.txt", std::ios::binary);
                    for (const std::string &row : rows)
                        list << row << '\n';
                }
                size_t frames = 0;
                for (const auto &[film, hashes] : dump.films)
                {
                    std::ofstream list(dump.out / "video" / film / "frames.txt", std::ios::binary);
                    for (const uint64_t hash : hashes)
                    {
                        char name[32];
                        std::snprintf(name, sizeof(name), "tex_%016llX.png", static_cast<unsigned long long>(hash));
                        list << name << '\n';
                    }
                    frames += hashes.size();
                }
                message = std::to_string(dump.lines.size()) + " textures written to textures\\dump (" + std::to_string(dump.films.size()) + " videos with " +
                          std::to_string(frames) + " frames in textures\\dump\\video)";
                if (dump.failed)
                    message += ", " + std::to_string(dump.failed) + " could not be read or written";
            }
            catch (const std::exception &error)
            {
                message = std::string("Export failed: ") + error.what();
            }
            std::lock_guard lock(g_mutex);
            g_state.running = false;
            g_state.finished = true;
            g_state.message = message;
        }
    }

    void textureDumpStart()
    {
        {
            std::lock_guard lock(g_mutex);
            if (g_state.running)
                return;
            g_state = {};
            g_state.running = true;
        }
        std::thread(run, fs::path(settingsPath()).parent_path()).detach();
    }

    TextureDumpState textureDumpState()
    {
        std::lock_guard lock(g_mutex);
        return g_state;
    }
}
