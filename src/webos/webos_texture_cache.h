/**
 * @file webos_texture_cache.h
 * @brief On-disk cache of texture pack files re-encoded to ETC2.
 *
 * Re-encoding a large texture takes a noticeable moment on the TV's
 * processor, so each result is kept in etc2_cache/ (ACWEBOS_ETC2_CACHE_DIR,
 * in the data folder) under a hash of the original BC data, and later
 * launches upload it straight from there, skipping both the BC decode and the
 * encode. Files are written through a temporary name and renamed, so a
 * crash or power cut never leaves a half-written entry; an entry that does
 * not match what is asked for is ignored.
 *
 * Small images are not cached (see webos_texture_cache_worthwhile()): they
 * encode in well under a millisecond, and caching them would only add files.
 */
#ifndef ACWEBOS_TEXTURE_CACHE_H
#define ACWEBOS_TEXTURE_CACHE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Identifies one source image: a hash of its bytes plus its format and size. */
typedef struct WebosTextureKey {
    uint64_t hash;
    uint32_t source_format; /**< GL enum of the BC format it came from. */
    uint32_t width, height;
} WebosTextureKey;

/** Builds the key for @p size bytes of BC @p data in @p source_format at @p width x @p height. */
WebosTextureKey webos_texture_cache_key(uint32_t source_format, int width, int height, const void *data, size_t size);

/** Whether an image of @p width x @p height is large enough to be worth caching. */
int webos_texture_cache_worthwhile(int width, int height);

/**
 * Looks @p key up.
 * @param[out] format GL enum of the cached ETC2 format.
 * @param[out] size   Bytes returned.
 * @return malloc'd ETC2 data, or NULL when there is no valid entry.
 */
unsigned char *webos_texture_cache_load(const WebosTextureKey *key, uint32_t *format, size_t *size);

/**
 * Stores @p size bytes of ETC2 @p format data for @p key. Skipped (silently)
 * when the data folder is short of space or cannot be written.
 */
void webos_texture_cache_store(const WebosTextureKey *key, uint32_t format, const void *data, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* ACWEBOS_TEXTURE_CACHE_H */
