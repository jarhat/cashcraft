#include "../config.h"
#include "../item.h"
#include "noise.h"
#include "world.h"
#include "base_terrain.h"
#include "biome_temperate.h"
#include "biome_desert.h"
#include "biome_rainforest.h"
#include "biome_taiga.h"
#include <math.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdlib.h>

static int phase64(int coordinate) {
    return (int)((uint32_t)coordinate & 63u);
}

int world_stream_direction(int x) {
    int phase = phase64(x);
    return phase < 36 ? 1 : phase > 36 ? -1 : 0;
}

static int stream_height(int x) {
    return -18 + abs(phase64(x) - 36) / 4;
}

int world_stream(int x, int z, int *bottom, int *top) {
    int lane = phase64(z);
    int bend = abs(phase64(x) - 36) / 4 - 5;
    int water = abs(lane - (16 + bend));
    int lava = abs(lane - (48 - bend));
    *bottom = stream_height(x);
    int upstream = x - world_stream_direction(x);
    *top = phase64(x) == 0 || phase64(x) == 63 ? *bottom : stream_height(upstream);
    if (*top < *bottom) *top = *bottom;
    int phase = phase64(x);
    int water_width = 2 + (phase >= 7 && phase <= 12);
    int lava_width = 2 + (phase >= 50 && phase <= 60) + (phase >= 53 && phase <= 57);
    return water <= water_width ? Item_WATER : lava <= lava_width ? Item_LAVA : Item_EMPTY;
}

static void generate_underworld(int x, int z, int flag, world_func func, void *arg) {
    int height, top;
    int material = world_stream(x, z, &height, &top);
    func(x, WORLD_MIN_Y, z, Item_BEDROCK * flag, arg);
    func(x, WORLD_MIN_Y + 1, z, Item_LAVA * flag, arg);
    func(x, WORLD_MIN_Y + 2, z, Item_LAVA * flag, arg);
    // Shafts off the stream banks expose the lava below the old floor.
    int vent = abs(phase64(x) - 24) <= 1 && abs(phase64(z) - 28) <= 1;
    if (!vent) func(x, DEEP_BEDROCK_Y, z, Item_BEDROCK * flag, arg);
    if (material) {
        for (int y = DEEP_BEDROCK_Y + 1; y < height; y++) {
            func(x, y, z, deep_stone(x, y, z) * flag, arg);
        }
        for (int y = height; y <= top; y++) {
            func(x, y, z, material * flag, arg);
        }
    } else {
        int bottom, unused;
        int bank = (world_stream(x, z - 1, &bottom, &unused) ||
                    world_stream(x, z + 1, &bottom, &unused)) ? height : -20;
        if (bank == -20 && simplex2(x * .05f, z * .05f, 2, .5f, 2) > .62f) {
            bank += 2;
        }
        for (int y = DEEP_BEDROCK_Y + 1; !vent && y <= bank; y++) {
            func(x, y, z, deep_stone(x, y, z) * flag, arg);
        }
    }
}

int world_spawn_x(void) {
    return WORLD_SPAWN_X;
}

static int mina_deposit(int x, int z) {
    uint32_t hash = (uint32_t)x * 0x8da6b343u ^ (uint32_t)z * 0xd8163841u;
    hash ^= hash >> 16;
    hash *= 0x7feb352du;
    hash ^= hash >> 15;
    return (hash & 31u) == 0;
}

static int terrain_height(int x, int z) {
    float f = simplex2(x * 0.003f, z * 0.003f, 4, 0.5f, 2.0f);
    float ridge = simplex2(-x * 0.00015f, -z * 0.00015f, 2, 16.0f, 2.0f)
        * simplex2(-x * 0.0015f, -z * 0.0015f, 2, 16.0f, 2.0f) * 100;
    float classic = simplex2(x * .01f, z * .01f, 4, .5f, 2.0f)
        * (16.0f + 32.0f * simplex2(-x * .01f, -z * .01f, 2, .9f, 2.0f));
    int h = f * (100.0f + ridge) + (classic - 16.0f) * .75f;
    return h < 1 ? 1 : h;
}

static const int lake_level = WORLD_LAKE_LEVEL;

static float lake_radius(int x, int z) {
    float east_x = (float)x - 80, east_z = z;
    float north_x = ((float)x + 42) * 1.15f, north_z = (float)z - 119;
    float distance2 = fminf(east_x * east_x + east_z * east_z,
                            north_x * north_x + north_z * north_z);
    if (distance2 >= 60 * 60) return 60;

    // Vary the shoreline, fading the displacement at the deep center and dry rim.
    float radius = sqrtf(distance2);
    float influence = fminf(1, fminf(radius / 24, (60 - radius) / 16));
    float shore = simplex2(x * .045f, z * .045f, 3, .5f, 2);
    return radius + (shore - .5f) * 7 * influence;
}

static Biome classic_biome(int x, int z);
static atomic_int legacy_radius = 256;

void world_set_legacy_radius(int radius) {
    if (radius >= 256) atomic_store(&legacy_radius, radius);
}

static float smooth(float t) {
    if (t <= 0) return 0;
    if (t >= 1) return 1;
    return t * t * (3 - 2 * t);
}

static float frontier(int x, int z) {
    float distance = fmaxf(fabsf((float)x), fabsf((float)z));
    return smooth((distance - atomic_load_explicit(&legacy_radius, memory_order_relaxed)) / 128);
}

static Biome climate(int x, int z, float blend, float *tree_threshold) {
    *tree_threshold = .84f;
    if (!blend) return classic_biome(x, z);
    float heat = simplex2(x * .0016f, z * .0016f, 2, .4f, 2);
    float rain = simplex2(z * .002f + 47, x * .002f - 19, 2, .4f, 2);
    if (blend < 1) {
        // Start each transition inside the original biome's climate.
        static const float temperatures[] = {.48f, .75f, .75f, .2f};
        static const float moisture[] = {.5f, .2f, .8f, .5f};
        Biome old = classic_biome(x, z);
        heat = temperatures[old] + (heat - temperatures[old]) * blend;
        rain = moisture[old] + (rain - moisture[old]) * blend;
    }
    if (heat < .32f) return Biome_TAIGA;
    if (heat > .53f && rain < .38f) return Biome_DESERT;
    if (heat > .53f && rain > .62f) return Biome_RAINFOREST;
    *tree_threshold += blend * (.16f - .25f * smooth((rain - .32f) / .32f));
    return Biome_TEMPERATE;
}

Biome biome_at_pos(int x, int z) {
    float threshold;
    return climate(x, z, frontier(x, z), &threshold);
}

static float valley(int x, int z) {
    // A continuous warped coordinate keeps the channel connected across chunks.
    float bend = simplex2(x * .0014f, z * .0004f, 2, .35f, 2);
    float lane = z + 150 * (bend - .5f);
    float distance = fabsf(lane - 384 * roundf(lane / 384));
    float width = 6 + 22 * smooth((simplex2(x * .003f, z * .0007f, 1, 0, 2) - .6f) * 4);
    if (distance < width) return lake_level - 1 - 6 * smooth(1 - distance / width);
    float hills = simplex2(x * .003f, z * .003f, 4, .5f, 2);
    float ridge = simplex2(-x * .0015f, -z * .0015f, 2, .4f, 2);
    float upland = 12 + hills * (33 + 82 * ridge * ridge);
    float rise = smooth((distance - width) / 92);
    // Fade ridges in above the floodplain, without cutting the river channel.
    float spine = 1 - fabsf(2 * simplex2(x * .008f, z * .005f, 2, .35f, 2) - 1);
    float relief = smooth((ridge - .32f) * 2) * spine * spine;
    return lake_level + rise * (upland + 14 * rise * relief);
}

static int sample_surface(int x, int z, Biome *biome, int *water, float *tree_threshold) {
    float blend = frontier(x, z);
    *biome = climate(x, z, blend, tree_threshold);
    static const int canopy[] = {7, 20, 53, 29};
    int max_h = WORLD_MAX_Y - 32 - canopy[*biome];
    float radius = lake_radius(x, z);
    int basin_water = radius <= 44;
    int h;
    if (blend) {
        float height = valley(x, z);
        basin_water = height < lake_level;
        if (blend < 1) {
            float original = 31 + terrain_height(x, z);
            // Lift low dry ground before introducing water so the transition
            // never exposes the side of a river above the surrounding land.
            if (original < lake_level) {
                original += (lake_level - original) * smooth(blend * 2);
            }
            if (height < lake_level) {
                height = lake_level + (height - lake_level) * smooth(blend * 2 - 1);
                basin_water = height < lake_level;
            }
            height = original + (height - original) * blend;
        }
        h = (int)roundf(height) - 31;
    } else if (radius < 60.0f) {
        float basin = lake_level - 11.0f + 15.0f * radius * radius / (44.0f * 44.0f);
        if (radius > 44.0f) {
            float t = (radius - 44.0f) / 16.0f;
            float blend = t * t * (3 - 2 * t);
            basin += (31 + terrain_height(x, z) - basin) * blend;
        }
        h = (int)roundf(basin) - 31;
    } else {
        h = terrain_height(x, z);
    }
    if (h < 1) h = 1;
    if (h > max_h) h = max_h;
    int surface = 31 + h;
    *water = basin_water && surface < lake_level;
    return surface;
}

int world_surface(int x, int z, Biome *biome, int *water) {
    float threshold;
    return sample_surface(x, z, biome, water, &threshold);
}

void create_world(int p, int q, world_func func, void *arg) {
    create_world_rows(p, q, -1, CHUNK_SIZE + 1, func, arg);
}

void create_world_rows(int p, int q, int first, int end, world_func func, void *arg) {
    int pad = 1;
    for (int dx = first; dx < end; dx++) {
        for (int dz = -pad; dz < CHUNK_SIZE + pad; dz++) {
            int flag = 1;
            if (dx < 0 || dz < 0 ||
                dx >= CHUNK_SIZE || dz >= CHUNK_SIZE) {
                flag = -1;
            }

            int x = p * CHUNK_SIZE + dx;
            int z = q * CHUNK_SIZE + dz;

            Biome biome;
            int submerged;
            float threshold;
            int surface = sample_surface(x, z, &biome, &submerged, &threshold);

            generate_underworld(x, z, flag, func, arg);
            // Small openings in the bedrock connect to the natural deep caves.
            int opening = abs(phase64(x) - 16) <= 1 && abs(phase64(z) - 16) <= 1;
            if (!opening) func(x, 0, z, Item_BEDROCK * flag, arg);
            generateBaseTerrain(
                dx, dz, x, z, opening ? 4 : 1, 32, flag, func, arg
            );

            if (submerged) {
                for (int y = 32; y < surface; y++) {
                    func(x, y, z, Item_DIRT * flag, arg);
                }
                func(x, surface, z, Item_SAND * flag, arg);
                for (int y = surface + 1; y <= lake_level; y++) {
                    func(x, y, z, Item_WATER * flag, arg);
                }
            } else if (biome == Biome_TEMPERATE) {
                generateTemperate(
                    dx, dz, x, z, 32, surface + 1, flag, threshold, func, arg
                );
            } else if (biome == Biome_DESERT) {
                generateDesert(
                    dx, dz, x, z, 32, surface + 1, flag, func, arg
                );
            } else if (biome == Biome_RAINFOREST) {
                generateRainforest(
                    dx, dz, x, z, 32, surface + 1, flag, func, arg
                );
            } else if (biome == Biome_TAIGA) {
                generateTaiga(
                    dx, dz, x, z, 32, surface + 1, flag, frontier(x, z) >= 1, func, arg
                );
            }

            if (!submerged && (x != WORLD_SPAWN_X || z != 0) && mina_deposit(x, z)) {
                func(x, surface, z, Item_MINA_ORE * flag, arg);
            }

            /* Clouds */
            for (int y = 128; y < 132; y++) {
                if (simplex3(
                    x * 0.01f, y * 0.1f, z * 0.01f,
                    8, 0.5f, 2.0f
                ) > 0.75f) {
                    func(x, y, z, 16 * flag, arg);
                }
            }
        }
    }
}

static Biome classic_biome(int x, int z) {
    /*
     * Use floating-point division so BIOME_SIZE values greater than 1
     * don't make (1 / BIOME_SIZE) evaluate to zero.
     */
    float biome_scale = 0.0005f / (float) BIOME_SIZE;

    float biomen = simplex2(-x * biome_scale, -z * biome_scale, 2, 0.35f, 2.0f);
    float spawn_distance = hypotf((float)(x - WORLD_SPAWN_X), (float)z);
    if (spawn_distance < 112.0f) {
        float influence = fminf(1.0f, (112.0f - spawn_distance) / 48.0f);
        float boundary = -65.0f + 18.0f * (simplex2(x * .025f, z * .025f, 2, .5f, 2) - .5f);
        float local = fmaxf(.55f, fminf(.9f, .75f + ((float)x - boundary) * .006f));
        biomen += (local - biomen) * influence;
    }

    Biome biome = Biome_max;

    if (biomen > (1.0f / 4.0f)) {
        biome = Biome_TEMPERATE;
    }
    if (biomen > (2.0f / 4.0f)) {
        biome = Biome_DESERT;
    }
    if (biomen > (3.0f / 4.0f)) {
        biome = Biome_RAINFOREST;
    }
    if (biome == Biome_max) {
        biome = Biome_TAIGA;
    }

    return biome;
}
