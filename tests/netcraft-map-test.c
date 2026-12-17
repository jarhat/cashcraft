#include <assert.h>
#include <stdbool.h>
#include "../NetCraft/src/map.h"
#include "../NetCraft/src/worldgen/world.h"

int main(void) {
    Map map;
    map_alloc(&map, -1, WORLD_MIN_Y, -1, 3);
    assert(map_set(&map, -1, WORLD_MIN_Y, -1, -65));
    assert(map_set(&map, 0, -18, 0, 12));
    assert(map_set(&map, 0, WORLD_MAX_Y, 0, 6));
    assert(map_get(&map, -1, WORLD_MIN_Y, -1) == -65);
    assert(map_get(&map, 0, -18, 0) == 12);
    assert(map_get(&map, 0, WORLD_MAX_Y, 0) == 6);
    assert(!map_set(&map, 0, WORLD_MIN_Y - 1, 0, 6));
    assert(map_set(&map, 0, -18, 0, 0));
    assert(map_get(&map, 0, -18, 0) == 0);
    map_free(&map);

    map_alloc_blocks(&map, -1, 0);
    assert(map_set(&map, -33, WORLD_MIN_Y, -1, -65));
    assert(map_set(&map, -1, 132, 31, 16));
    assert(map_get(&map, -1, WORLD_MAX_Y, 31) == 0);
    assert(!map_set(&map, -34, 0, 0, 1));
    assert(!map_set(&map, 1, 0, 0, 1));
    assert(!map_set(&map, -1, WORLD_MAX_Y + 1, 0, 1));
    Map snapshot;
    map_copy(&snapshot, &map);
    assert(map_set(&map, 0, WORLD_MAX_Y, 32, -12));
    assert(map_get(&map, -1, 133, 31) == 0);
    assert(map_get(&map, -33, WORLD_MIN_Y, -1) == -65);
    assert(map_get(&snapshot, 0, WORLD_MAX_Y, 32) == 0);
    assert(map_set(&map, -1, 132, 31, 0));
    assert(!map_set(&map, -1, 132, 31, 0));
    assert(map_get(&snapshot, -1, 132, 31) == 16);
    Map *blocks = &map;
    unsigned count = 0;
    MAP_FOR_EACH(blocks, x, y, z, w) {
        assert(w && map_get(blocks, x, y, z) == w);
        count++;
    } END_MAP_FOR_EACH;
    assert(count == 2 && count == map.size);
    map_free(&snapshot);
    map_free(&map);
}
