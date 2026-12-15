#ifndef NETCRAFT_LIGHTING_H
#define NETCRAFT_LIGHTING_H

#include "config.h"
#include "worldgen/world.h"

#define XZ_SIZE (CHUNK_SIZE * 3 + 2)
#define XZ_LO (CHUNK_SIZE)
#define XZ_HI (CHUNK_SIZE * 2 + 1)
#define Y_SIZE (WORLD_MAX_Y - WORLD_MIN_Y + 3)
#define XYZ(x, y, z) ((y) * XZ_SIZE * XZ_SIZE + (x) * XZ_SIZE + (z))
#define XZ(x, z) ((x) * XZ_SIZE + (z))

// A level-15 source reaches at most 4089 cells (Manhattan radius 14).
// Breadth-first order writes each cell at its brightest level on first visit.
static inline void light_fill(const char *opaque, char *light, int x, int y, int z, int w) {
    if (w < 1 || w > 15 || y < 0 || y >= Y_SIZE ||
        x + w <= XZ_LO || x - w >= XZ_HI ||
        z + w <= XZ_LO || z - w >= XZ_HI) return;
    // The surrounding chunks leave more than a full light radius on each side.
    _Static_assert(CHUNK_SIZE >= 29, "light propagation requires a complete border");
    const int layer = XZ_SIZE * XZ_SIZE;
    const int offsets[] = {-1, 1, -XZ_SIZE, XZ_SIZE, -layer, layer};
    int queue[4096];
    int first = XYZ(x, y, z);
    if (light[first] >= w) return;
    light[first] = w;
    queue[0] = first;
    int tail = 1;
    for (int head = 0; head < tail; ++head) {
        int cell = queue[head];
        int level = light[cell] - 1;
        if (!level) continue;
        for (int i = 0; i < 6; ++i) {
            int next = cell + offsets[i];
            if (next < 0 || next >= layer * Y_SIZE ||
                opaque[next] || light[next] >= level) continue;
            light[next] = level;
            queue[tail++] = next;
        }
    }
}

#endif
