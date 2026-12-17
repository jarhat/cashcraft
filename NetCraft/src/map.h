#ifndef _map_h_
#define _map_h_

#include <stdbool.h>
#include "config.h"
#include "worldgen/world.h"

#define BLOCK_WIDTH (CHUNK_SIZE + 2)
#define BLOCK_LAYER (BLOCK_WIDTH * BLOCK_WIDTH)
#define BLOCK_HEIGHT (WORLD_MAX_Y - WORLD_MIN_Y + 1)
#define MAP_XZ_MAX 127
#define MAP_Y_MAX 511
#define EMPTY_ENTRY(entry) (!(entry)->e.used)

#define MAP_FOR_EACH(map, ex, ey, ez, ew) \
    MAP_FOR_RANGE(map, 0, (map)->mask + 1, ex, ey, ez, ew)

#define MAP_FOR_RANGE(map, first, end, ex, ey, ez, ew) \
    for (unsigned int i = (first); i < (end); i++) { \
        MapEntry packed; \
        const MapEntry *entry = map_entry(map, i, &packed); \
        if (!entry) continue; \
        int ex = entry->e.x + map->dx; \
        int ey = entry->e.y + map->dy; \
        int ez = entry->e.z + map->dz; \
        int ew = entry->e.w;

#define END_MAP_FOR_EACH }

typedef struct {
    // Keep entries to one word while supporting 9-bit relative heights.
    struct {
        unsigned int x : 7;
        unsigned int y : 9;
        unsigned int z : 7;
        signed int w : 8;
        unsigned int used : 1;
    } e;
} MapEntry;

typedef struct {
    int dx;
    int dy;
    int dz;
    unsigned int mask;
    unsigned int size;
    MapEntry *data;
    signed char *blocks;
} Map;

// Terrain uses implicit coordinates, while sparse light maps use hash slots.
static inline const MapEntry *map_entry(const Map *map, unsigned i, MapEntry *packed) {
    if (!map->blocks) {
        const MapEntry *entry = map->data + i;
        return EMPTY_ENTRY(entry) ? 0 : entry;
    }
    int w = map->blocks[i];
    if (!w) return 0;
    packed->e.x = i / BLOCK_WIDTH % BLOCK_WIDTH;
    packed->e.y = i / BLOCK_LAYER;
    packed->e.z = i % BLOCK_WIDTH;
    packed->e.w = w;
    packed->e.used = 1;
    return packed;
}

void map_alloc_blocks(Map *map, int p, int q);
void map_alloc(Map *map, int dx, int dy, int dz, int mask);
void map_free(Map *map);
void map_copy(Map *dst, Map *src);
void map_grow(Map *map);
bool map_set(Map *map, int x, int y, int z, int w);
int map_get(Map *map, int x, int y, int z);

#endif
