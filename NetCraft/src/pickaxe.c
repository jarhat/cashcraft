#include <math.h>
#include <stdlib.h>
#include "pickaxe.h"

static int arcade_pixel(int col, int row, bool rapid) {
    int length = col - row;
    int width = abs(col + row - 31);
    if (rapid) {
        if (length < -19 || length > 24) return -1;
        if (length >= 3 && width <= 10) {
            if (width >= 9 || length >= 22) return 0;
            if (length < 7 || (width < 5 && length >= 11 && length < 15)) return 5;
            return width < 7 ? 3 : 2;
        }
        if (width > 7) return -1;
        if (length < -16 || (length >= -6 && length <= -3)) return width >= 6 ? 0 : 3;
        return width % 5 < 2 ? 4 : 0;
    }
    if (length >= -26 && length <= -17 && width <= (length + 26) / 2) return 4;
    if (length > -18 && length <= 15 && width <= 1) return 5;
    int curve = -7 + width * width / 32;
    if (width <= 19 && abs(length - curve) <= 3) {
        if (width < 4) return 2;
        return abs(length - curve) == 3 ? 0 : length > curve ? 1 : 5;
    }
    return width <= 19 && abs(length - (15 - width / 2)) <= 1 ? 3 : -1;
}

static int tool_vertices(float *vertices, int palette) {
    static const float colors[5][6][3] = {
        {{.20f, .16f, .12f}, {.55f, .40f, .24f}, {.20f, .22f, .24f},
         {.61f, .66f, .68f}, {.88f, .91f, .92f}, {.69f, .50f, .28f}},
        {{.20f, .16f, .12f}, {.55f, .40f, .24f}, {.08f, .23f, .17f},
         {.19f, .65f, .40f}, {.48f, .96f, .67f}, {.69f, .50f, .28f}},
        {{.06f, .32f, .18f}, {.13f, .58f, .31f}, {.08f, .23f, .17f},
         {.19f, .65f, .40f}, {.48f, .96f, .67f}, {.28f, .81f, .48f}},
        {{.23f,.12f,.08f}, {.62f,.34f,.16f}, {.07f,.43f,.38f},
         {.94f,.93f,.8f}, {.41f,.98f,.88f}, {.97f,.72f,.34f}},
        {{.07f,.12f,.2f}, {.19f,.24f,.36f}, {.26f,.31f,.44f},
         {.46f,.52f,.68f}, {.33f,.97f,.83f}, {.99f,.7f,.21f}}
    };
    static const float corners[6][2] = {
        {0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}
    };
    int count = 0;
    for (int row = 0; row < PICKAXE_GRID; row++) {
        for (int col = 0; col < PICKAXE_GRID; col++) {
            // Work along and across the shaft so both sides of the head match.
            int along = col - row;
            float across = abs(col + row - (PICKAXE_GRID - 1));
            int pixel = -1;
            if (along >= -15 && along <= 21 && across <= (along >= 20 ? 2 : 3)) {
                pixel = across >= 3 || along == 21 ? 0 : across <= 1 ? 5 : 1;
            }
            float blade = along - (-15.0f + .047f * across * across);
            float thickness = 4.0f - .16f * across;
            if (across <= 16 && fabsf(blade) <= thickness) {
                pixel = across >= 15 || fabsf(blade) > thickness - 1.3f ? 2
                    : blade < -.6f ? 4 : 3;
            }
            if (palette >= 3) pixel = arcade_pixel(col, row, palette == 4);
            if (pixel < 0) continue;
            for (int i = 0; i < 6; i++) {
                float *vertex = vertices + count++ * PICKAXE_VERTEX_COMPONENTS;
                vertex[0] = (col + corners[i][0]) / PICKAXE_GRID;
                vertex[1] = (row + corners[i][1]) / PICKAXE_GRID;
                float shade = 1.0f + .12f * (corners[i][1] - corners[i][0]);
                for (int j = 0; j < 3; j++) {
                    vertex[2 + j] = fminf(1.0f, colors[palette][pixel][j] * shade);
                }
            }
        }
    }
    return count;
}

int pickaxe_vertices(float *vertices, bool mina) {
    return tool_vertices(vertices, mina ? 1 : 0);
}

int admin_axe_vertices(float *vertices) {
    return tool_vertices(vertices, 2);
}

int arcade_tool_vertices(float *vertices, bool rapid) {
    return tool_vertices(vertices, rapid ? 4 : 3);
}

PickaxePose pickaxe_pose(int width, int height, bool mining, double elapsed) {
    float size = fminf(width * .4f, height * .65f);
    PickaxePose pose = {width - size + size * (2.0f / 16.0f), height * .06f, size, 0};
    if (mining) {
        double phase = fmod(elapsed, .18) * (2.0 * 3.141592653589793 / .18);
        pose.angle = .08f * (float)sin(phase);
    }
    return pose;
}
