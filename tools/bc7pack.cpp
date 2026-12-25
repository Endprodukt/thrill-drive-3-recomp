// Kodiert RGBA-Bilder nach BC7, für tools/texbc7.py. Der Kodierer selbst ist bc7enc von Richard Geldreich
// (https://github.com/richgel999/bc7enc_rdo, MIT oder Public Domain) und liegt nicht im Repository:
// bc7enc.cpp und bc7enc.h gehören nach tools/ext/bc7enc. Bauen (in einer Visual-Studio-Eingabeaufforderung):
//   cl /O2 /EHsc /LD tools\bc7pack.cpp tools\ext\bc7enc\bc7enc.cpp /Itools\ext\bc7enc /Fe:work\bc7pack.dll
#include "bc7enc.h"

#include <algorithm>

namespace
{
    uint32_t bits(const uint8_t *block, int at, int count)
    {
        uint32_t value = 0;
        for (int i = 0; i < count; ++i)
            value |= static_cast<uint32_t>((block[(at + i) >> 3] >> ((at + i) & 7)) & 1) << i;
        return value;
    }

    void setBits(uint8_t *block, int at, int count, uint32_t value)
    {
        for (int i = 0; i < count; ++i)
            block[(at + i) >> 3] = static_cast<uint8_t>((block[(at + i) >> 3] & ~(1 << ((at + i) & 7))) | (((value >> i) & 1) << ((at + i) & 7)));
    }

    // Das Spiel rechnet mit 128 als deckend und prüft darauf: eine deckende Fläche muss genau 128 bleiben, sonst bekommt
    // sie Löcher. Der Kodierer trifft den Wert nicht immer, darum wird das obere Ende des Alphas im fertigen Block
    // auf 128 gesetzt, wo der Block deckende Bildpunkte hat. In Modus 6 kostet das die Farbe höchstens eine Stufe.
    void opaque(uint8_t *out, const uint8_t *pixels)
    {
        uint8_t most = 0, least = 255;
        for (int i = 0; i < 16; ++i)
        {
            most = std::max(most, pixels[i * 4 + 3]);
            least = std::min(least, pixels[i * 4 + 3]);
        }
        const bool top = most == 128, whole = top && least == 128; // mehr als 128 gibt es im Spiel nicht
        if ((out[0] & 0x7F) == 0x40) // Modus 6: Alpha je 7 Bit ab 49 und 56, dazu je ein Bit für alle Kanäle ab 63
        {
            const uint32_t a0 = bits(out, 49, 7) << 1 | bits(out, 63, 1), a1 = bits(out, 56, 7) << 1 | bits(out, 64, 1);
            if (whole || (top && a0 >= a1) || a0 > 128)
            {
                setBits(out, 49, 7, 64);
                setBits(out, 63, 1, 0);
            }
            if (whole || (top && a1 > a0) || a1 > 128)
            {
                setBits(out, 56, 7, 64);
                setBits(out, 64, 1, 0);
            }
        }
        else if ((out[0] & 0x3F) == 0x20) // Modus 5: Alpha je 8 Bit ab 50 und 58
        {
            const uint32_t a0 = bits(out, 50, 8), a1 = bits(out, 58, 8);
            if (whole || (top && a0 >= a1) || a0 > 128)
                setBits(out, 50, 8, 128);
            if (whole || (top && a1 > a0) || a1 > 128)
                setBits(out, 58, 8, 128);
        }
    }
}

extern "C" __declspec(dllexport) void bc7pack_init()
{
    bc7enc_compress_block_init();
}

// rgba: width * height * 4 Bytes; blocks: ((width + 3) / 4) * ((height + 3) / 4) * 16 Bytes.
// Am Rand eines Bildes, dessen Größe kein Vielfaches von 4 ist, setzt sich der letzte Bildpunkt fort.
extern "C" __declspec(dllexport) void bc7pack_encode(const uint8_t *rgba, int width, int height, uint8_t *blocks, int uber)
{
    bc7enc_compress_block_params params;
    bc7enc_compress_block_params_init(&params);
    // Modus 7 hat für Alpha zu wenig Stufen; es bleiben die Modi 5 und 6 (siehe opaque).
    params.m_mode_mask = (1u << 5) | (1u << 6);
    params.m_weights[3] = 128; // Kanten ausgeschnittener Bilder (Bäume, Zäune) sollen scharf bleiben
    params.m_uber_level = static_cast<uint32_t>(std::min(std::max(uber, 0), BC7ENC_MAX_UBER_LEVEL));
    for (int by = 0; by < height; by += 4)
        for (int bx = 0; bx < width; bx += 4)
        {
            uint8_t block[64];
            for (int y = 0; y < 4; ++y)
                for (int x = 0; x < 4; ++x)
                    memcpy(block + (y * 4 + x) * 4, rgba + (static_cast<size_t>(std::min(by + y, height - 1)) * width + std::min(bx + x, width - 1)) * 4, 4);
            bc7enc_compress_block(blocks, block, &params);
            opaque(blocks, block);
            blocks += BC7ENC_BLOCK_SIZE;
        }
}
