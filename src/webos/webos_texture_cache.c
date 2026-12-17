/**
 * @file webos_texture_cache.c
 * @brief Implementation of the ETC2 texture cache (see webos_texture_cache.h).
 *
 * Entry file: etc2_cache/<16 hex digits of the hash>.etc2
 *   EntryHeader (40 bytes, in the TV's own byte order), then the
 *   ETC2 data exactly as uploaded.
 */
#include "webos_texture_cache.h"

#include "webos_etc2.h"
#include "webos_transfer.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>

#define ENTRY_MAGIC 0x43324541u /* "AE2C" */
#define ENTRY_VERSION 1u

/** Images below this many pixels are encoded each time instead of cached (256x256). */
static const long long kMinCachedPixels = 256LL * 256LL;
/** Space left free on the data folder's storage: the cache never fills the TV. */
static const unsigned long long kKeepFreeBytes = 512ULL * 1024ULL * 1024ULL;

typedef struct {
    uint32_t magic, version;
    uint32_t source_format, width, height; /**< What the entry was made from. */
    uint32_t format;                       /**< ETC2 GL enum of the data. */
    uint32_t data_size;
    uint32_t reserved;
    uint64_t hash;
} EntryHeader;

WebosTextureKey webos_texture_cache_key(uint32_t source_format, int width, int height, const void *data, size_t size)
{
    /* 64-bit multiply-xorshift hash over 8-byte words: fast on the TV's CPU and,
     * with the format and size alongside, collision-free in practice for a
     * texture pack's few thousand files. */
    const uint64_t kMultiplier = 0x9E3779B97F4A7C15ULL;
    uint64_t hash = 0xCBF29CE484222325ULL ^ ((uint64_t)size * kMultiplier);
    const unsigned char *bytes = (const unsigned char *)data;
    size_t i = 0;
    for (; i + 8 <= size; i += 8) {
        uint64_t word;
        memcpy(&word, bytes + i, sizeof(word));
        hash ^= word;
        hash *= kMultiplier;
        hash ^= hash >> 29;
    }
    uint64_t tail = 0;
    for (size_t shift = 0; i < size; ++i, shift += 8)
        tail |= (uint64_t)bytes[i] << shift;
    hash ^= tail;
    hash *= kMultiplier;
    hash ^= hash >> 32;

    WebosTextureKey key;
    key.hash          = hash;
    key.source_format = source_format;
    key.width         = (uint32_t)width;
    key.height        = (uint32_t)height;
    return key;
}

int webos_texture_cache_worthwhile(int width, int height)
{
    return (long long)width * (long long)height >= kMinCachedPixels;
}

/** Writes the entry path for @p key into @p path. @return 0 on success. */
static int entry_path(const WebosTextureKey *key, char *path, size_t size, const char *suffix)
{
    const int written = snprintf(path, size, "%s/%016llx%s", ACWEBOS_ETC2_CACHE_DIR, (unsigned long long)key->hash, suffix);
    return written > 0 && (size_t)written < size ? 0 : -1;
}

unsigned char *webos_texture_cache_load(const WebosTextureKey *key, uint32_t *format, size_t *size)
{
    char path[64];
    if (entry_path(key, path, sizeof(path), ".etc2") != 0)
        return NULL;
    FILE *file = fopen(path, "rb");
    if (!file)
        return NULL;

    EntryHeader header;
    unsigned char *data = NULL;
    if (fread(&header, sizeof(header), 1, file) == 1 && header.magic == ENTRY_MAGIC && header.version == ENTRY_VERSION &&
        header.hash == key->hash && header.source_format == key->source_format && header.width == key->width &&
        header.height == key->height &&
        header.data_size == webos_etc2_size((int)header.format, (int)header.width, (int)header.height) &&
        header.data_size != 0) {
        data = (unsigned char *)malloc(header.data_size);
        if (data && fread(data, 1, header.data_size, file) != header.data_size) {
            free(data);
            data = NULL;
        }
    }
    fclose(file);
    if (data) {
        *format = header.format;
        *size   = header.data_size;
    }
    return data;
}

/** Whether the data folder's storage has room for @p bytes beyond kKeepFreeBytes. */
static int has_room(size_t bytes)
{
    struct statvfs info;
    if (statvfs(".", &info) != 0)
        return 0;
    const unsigned long long available = (unsigned long long)info.f_bavail * (unsigned long long)info.f_frsize;
    return available > kKeepFreeBytes + bytes;
}

void webos_texture_cache_store(const WebosTextureKey *key, uint32_t format, const void *data, size_t size)
{
    static int s_warned = 0;
    if (size == 0 || size > 0xFFFFFFFFu || !has_room(size + sizeof(EntryHeader)))
        return;
    if (mkdir(ACWEBOS_ETC2_CACHE_DIR, 0755) != 0 && errno != EEXIST)
        return;

    char path[64], temporary[64];
    if (entry_path(key, path, sizeof(path), ".etc2") != 0 || entry_path(key, temporary, sizeof(temporary), ".part") != 0)
        return;

    EntryHeader header;
    memset(&header, 0, sizeof(header));
    header.magic         = ENTRY_MAGIC;
    header.version       = ENTRY_VERSION;
    header.source_format = key->source_format;
    header.width         = key->width;
    header.height        = key->height;
    header.format        = format;
    header.data_size     = (uint32_t)size;
    header.hash          = key->hash;

    FILE *file = fopen(temporary, "wb");
    if (!file)
        return;
    const int ok = fwrite(&header, sizeof(header), 1, file) == 1 && fwrite(data, 1, size, file) == size;
    if (fclose(file) != 0 || !ok || rename(temporary, path) != 0) {
        remove(temporary);
        if (!s_warned)
            fprintf(stderr, "[AC/webOS] could not write to %s (%s)\n", ACWEBOS_ETC2_CACHE_DIR, strerror(errno));
        s_warned = 1;
    }
}
