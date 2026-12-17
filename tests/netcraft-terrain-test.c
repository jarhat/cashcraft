#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include "../NetCraft/src/config.h"
#include "../NetCraft/src/worldgen/world.h"
#include "../NetCraft/src/worldgen/biome_taiga.h"
#include "../NetCraft/src/item.h"

static int water_z;
static int bank[WORLD_MAX_Y + 1];

static void hash_block(int x, int y, int z, int w, void *arg) {
    unsigned *hash = arg;
    *hash = (((*hash * 31 + x) * 31 + y) * 31 + z) * 31 + w;
}

static void collect_spruce(int x, int y, int z, int w, void *arg) {
    int *counts = arg;
    if (w != Item_SPRUCE_WOOD && w != Item_SPRUCE_LEAVES) return;
    assert(x >= 0 && x < 32 && z >= 0 && z < 32);
    assert(y >= 60 && y < 90);
    counts[w == Item_SPRUCE_LEAVES]++;
}

static void collect(int x, int y, int z, int w, void *arg) {
    if (x == 512 && z == water_z && y >= 32 && y <= WORLD_MAX_Y) {
        bank[y] = w * *(int *)arg;
    }
}

int main(void) {
    // Preserve placement order, including overwritten blocks and padded borders.
    unsigned full = 0, sliced = 0;
    create_world(-3, 0, hash_block, &full);
    for (int row = -1; row <= CHUNK_SIZE; row++) {
        create_world_rows(-3, 0, row, row + 1, hash_block, &sliced);
    }
    assert(full == sliced);
    int counts[2] = {0};
    for (int frontier = 0; frontier < 2; frontier++) {
        for (int x = 0; x < 32; x++) {
            for (int z = 0; z < 32; z++) {
                generateTaiga(x, z, x, z, 32, 60, 1, frontier, collect_spruce, counts);
            }
        }
        if (!frontier) assert(!counts[0] && !counts[1]);
    }
    assert(counts[0] && counts[1] > counts[0]);
    Biome biome;
    int water;
    int spawn = world_surface(WORLD_SPAWN_X, 0, &biome, &water);
    assert(!water && biome == Biome_DESERT);
    int narrow = 1000, wide = 0, previous = 0;
    unsigned biomes = 0;
    for (int x = 384; x < 1408; x++) {
        int width = 0, first = 0, last = 0, height = 0;
        for (int z = -128; z <= 128; z++) {
            int y = world_surface(x, z, &biome, &water);
            assert(y >= 32 && y <= WORLD_MAX_Y);
            assert(biome == biome_at_pos(x, z));
            biomes |= 1u << biome;
            if (z > -128) assert(abs(y - height) <= 5);
            height = y;
            if (!water) continue;
            assert(y < 43);
            if (!width) first = z;
            else assert(z == last + 1);
            last = z;
            width++;
        }
        assert(width > 0);
        if (x > 384) assert(first <= previous && last >= previous);
        previous = (first + last) / 2;
        if (x == 512) water_z = previous;
        if (width < narrow) narrow = width;
        if (width > wide) wide = width;
    }
    assert(wide > 2 * narrow);
    assert(biomes == (1u << Biome_max) - 1);

    int bed = world_surface(512, water_z, &biome, &water);
    assert(water);
    for (int side = -1; side <= 1; side += 2) {
        for (int y = 0; y <= WORLD_MAX_Y; y++) bank[y] = 0;
        create_world(side < 0 ? 15 : 16, (int)floor(water_z / 32.0), collect, &side);
        assert(bank[bed] == Item_SAND);
        for (int y = bed + 1; y <= 43; y++) assert(bank[y] == Item_WATER);
    }
    world_set_legacy_radius(640);
    assert(world_surface(WORLD_SPAWN_X, 0, &biome, &water) == spawn);
    world_surface(512, water_z, &biome, &water);
    assert(!water);
    world_set_legacy_radius(256);
    assert(world_surface(512, water_z, &biome, &water) == bed && water);
}
