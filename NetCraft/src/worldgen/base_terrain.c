#include "base_terrain.h"
#include "noise.h"
#include "../config.h"
#include "../item.h"
#include <stdint.h>

int deep_stone(int x, int y, int z) {
    if (y >= 16) return Item_STONE;
    uint32_t hash = (uint32_t)x * 0x9e3779b1u ^ (uint32_t)y * 0x85ebca77u ^ (uint32_t)z * 0xc2b2ae3du;
    hash ^= hash >> 16;
    hash *= 0x7feb352du;
    hash ^= hash >> 15;
    if ((hash & 8191u) == 0) return Item_REDSTONE_ORE;
    if ((hash & 2047u) == 1) return Item_LAPIS_LAZULI_ORE;
    return Item_STONE;
}

static int cave_is_solid(int x, int y, int z) {
    float ax = x * .005, az = z * .02, bx = x * .02, bz = z * .005;
    float py = y * .005;
    float a = noise3(ax, py, az);
    float b = noise3(bx, py, bz);
    // Two normalized simplex fields sum to 1.25 at a raw sum of half
    // the octave weight. Each noise3 sample is bounded by 4 (four corners,
    // each contributing at most 32 * max((.6-r*r)^4 * sqrt(2)*r) < 1).
    // The remaining three octaves can shift the sum by at most .421.
    if (a + b < .10f) return 1;
    if (a + b > .95f) return 0;

    float weight = 1, amp = 1, freq = 1;
    for (int octave = 1; octave < 4; octave++) {
        amp *= .05f;
        freq *= 5;
        weight += amp;
        a += noise3(ax * freq, py * freq, az * freq) * amp;
        b += noise3(bx * freq, py * freq, bz * freq) * amp;
        // After octave two, the remaining raw sum can move by at most
        // 8 * (.0025 + .000125) = .021 around the final cutoff .5263125.
        if (octave == 1) {
            if (a + b < .505f) return 1;
            if (a + b > .548f) return 0;
        }
    }
    return (1 + a / weight) / 2 + (1 + b / weight) / 2 < 1.25f;
}

void generateBaseTerrain(int dx, int dz, int x, int z, int start_h, int h, int flag, world_func func, void *arg) {
    for (int y = start_h; y < h; y++) {
        if (y < 4 || y > h - 2 || cave_is_solid(x, y, z)) {
            func(x, y, z, deep_stone(x, y, z) * flag, arg);
        }
    }
}
