#include <assert.h>
#include <string.h>
#include "../NetCraft/src/cube.h"
#include "../NetCraft/src/item.h"

static void check_faces(const float *full, const float *compact, int faces) {
    const int indices[] = {0, 1, 2, 0, 3, 1};
    for (int face = 0; face < faces; face++) {
        for (int triangle = 0; triangle < 2; triangle++) {
            // A cyclic permutation preserves winding; reversing a face does not.
            int matched = 0;
            for (int shift = 0; shift < 3; shift++) {
                int same = 1;
                for (int v = 0; v < 3; v++) {
                    int src = 6 * face + 3 * triangle + (v + shift) % 3;
                    int dst = 4 * face + indices[3 * triangle + v];
                    same &= memcmp(full + 10 * src, compact + 10 * dst, 10 * sizeof(float)) == 0;
                }
                matched |= same;
            }
            assert(matched);
        }
    }
}

int main(void) {
    init_blocks();
    assert(block_id_by_name("Spruce Wood Log") == Item_SPRUCE_WOOD);
    assert(block_id_by_name("Spruce Leaves") == Item_SPRUCE_LEAVES);
    float full[6 * 60], compact[6 * 40], ao[6][4] = {0}, light[6][4] = {0};
    for (int flip = 0; flip < 2; flip++) {
        for (int face = 0; face < 6; face++) ao[face][flip] = 0.75f;
        make_cube(full, ao, light, 1, 1, 1, 1, 1, 1, 3, 5, 7, .5f, Item_GRASS, false);
        make_cube(compact, ao, light, 1, 1, 1, 1, 1, 1, 3, 5, 7, .5f, Item_GRASS, true);
        check_faces(full, compact, 6);
    }
    make_plant(full, .3f, .8f, 2, 3, 4, .5f, Item_TALL_GRASS, 37, false);
    make_plant(compact, .3f, .8f, 2, 3, 4, .5f, Item_TALL_GRASS, 37, true);
    check_faces(full, compact, 4);
}
