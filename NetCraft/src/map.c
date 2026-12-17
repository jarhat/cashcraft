#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <stdio.h>
#include "map.h"

#ifdef __clang__
__attribute__((no_sanitize("undefined")))
#endif
int hash_int(int key) {
    key = ~key + (key << 15);
    key = key ^ (key >> 12);
    key = key + (key << 2);
    key = key ^ (key >> 4);
    key = key * 2057;
    key = key ^ (key >> 16);
    return key;
}

int hash(int x, int y, int z) {
    x = hash_int(x);
    y = hash_int(y);
    z = hash_int(z);
    return x ^ y ^ z;
}

void map_alloc(Map *map, int dx, int dy, int dz, int mask) {
    map->blocks = NULL;
    map->dx = dx;
    map->dy = dy;
    map->dz = dz;
    map->mask = mask;
    map->size = 0;
    map->data = (MapEntry *)calloc(map->mask + 1, sizeof(MapEntry));
}

void map_alloc_blocks(Map *map, int p, int q) {
    // Most terrain (including clouds) fits below world Y=133. Allocate
    // the upper layers only when a mountain or player edit reaches them.
    unsigned bytes = BLOCK_LAYER * (133 - WORLD_MIN_Y);
    *map = (Map){.dx = p * CHUNK_SIZE - 1, .dy = WORLD_MIN_Y,
        .dz = q * CHUNK_SIZE - 1, .mask = bytes - 1, .blocks = calloc(bytes, 1)};
    if (!map->blocks) {
        perror("terrain blocks");
        exit(1);
    }
}

void map_free(Map *map) {
    free(map->data);
    free(map->blocks);
}

void map_copy(Map *dst, Map *src) {
    *dst = *src;
    size_t bytes = (src->mask + 1) * (src->blocks ? 1 : sizeof(MapEntry));
    void *copy = malloc(bytes);
    if (!copy) {
        perror("chunk snapshot");
        exit(1);
    }
    if (src->blocks) dst->blocks = memcpy(copy, src->blocks, bytes);
    else dst->data = memcpy(copy, src->data, bytes);
}

bool map_set(Map *map, int x, int y, int z, int w) {
    if (map->blocks) {
        x -= map->dx;
        y -= map->dy;
        z -= map->dz;
        if ((unsigned)x >= BLOCK_WIDTH || (unsigned)y >= BLOCK_HEIGHT ||
            (unsigned)z >= BLOCK_WIDTH || w < -128 || w > 127) return false;
        unsigned i = y * BLOCK_LAYER + x * BLOCK_WIDTH + z;
        if (i > map->mask) {
            if (!w) return false;
            unsigned bytes = BLOCK_LAYER * BLOCK_HEIGHT;
            signed char *blocks = realloc(map->blocks, bytes);
            if (!blocks) {
                perror("upper terrain layers");
                exit(1);
            }
            memset(blocks + map->mask + 1, 0, bytes - map->mask - 1);
            map->blocks = blocks;
            map->mask = bytes - 1;
        }
        int old = map->blocks[i];
        if (old == w) return false;
        if (!old) map->size++;
        if (!w) map->size--;
        map->blocks[i] = w;
        return true;
    }
    unsigned int index = hash(x, y, z) & map->mask;
    x -= map->dx;
    y -= map->dy;
    z -= map->dz;
    if ((unsigned)x > MAP_XZ_MAX || (unsigned)y > MAP_Y_MAX ||
        (unsigned)z > MAP_XZ_MAX || w < -128 || w > 127) return false;
    MapEntry *entry = map->data + index;
    int overwrite = 0;
    while (!EMPTY_ENTRY(entry)) {
        if (entry->e.x == x && entry->e.y == y && entry->e.z == z) {
            overwrite = 1;
            break;
        }
        index = (index + 1) & map->mask;
        entry = map->data + index;
    }
    if (overwrite) {
        if (entry->e.w != w) {
            entry->e.w = w;
            return true;
        }
    }
    else if (w) {
        entry->e.x = x;
        entry->e.y = y;
        entry->e.z = z;
        entry->e.w = w;
        entry->e.used = 1;
        map->size++;
        if (map->size * 2 > map->mask) {
            map_grow(map);
        }
        return true;
    }
    return false;
}

int map_get(Map *map, int x, int y, int z) {
    if (map->blocks) {
        x -= map->dx;
        y -= map->dy;
        z -= map->dz;
        if ((unsigned)x >= BLOCK_WIDTH || (unsigned)y >= BLOCK_HEIGHT ||
            (unsigned)z >= BLOCK_WIDTH) return 0;
        unsigned i = y * BLOCK_LAYER + x * BLOCK_WIDTH + z;
        return i <= map->mask ? map->blocks[i] : 0;
    }
    unsigned int index = hash(x, y, z) & map->mask;
    x -= map->dx;
    y -= map->dy;
    z -= map->dz;
    if ((unsigned)x > MAP_XZ_MAX || (unsigned)y > MAP_Y_MAX ||
        (unsigned)z > MAP_XZ_MAX) return 0;
    MapEntry *entry = map->data + index;
    while (!EMPTY_ENTRY(entry)) {
        if (entry->e.x == x && entry->e.y == y && entry->e.z == z) {
            return entry->e.w;
        }
        index = (index + 1) & map->mask;
        entry = map->data + index;
    }
    return 0;
}

void map_grow(Map *map) {
    Map new_map = {0};
    new_map.dx = map->dx;
    new_map.dy = map->dy;
    new_map.dz = map->dz;
    new_map.mask = (map->mask << 1) | 1;
    new_map.size = 0;
    new_map.data = (MapEntry *)calloc(new_map.mask + 1, sizeof(MapEntry));
    MAP_FOR_EACH(map, ex, ey, ez, ew) {
        map_set(&new_map, ex, ey, ez, ew);
    } END_MAP_FOR_EACH;
    free(map->data);
    map->mask = new_map.mask;
    map->size = new_map.size;
    map->data = new_map.data;
}
