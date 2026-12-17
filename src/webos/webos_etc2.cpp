/**
 * @file webos_etc2.cpp
 * @brief Implementation of the ETC2 encoder wrapper (see webos_etc2.h).
 *
 * etcpak (third_party/etcpak) reads pixels as 32-bit words with blue in the
 * lowest byte (BGRA in memory) and walks whole 4x4 blocks row by row; it
 * writes each block already in the big-endian order the GL expects. Images
 * are converted to its channel order a band of four rows at a time, so the
 * extra memory stays small whatever the texture size.
 *
 * Buffers come from malloc, not new: the game replaces the global operator
 * new with its own fixed-size heap, which texture work must not eat into.
 */
#include "webos_etc2.h"

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "ProcessRGB.hpp"

namespace
{

/** etcpak's heuristics pick the block mode quickly with practically no loss. */
constexpr bool kUseHeuristics = true;

/** Bytes per 4x4 block of @p format, or 0 for anything else. */
size_t BlockBytes(int format)
{
    switch (format) {
        case WEBOS_ETC2_RGB8: return 8;
        case WEBOS_ETC2_RGBA8: return 16;
        default: return 0;
    }
}

/** Copies four rows of @p width RGBA8 pixels into @p band as etcpak's BGRA words. */
void ToEtcpakOrder(const unsigned char *rgba, int width, uint32_t *band)
{
    const size_t count = static_cast<size_t>(width) * 4;
    for (size_t i = 0; i < count; ++i) {
        const unsigned char *p = rgba + i * 4;
        band[i] = static_cast<uint32_t>(p[2]) | (static_cast<uint32_t>(p[1]) << 8) |
                  (static_cast<uint32_t>(p[0]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
    }
}

} // namespace

extern "C" size_t webos_etc2_size(int format, int width, int height)
{
    const size_t block = BlockBytes(format);
    if (block == 0 || width <= 0 || height <= 0)
        return 0;
    return static_cast<size_t>((width + 3) / 4) * static_cast<size_t>((height + 3) / 4) * block;
}

extern "C" int webos_etc2_is_opaque(const unsigned char *rgba, size_t pixels)
{
    for (size_t i = 0; i < pixels; ++i) {
        if (rgba[i * 4 + 3] != 255)
            return 0;
    }
    return 1;
}

extern "C" int webos_etc2_encode(int format, const unsigned char *rgba, int padded_width, int padded_height,
                                 unsigned char *out)
{
    const size_t block = BlockBytes(format);
    if (block == 0 || !rgba || !out || padded_width <= 0 || padded_height <= 0 || padded_width % 4 != 0 ||
        padded_height % 4 != 0)
        return -1;

    const uint32_t blocks_per_band = static_cast<uint32_t>(padded_width / 4);
    const size_t band_bytes        = blocks_per_band * block;
    uint32_t *band    = static_cast<uint32_t *>(malloc(static_cast<size_t>(padded_width) * 4 * sizeof(uint32_t)));
    uint64_t *encoded = static_cast<uint64_t *>(malloc(band_bytes));
    if (!band || !encoded) {
        free(band);
        free(encoded);
        return -1;
    }

    for (int y = 0; y < padded_height; y += 4) {
        ToEtcpakOrder(rgba + static_cast<size_t>(y) * padded_width * 4, padded_width, band);
        if (format == WEBOS_ETC2_RGB8)
            CompressEtc2Rgb(band, encoded, blocks_per_band, static_cast<size_t>(padded_width), kUseHeuristics);
        else
            CompressEtc2Rgba(band, encoded, blocks_per_band, static_cast<size_t>(padded_width), kUseHeuristics);
        memcpy(out + static_cast<size_t>(y / 4) * band_bytes, encoded, band_bytes);
    }
    free(band);
    free(encoded);
    return 0;
}
