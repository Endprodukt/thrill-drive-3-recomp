// CHD-Leser (Kopf und Karte der Version 5, die Verfahren lzma, zlib, huff und flac) und nur lesender Zugriff auf
// APA-Partitionen und PFS. Das Format folgt MAMEs chd.cpp, chdcodec.cpp und huffman.cpp; die Dateien wie tools/td3_assets.py.
#include "disc.h"

#define SINFL_IMPLEMENTATION
#include "sinfl.h"
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#include "dr_flac.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <functional>
#include <set>
#include <stdexcept>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    using Bytes = std::vector<uint8_t>;

    [[noreturn]] void fail(const char *text) { throw std::runtime_error(text); }

    uint64_t big(const uint8_t *p, int n)
    {
        uint64_t v = 0;
        while (n--)
            v = v << 8 | *p++;
        return v;
    }
    uint64_t little(const uint8_t *p, int n)
    {
        uint64_t v = 0;
        while (n--)
            v = v << 8 | p[n];
        return v;
    }

    uint16_t crc16(const uint8_t *p, size_t n)
    {
        uint16_t crc = 0xFFFF;
        while (n--)
        {
            crc ^= static_cast<uint16_t>(*p++ << 8);
            for (int i = 0; i < 8; ++i)
                crc = static_cast<uint16_t>(crc & 0x8000 ? crc << 1 ^ 0x1021 : crc << 1);
        }
        return crc;
    }

    struct BitReader
    {
        const uint8_t *data;
        size_t size, position = 0; // in Bits
        uint32_t peek(int n) const
        {
            uint32_t v = 0;
            for (int i = 0; i < n; ++i)
            {
                const size_t at = position + static_cast<size_t>(i);
                v = v << 1 | (at / 8 < size ? data[at / 8] >> (7 - at % 8) & 1u : 0u);
            }
            return v;
        }
        uint32_t read(int n)
        {
            const uint32_t v = peek(n);
            position += static_cast<size_t>(n);
            return v;
        }
    };

    // Kanonischer Huffman-Baum wie in MAME
    struct Huffman
    {
        int codes, maxBits;
        std::vector<uint8_t> bits;
        std::vector<uint32_t> lookup;

        Huffman(int c, int m) : codes(c), maxBits(m), bits(static_cast<size_t>(c)) {}

        void build()
        {
            uint32_t start[33] = {}, count[33] = {};
            for (const uint8_t b : bits)
                ++count[b];
            uint32_t current = 0;
            for (int length = 32; length > 0; --length)
            {
                const uint32_t next = (current + count[length]) >> 1;
                start[length] = current;
                current = next;
            }
            lookup.assign(size_t{1} << maxBits, 0);
            for (int code = 0; code < codes; ++code)
            {
                const int length = bits[static_cast<size_t>(code)];
                if (!length)
                    continue;
                if (length > maxBits)
                    fail("damaged CHD: bad code length");
                const size_t first = static_cast<size_t>(start[length]++) << (maxBits - length);
                for (size_t i = 0; i < size_t{1} << (maxBits - length) && first + i < lookup.size(); ++i)
                    lookup[first + i] = static_cast<uint32_t>(code) << 8 | static_cast<uint32_t>(length);
            }
        }

        int decode(BitReader &in) const
        {
            const uint32_t entry = lookup[in.peek(maxBits)];
            in.position += entry & 0xFF;
            return static_cast<int>(entry >> 8);
        }

        void readTreeRle(BitReader &in)
        {
            const int width = maxBits >= 16 ? 5 : maxBits >= 8 ? 4 : 3;
            for (size_t node = 0; node < bits.size();)
            {
                uint32_t value = in.read(width);
                uint32_t repeat = 1;
                if (value == 1 && (value = in.read(width)) != 1)
                    repeat = in.read(width) + 3;
                while (repeat-- && node < bits.size())
                    bits[node++] = static_cast<uint8_t>(value);
            }
            build();
        }

        void readTreeHuffman(BitReader &in)
        {
            Huffman small(24, 6);
            small.bits[0] = static_cast<uint8_t>(in.read(3));
            const uint32_t start = in.read(3) + 1;
            uint32_t count = 0;
            for (uint32_t i = 1; i < 24; ++i)
                if (i >= start && count != 7)
                {
                    count = in.read(3);
                    small.bits[i] = static_cast<uint8_t>(count == 7 ? 0 : count);
                }
            small.build();
            int fullBits = 0;
            for (int n = codes - 9; n; n >>= 1)
                ++fullBits;
            uint8_t last = 0;
            for (size_t node = 0; node < bits.size();)
            {
                if (const int value = small.decode(in))
                {
                    bits[node++] = last = static_cast<uint8_t>(value - 1);
                    continue;
                }
                uint32_t repeat = in.read(3) + 2;
                if (repeat == 7 + 2)
                    repeat += in.read(fullBits);
                while (repeat-- && node < bits.size())
                    bits[node++] = last;
            }
            build();
        }
    };

    // LZMA ohne Kopf, mit lc = 3, lp = 0, pb = 2; das Ende ergibt sich aus der Ausgabelänge
    class Lzma
    {
    public:
        Lzma(const uint8_t *in, size_t size, uint8_t *out, size_t outSize) : m_in(in), m_end(in + size), m_out(out), m_size(outSize)
        {
            for (uint16_t *p = reinterpret_cast<uint16_t *>(&m_p), *e = p + sizeof(m_p) / sizeof(uint16_t); p != e; ++p)
                *p = 1024;
            next();
            for (int i = 0; i < 4; ++i)
                m_code = m_code << 8 | next();
        }

        void run()
        {
            uint32_t rep[4] = {}, state = 0;
            while (m_at < m_size)
            {
                const uint32_t pos = static_cast<uint32_t>(m_at) & 3;
                if (!bit(m_p.match[state][pos]))
                {
                    const uint8_t previous = m_at ? m_out[m_at - 1] : 0;
                    uint16_t *p = m_p.literal[previous >> 5];
                    uint32_t symbol = 1;
                    if (state >= 7)
                    {
                        uint32_t matched = from(rep[0]);
                        do
                        {
                            const uint32_t want = matched >> 7 & 1;
                            matched <<= 1;
                            const uint32_t b = bit(p[(1 + want) * 256 + symbol]);
                            symbol = symbol << 1 | b;
                            if (want != b)
                                break;
                        } while (symbol < 256);
                    }
                    while (symbol < 256)
                        symbol = symbol << 1 | bit(p[symbol]);
                    m_out[m_at++] = static_cast<uint8_t>(symbol);
                    state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
                    continue;
                }
                uint32_t length;
                if (bit(m_p.rep[state]))
                {
                    if (!bit(m_p.rep0[state]))
                    {
                        if (!bit(m_p.rep0Long[state][pos]))
                        {
                            state = state < 7 ? 9 : 11;
                            m_out[m_at] = from(rep[0]);
                            ++m_at;
                            continue;
                        }
                    }
                    else
                    {
                        uint32_t distance;
                        if (!bit(m_p.rep1[state]))
                            distance = rep[1];
                        else
                        {
                            if (!bit(m_p.rep2[state]))
                                distance = rep[2];
                            else
                                distance = rep[3], rep[3] = rep[2];
                            rep[2] = rep[1];
                        }
                        rep[1] = rep[0];
                        rep[0] = distance;
                    }
                    length = lengthOf(m_p.repLength, pos);
                    state = state < 7 ? 8 : 11;
                }
                else
                {
                    rep[3] = rep[2], rep[2] = rep[1], rep[1] = rep[0];
                    length = lengthOf(m_p.length, pos);
                    state = state < 7 ? 7 : 10;
                    rep[0] = distance(length);
                }
                for (length += 2; length && m_at < m_size; --length, ++m_at)
                    m_out[m_at] = from(rep[0]);
            }
        }

    private:
        struct Length
        {
            uint16_t choice, choice2, low[4][8], mid[4][8], high[256];
        };
        struct Probabilities
        {
            uint16_t match[12][4], rep[12], rep0[12], rep1[12], rep2[12], rep0Long[12][4];
            uint16_t slot[4][64], special[128], align[16];
            Length length, repLength;
            uint16_t literal[8][0x300];
        };

        uint8_t next()
        {
            if (m_in == m_end)
                fail("damaged CHD: LZMA data ends early");
            return *m_in++;
        }
        void normalize()
        {
            if (m_range < 1u << 24)
                m_range <<= 8, m_code = m_code << 8 | next();
        }
        uint32_t bit(uint16_t &p)
        {
            normalize();
            const uint32_t bound = (m_range >> 11) * p;
            if (m_code < bound)
            {
                m_range = bound;
                p = static_cast<uint16_t>(p + ((2048 - p) >> 5));
                return 0;
            }
            m_range -= bound;
            m_code -= bound;
            p = static_cast<uint16_t>(p - (p >> 5));
            return 1;
        }
        uint32_t tree(uint16_t *p, int bits)
        {
            uint32_t m = 1;
            for (int i = 0; i < bits; ++i)
                m = m << 1 | bit(p[m]);
            return m - (1u << bits);
        }
        uint32_t reverse(uint16_t *p, int bits)
        {
            uint32_t m = 1, v = 0;
            for (int i = 0; i < bits; ++i)
            {
                const uint32_t b = bit(p[m]);
                m = m << 1 | b;
                v |= b << i;
            }
            return v;
        }
        uint32_t lengthOf(Length &l, uint32_t pos)
        {
            if (!bit(l.choice))
                return tree(l.low[pos], 3);
            if (!bit(l.choice2))
                return 8 + tree(l.mid[pos], 3);
            return 16 + tree(l.high, 8);
        }
        uint32_t distance(uint32_t length)
        {
            const uint32_t slot = tree(m_p.slot[std::min(length, 3u)], 6);
            if (slot < 4)
                return slot;
            const int direct = static_cast<int>(slot >> 1) - 1;
            uint32_t d = (2 | (slot & 1)) << direct;
            if (slot < 14)
                return d + reverse(m_p.special + d - slot, direct);
            for (int i = direct - 5; i >= 0; --i)
            {
                normalize();
                m_range >>= 1;
                if (m_code >= m_range)
                    m_code -= m_range, d += 1u << (i + 4);
            }
            return d + reverse(m_p.align, 4);
        }
        uint8_t from(uint32_t distance) const
        {
            if (distance >= m_at)
                fail("damaged CHD: bad LZMA distance");
            return m_out[m_at - distance - 1];
        }

        const uint8_t *m_in, *m_end;
        uint8_t *m_out;
        size_t m_size, m_at = 0;
        uint32_t m_range = 0xFFFFFFFFu, m_code = 0;
        Probabilities m_p;
    };

    class Chd
    {
    public:
        explicit Chd(const fs::path &path) : m_file(path, std::ios::binary)
        {
            uint8_t h[124];
            if (!m_file.read(reinterpret_cast<char *>(h), sizeof(h)) || std::memcmp(h, "MComprHD", 8) != 0)
                fail("this is not a CHD file");
            if (big(h + 12, 4) != 5)
                fail("only CHD version 5 is supported (chdman copy converts older ones)");
            for (int i = 0; i < 4; ++i)
                m_codec[i] = static_cast<uint32_t>(big(h + 16 + i * 4, 4));
            m_size = big(h + 32, 8);
            m_hunk = static_cast<uint32_t>(big(h + 56, 4));
            for (int i = 0; i < 20; ++i)
                if (h[104 + i])
                    fail("the CHD needs a parent file");
            if (!m_codec[0] || !m_hunk || m_hunk > 1u << 20)
                fail("unexpected CHD layout");
            readMap(big(h + 40, 8));
            m_cache.resize(m_hunk);
        }

        Bytes read(uint64_t offset, size_t size)
        {
            if (offset + size > m_size)
                fail("read beyond the end of the disk");
            Bytes out(size);
            for (size_t done = 0; done < size;)
            {
                const uint64_t at = offset + done;
                load(at / m_hunk);
                const size_t inside = static_cast<size_t>(at % m_hunk), n = std::min(size - done, m_hunk - inside);
                std::memcpy(out.data() + done, m_cache.data() + inside, n);
                done += n;
            }
            return out;
        }

        uint64_t size() const { return m_size; }
        uint32_t hunkSize() const { return m_hunk; }

        // Der Block oder nullptr, wenn er nur Nullen enthält. Leere Blöcke verweisen im CHD alle auf denselben.
        const uint8_t *hunk(uint64_t index)
        {
            uint64_t source = index;
            for (int i = 0; m_map[static_cast<size_t>(source)].type == Self && i < 64 && m_map[static_cast<size_t>(source)].offset < m_map.size(); ++i)
                source = m_map[static_cast<size_t>(source)].offset;
            if (m_empty.count(source))
                return nullptr;
            load(index);
            if (std::any_of(m_cache.begin(), m_cache.end(), [](uint8_t b) { return b != 0; }))
                return m_cache.data();
            m_empty.insert(source);
            return nullptr;
        }

    private:
        struct Entry
        {
            uint64_t offset;
            uint32_t length;
            uint16_t crc;
            uint8_t type;
        };
        enum : uint8_t { None = 4, Self = 5 };

        Bytes raw(uint64_t offset, size_t size)
        {
            Bytes b(size);
            m_file.seekg(static_cast<std::streamoff>(offset));
            if (!m_file.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(size)))
                fail("the CHD file is cut off");
            return b;
        }

        void readMap(uint64_t offset)
        {
            const Bytes head = raw(offset, 16);
            const Bytes packed = raw(offset + 16, static_cast<size_t>(big(head.data(), 4)));
            uint64_t current = big(head.data() + 4, 6);
            const int lengthBits = head[12], selfBits = head[13];
            BitReader in{packed.data(), packed.size()};
            Huffman tree(16, 8);
            tree.readTreeRle(in);
            m_map.resize(static_cast<size_t>((m_size + m_hunk - 1) / m_hunk));
            uint32_t repeat = 0;
            uint8_t last = 0;
            for (Entry &e : m_map)
            {
                if (repeat)
                    --repeat;
                else if (const int value = tree.decode(in); value == 7)
                    repeat = 2u + static_cast<uint32_t>(tree.decode(in));
                else if (value == 8)
                {
                    repeat = 2u + 16u + (static_cast<uint32_t>(tree.decode(in)) << 4);
                    repeat += static_cast<uint32_t>(tree.decode(in));
                }
                else
                    last = static_cast<uint8_t>(value);
                e.type = last;
            }
            uint64_t self = 0;
            for (Entry &e : m_map)
            {
                e.offset = current;
                e.length = 0;
                e.crc = 0;
                if (e.type <= None)
                {
                    e.length = e.type == None ? m_hunk : in.read(lengthBits);
                    current += e.length;
                    e.crc = static_cast<uint16_t>(in.read(16));
                }
                else if (e.type == Self || e.type == 9 || e.type == 10)
                {
                    self = e.type == Self ? in.read(selfBits) : e.type == 10 ? self + 1 : self;
                    e.offset = self;
                    e.type = Self;
                }
                else
                    fail("the CHD needs a parent file");
            }
        }

        void load(uint64_t hunk)
        {
            for (int i = 0; m_map[static_cast<size_t>(hunk)].type == Self; ++i)
            {
                hunk = m_map[static_cast<size_t>(hunk)].offset;
                if (i > 64 || hunk >= m_map.size())
                    fail("damaged CHD: bad reference");
            }
            if (hunk == m_cached)
                return;
            m_cached = ~uint64_t{0};
            const Entry &e = m_map[static_cast<size_t>(hunk)];
            const Bytes in = raw(e.offset, e.length);
            if (e.type == None)
                m_cache = in;
            else
                unpack(m_codec[e.type], in);
            if (crc16(m_cache.data(), m_cache.size()) != e.crc)
                fail("damaged CHD: checksum error");
            m_cached = hunk;
        }

        void unpack(uint32_t codec, const Bytes &in)
        {
            switch (codec)
            {
            case 0x6C7A6D61: // lzma
                Lzma(in.data(), in.size(), m_cache.data(), m_cache.size()).run();
                return;
            case 0x7A6C6962: // zlib
                if (sinflate(m_cache.data(), static_cast<int>(m_cache.size()), in.data(), static_cast<int>(in.size())) != static_cast<int>(m_cache.size()))
                    fail("damaged CHD: zlib error");
                return;
            case 0x68756666: // huff
            {
                BitReader bits{in.data(), in.size()};
                Huffman tree(256, 16);
                tree.readTreeHuffman(bits);
                for (uint8_t &b : m_cache)
                    b = static_cast<uint8_t>(tree.decode(bits));
                return;
            }
            case 0x666C6163: // flac
                unpackFlac(in);
                return;
            default:
                fail("the CHD uses a compression that is not supported");
            }
        }

        // Nur die Rahmen liegen im CHD, der Kopf (44100 Hz, stereo, 16 Bit) wird ergänzt; das erste Byte nennt die Bytefolge.
        void unpackFlac(const Bytes &in)
        {
            uint32_t block = m_hunk / 4;
            while (block > 2048)
                block /= 2;
            Bytes stream = {'f', 'L', 'a', 'C', 0x80, 0, 0, 0x22};
            for (int i = 0; i < 2; ++i)
                stream.push_back(static_cast<uint8_t>(block >> 8)), stream.push_back(static_cast<uint8_t>(block));
            stream.resize(18);
            stream.insert(stream.end(), {0x0A, 0xC4, 0x42, 0xF0});
            stream.resize(42);
            stream.insert(stream.end(), in.begin() + 1, in.end());
            drflac *flac = drflac_open_memory(stream.data(), stream.size(), nullptr);
            if (!flac)
                fail("damaged CHD: FLAC error");
            const uint64_t frames = drflac_read_pcm_frames_s16(flac, m_hunk / 4, reinterpret_cast<int16_t *>(m_cache.data()));
            drflac_close(flac);
            if (frames != m_hunk / 4)
                fail("damaged CHD: FLAC error");
            if (in[0] == 'B')
                for (size_t i = 0; i + 1 < m_cache.size(); i += 2)
                    std::swap(m_cache[i], m_cache[i + 1]);
        }

        std::ifstream m_file;
        uint32_t m_codec[4] = {}, m_hunk = 0;
        uint64_t m_size = 0, m_cached = ~uint64_t{0};
        std::vector<Entry> m_map;
        std::set<uint64_t> m_empty;
        Bytes m_cache;
    };

    constexpr uint64_t kSector = 512;

    uint64_t findPartition(Chd &disk, const std::string &wanted)
    {
        std::set<uint64_t> seen;
        for (uint64_t at = 0; seen.insert(at).second;)
        {
            const Bytes h = disk.read(at * kSector, 1024);
            if (std::memcmp(h.data() + 4, "APA", 4) != 0)
                break;
            if (std::string(h.begin() + 16, h.begin() + 48).find(wanted) != std::string::npos)
                return little(h.data() + 64, 4) * kSector;
            at = little(h.data() + 8, 4);
        }
        fail("this disk image does not hold Thrill Drive 3 (D44-JA)");
    }

    struct Pfs
    {
        Chd &disk;
        uint64_t base, zone = 0;
        uint32_t root = 0;

        Pfs(Chd &d, uint64_t b) : disk(d), base(b)
        {
            const Bytes super = disk.read(base + 0x400000, 64);
            if (std::memcmp(super.data(), "\0SFP", 4) != 0)
                fail("the game partition is damaged");
            zone = little(super.data() + 16, 4);
            root = static_cast<uint32_t>(little(super.data() + 32, 4));
        }

        // Liest eine Datei stückweise; liefert ihre Größe. Ohne Empfänger nur die Größe.
        uint64_t read(uint32_t inode, const std::function<void(const Bytes &)> &sink)
        {
            const Bytes node = disk.read(base + inode * zone, 1024);
            if (std::memcmp(node.data() + 4, "DGES", 4) != 0)
                fail("the game partition is damaged");
            const uint64_t size = little(node.data() + 0x3D8, 8);
            uint64_t left = sink ? size : 0;
            for (size_t i = 1; i < 114 && left; ++i)
            {
                const uint8_t *segment = node.data() + 40 + i * 8;
                uint64_t at = base + little(segment, 4) * zone, n = std::min(left, little(segment + 6, 2) * zone);
                if (!n)
                    break;
                left -= n;
                for (uint64_t part; n; n -= part, at += part)
                {
                    part = std::min<uint64_t>(n, 1u << 20);
                    sink(disk.read(at, static_cast<size_t>(part)));
                }
            }
            if (left)
                fail("the game partition is damaged");
            return size;
        }

        void walk(uint32_t inode, const std::string &path, std::vector<std::pair<std::string, uint32_t>> &files, int depth = 0)
        {
            Bytes d;
            read(inode, [&](const Bytes &part) { d.insert(d.end(), part.begin(), part.end()); });
            for (size_t o = 0; o + 8 <= d.size();)
            {
                const uint32_t child = static_cast<uint32_t>(little(d.data() + o, 4));
                const size_t length = d[o + 5], kind = static_cast<size_t>(little(d.data() + o + 6, 2)), step = kind & 0xFFF;
                if (!step || o + 8 + length > d.size())
                    break;
                std::string name(d.begin() + static_cast<ptrdiff_t>(o + 8), d.begin() + static_cast<ptrdiff_t>(o + 8 + length));
                o += step;
                if (!child || name.empty() || name == "." || name == "..")
                    continue;
                if (name.find_first_of("/\\<>\"|?*") != std::string::npos || depth > 16)
                    fail("the game partition holds an unexpected file name");
                std::replace(name.begin(), name.end(), ':', '_');
                if ((kind & 0xF000) == 0x1000)
                    walk(child, path + name + "/", files, depth + 1);
                else
                    files.emplace_back(path + name, child);
            }
        }
    };
}

namespace td3
{
    uint64_t expandDisk(const fs::path &chd, InstallProgress &progress, const std::function<void(uint64_t, const uint8_t *, size_t)> &sink)
    {
        Chd disk(chd);
        const uint64_t step = disk.hunkSize(), count = (disk.size() + step - 1) / step;
        progress.done = 0;
        progress.total = count;
        for (uint64_t i = 0; i < count; ++i, ++progress.done)
        {
            if (progress.cancel)
                fail("cancelled");
            if (const uint8_t *data = disk.hunk(i))
                sink(i * step, data, static_cast<size_t>(std::min(step, disk.size() - i * step)));
        }
        return disk.size();
    }

    std::string installGameData(const fs::path &chd, const fs::path &target, InstallProgress &progress)
    {
        // Erst in einen Nebenordner, damit nie halbe Daten als fertig gelten
        fs::path partial = target;
        partial += ".part";
        try
        {
            Chd disk(chd);
            Pfs pfs(disk, findPartition(disk, "D44-JA"));
            std::vector<std::pair<std::string, uint32_t>> files;
            pfs.walk(pfs.root, "", files);
            if (files.empty())
                fail("the game partition is empty");
            uint64_t total = 0;
            for (const auto &[name, inode] : files)
                total += pfs.read(inode, {});
            progress.total = total;
            fs::remove_all(partial);
            for (const auto &[name, inode] : files)
            {
                const fs::path path = partial / fs::path(std::u8string(name.begin(), name.end()));
                fs::create_directories(path.parent_path());
                std::ofstream out(path, std::ios::binary);
                pfs.read(inode, [&](const Bytes &part) {
                    if (progress.cancel)
                        fail("cancelled");
                    if (!out.write(reinterpret_cast<const char *>(part.data()), static_cast<std::streamsize>(part.size())))
                        fail("could not write (disk full?)");
                    progress.done += part.size();
                });
                out.close();
                if (!out)
                    fail("could not write (disk full?)");
            }
            fs::create_directories(target.parent_path());
            if (fs::exists(target))
                fail("the game data folder already exists");
            fs::rename(partial, target);
            return {};
        }
        catch (const std::exception &e)
        {
            std::error_code ec;
            fs::remove_all(partial, ec);
            return e.what();
        }
    }
}
