/**
 * @file test_images.h
 * @brief Synthetic test textures and a minimal BC1/BC3 encoder for tools/etc2_check.
 *
 * Shared by the desktop harness (harness.c) and the encoder run on the TV's
 * architecture under emulation (encode_cli.c), so both work on exactly the
 * same input. No game data is involved: the images are generated.
 */
#ifndef ETC2_CHECK_TEST_IMAGES_H
#define ETC2_CHECK_TEST_IMAGES_H

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define TEST_BC1 0x83F1 /* GL_COMPRESSED_RGBA_S3TC_DXT1_EXT */
#define TEST_BC3 0x83F3 /* GL_COMPRESSED_RGBA_S3TC_DXT5_EXT */

/** One test case: an image of this size and kind, stored as this BC format. */
typedef struct {
    const char *name;
    int width, height;
    unsigned format;  /* TEST_BC1 or TEST_BC3 */
    int with_alpha;   /* the image has transparent parts */
} TestCase;

static const TestCase kTestCases[] = {
    { "opaque-512-bc1", 512, 512, TEST_BC1, 0 },  /* cached, RGB8 ETC2 */
    { "alpha-302x258-bc3", 302, 258, TEST_BC3, 1 }, /* cached, padded to whole blocks, RGBA8 ETC2 */
    { "small-98x62-bc1", 98, 62, TEST_BC1, 0 },     /* not cached, padded */
    { "opaque-512x256-bc3", 512, 256, TEST_BC3, 0 }, /* BC3 with no transparency: RGB8 ETC2 */
};
#define TEST_CASE_COUNT ((int)(sizeof(kTestCases) / sizeof(kTestCases[0])))

static unsigned char clamp_byte(double v)
{
    return (unsigned char)(v < 0.0 ? 0.0 : v > 255.0 ? 255.0 : v + 0.5);
}

/**
 * Fills @p rgba (width*height*4) with smooth gradients, rings, hard edges and
 * a little grain. Detail is sized in pixels, as in real textures, so small
 * and large images are equally hard to compress.
 */
static void make_image(const TestCase *test, unsigned char *rgba)
{
    const double cx = test->width * 0.5, cy = test->height * 0.5;
    const double radius = (cx < cy ? cx : cy);
    for (int y = 0; y < test->height; ++y) {
        for (int x = 0; x < test->width; ++x) {
            const double dx = x - cx, dy = y - cy;
            const double distance = sqrt(dx * dx + dy * dy);
            const double ring = sin(distance / 9.0) * 0.5 + 0.5;
            const int stripe = ((x / 24) + (y / 24)) & 1;
            const double grain = (double)(((x * 7919u) ^ (y * 104729u)) % 9u) - 4.0;
            unsigned char *p = rgba + ((size_t)y * test->width + x) * 4;
            p[0] = clamp_byte(128.0 + 100.0 * sin(x / 40.0) + grain);
            p[1] = clamp_byte(128.0 + 100.0 * cos(y / 50.0) * (stripe ? 0.8 : 1.0) + grain);
            p[2] = clamp_byte(60.0 + 160.0 * ring);
            p[3] = test->with_alpha ? clamp_byte(255.0 * (1.15 - distance / radius)) : 255;
        }
    }
}

static uint16_t to565(const unsigned char *c)
{
    return (uint16_t)(((c[0] >> 3) << 11) | ((c[1] >> 2) << 5) | (c[2] >> 3));
}

static void from565(uint16_t v, int *rgb)
{
    rgb[0] = ((v >> 11) & 31) * 255 / 31;
    rgb[1] = ((v >> 5) & 63) * 255 / 63;
    rgb[2] = (v & 31) * 255 / 31;
}

/** BC1 colour block of 16 RGBA pixels (bounding-box endpoints, nearest of four colours). */
static void encode_bc1_block(const unsigned char px[16][4], unsigned char out[8])
{
    int lo = 0, hi = 0, lo_l = 1 << 30, hi_l = -1;
    for (int i = 0; i < 16; ++i) {
        const int l = px[i][0] * 3 + px[i][1] * 6 + px[i][2];
        if (l < lo_l) { lo_l = l; lo = i; }
        if (l > hi_l) { hi_l = l; hi = i; }
    }
    uint16_t c0 = to565(px[hi]), c1 = to565(px[lo]);
    if (c0 < c1) { uint16_t t = c0; c0 = c1; c1 = t; }
    if (c0 == c1) { /* keep four-colour mode, which needs c0 > c1 */
        if (c0 > 0) c1 = (uint16_t)(c0 - 1);
        else c0 = 1;
    }
    int pal[4][3];
    from565(c0, pal[0]);
    from565(c1, pal[1]);
    for (int k = 0; k < 3; ++k) {
        pal[2][k] = (2 * pal[0][k] + pal[1][k]) / 3;
        pal[3][k] = (pal[0][k] + 2 * pal[1][k]) / 3;
    }
    uint32_t indices = 0;
    for (int i = 0; i < 16; ++i) {
        int best = 0, best_d = 1 << 30;
        for (int j = 0; j < 4; ++j) {
            const int dr = px[i][0] - pal[j][0], dg = px[i][1] - pal[j][1], db = px[i][2] - pal[j][2];
            const int d = dr * dr + dg * dg + db * db;
            if (d < best_d) { best_d = d; best = j; }
        }
        indices |= (uint32_t)best << (i * 2);
    }
    out[0] = (unsigned char)c0; out[1] = (unsigned char)(c0 >> 8);
    out[2] = (unsigned char)c1; out[3] = (unsigned char)(c1 >> 8);
    for (int k = 0; k < 4; ++k) out[4 + k] = (unsigned char)(indices >> (k * 8));
}

/** BC3 alpha block (eight-value mode, nearest index). */
static void encode_bc3_alpha(const unsigned char px[16][4], unsigned char out[8])
{
    int a0 = 0, a1 = 255;
    for (int i = 0; i < 16; ++i) {
        if (px[i][3] > a0) a0 = px[i][3];
        if (px[i][3] < a1) a1 = px[i][3];
    }
    if (a0 == a1) { if (a0 < 255) a0++; else a1--; }
    int pal[8] = { a0, a1 };
    for (int k = 1; k < 7; ++k) pal[k + 1] = ((7 - k) * a0 + k * a1) / 7;
    uint64_t bits = 0;
    for (int i = 0; i < 16; ++i) {
        int best = 0, best_d = 1 << 30;
        for (int j = 0; j < 8; ++j) {
            const int d = abs(px[i][3] - pal[j]);
            if (d < best_d) { best_d = d; best = j; }
        }
        bits |= (uint64_t)best << (i * 3);
    }
    out[0] = (unsigned char)a0;
    out[1] = (unsigned char)a1;
    for (int k = 0; k < 6; ++k) out[2 + k] = (unsigned char)(bits >> (k * 8));
}

/** Encodes @p rgba to the test's BC format. @return malloc'd data; *size set to its length. */
static unsigned char *encode_bc(const TestCase *test, const unsigned char *rgba, int *size)
{
    const int bx_count = (test->width + 3) / 4, by_count = (test->height + 3) / 4;
    const int block = test->format == TEST_BC1 ? 8 : 16;
    *size = bx_count * by_count * block;
    unsigned char *out = (unsigned char *)malloc((size_t)*size);
    unsigned char *dst = out;
    for (int by = 0; by < by_count; ++by) {
        for (int bx = 0; bx < bx_count; ++bx) {
            unsigned char px[16][4];
            for (int i = 0; i < 16; ++i) {
                int x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
                if (x >= test->width) x = test->width - 1;
                if (y >= test->height) y = test->height - 1;
                memcpy(px[i], rgba + ((size_t)y * test->width + x) * 4, 4);
            }
            if (test->format == TEST_BC3) {
                encode_bc3_alpha(px, dst);
                dst += 8;
            }
            encode_bc1_block(px, dst);
            dst += 8;
        }
    }
    return out;
}

#endif /* ETC2_CHECK_TEST_IMAGES_H */
