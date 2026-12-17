/**
 * @file webos_etc2.h
 * @brief ETC2 encoding of RGBA images (etcpak), for re-encoding texture pack
 *        files the GPU cannot read (see webos_bc_decode.c).
 *
 * ETC2 is the compressed format every OpenGL ES 3 GPU samples. RGB8 ETC2
 * takes half a byte per pixel and RGBA8 ETC2 + EAC one byte, against four for
 * the plain RGBA the BC decoder otherwise uploads.
 */
#ifndef ACWEBOS_ETC2_H
#define ACWEBOS_ETC2_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** GL_COMPRESSED_RGB8_ETC2: opaque, 8 bytes per 4x4 block. */
#define WEBOS_ETC2_RGB8 0x9274
/** GL_COMPRESSED_RGBA8_ETC2_EAC: with alpha, 16 bytes per 4x4 block. */
#define WEBOS_ETC2_RGBA8 0x9278

/**
 * Bytes of an ETC2 image in @p format (WEBOS_ETC2_*) covering @p width x
 * @p height pixels (rounded up to whole 4x4 blocks), or 0 for another format.
 */
size_t webos_etc2_size(int format, int width, int height);

/** Whether every pixel of tightly packed RGBA8 @p rgba (@p pixels of them) has alpha 255. */
int webos_etc2_is_opaque(const unsigned char *rgba, size_t pixels);

/**
 * Encodes an RGBA8 image to ETC2.
 * @param format         WEBOS_ETC2_RGB8 (alpha ignored) or WEBOS_ETC2_RGBA8.
 * @param rgba           Rows of @p padded_width * 4 bytes, R G B A order.
 * @param padded_width   Image width, a multiple of 4.
 * @param padded_height  Image height, a multiple of 4.
 * @param out            webos_etc2_size(format, padded_width, padded_height) bytes,
 *                       in the block order glCompressedTexImage2D expects.
 * @return 0 on success, -1 for a bad format or size or when memory runs out.
 */
int webos_etc2_encode(int format, const unsigned char *rgba, int padded_width, int padded_height, unsigned char *out);

#ifdef __cplusplus
}
#endif

#endif /* ACWEBOS_ETC2_H */
