/**
 * @file encode_cli.c
 * @brief Encodes the test images to ETC2 with the TV's build of the encoder.
 *
 * Built with the webOS toolchain (ARMv7 + NEON, so etcpak takes its NEON
 * paths) and run under qemu by run.sh; harness.c then checks the output on
 * the desktop GPU. Decodes the BC data with bcdec, as webos_bc_decode.c does.
 * Usage: encode_cli <output dir>
 */
#include <stdio.h>
#include <stdlib.h>

#define BCDEC_IMPLEMENTATION
#define BCDEC_STATIC
#include "bcdec.h"
#include "test_images.h"
#include "webos_etc2.h"

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: encode_cli <output dir>\n");
        return 2;
    }
    for (int i = 0; i < TEST_CASE_COUNT; ++i) {
        const TestCase *test = &kTestCases[i];
        unsigned char *source = malloc((size_t)test->width * test->height * 4);
        make_image(test, source);
        int bc_size = 0;
        unsigned char *bc = encode_bc(test, source, &bc_size);

        const int padded_w = (test->width + 3) / 4 * 4, padded_h = (test->height + 3) / 4 * 4;
        const int pitch = padded_w * 4;
        unsigned char *padded = malloc((size_t)pitch * padded_h);
        const unsigned char *src = bc;
        for (int by = 0; by < padded_h / 4; ++by) {
            for (int bx = 0; bx < padded_w / 4; ++bx) {
                unsigned char *dst = padded + (size_t)by * 4 * pitch + (size_t)bx * 16;
                if (test->format == TEST_BC1) {
                    bcdec_bc1(src, dst, pitch);
                    src += BCDEC_BC1_BLOCK_SIZE;
                } else {
                    bcdec_bc3(src, dst, pitch);
                    src += BCDEC_BC3_BLOCK_SIZE;
                }
            }
        }

        const int format = test->with_alpha ? WEBOS_ETC2_RGBA8 : WEBOS_ETC2_RGB8;
        const size_t size = webos_etc2_size(format, padded_w, padded_h);
        unsigned char *out = malloc(size);
        if (webos_etc2_encode(format, padded, padded_w, padded_h, out) != 0) {
            fprintf(stderr, "%s: encode failed\n", test->name);
            return 1;
        }
        char path[512];
        snprintf(path, sizeof(path), "%s/%s.etc2", argv[1], test->name);
        FILE *file = fopen(path, "wb");
        if (!file || fwrite(out, 1, size, file) != size) {
            fprintf(stderr, "%s: cannot write %s\n", test->name, path);
            return 1;
        }
        fclose(file);
        free(source);
        free(bc);
        free(padded);
        free(out);
    }
    return 0;
}
