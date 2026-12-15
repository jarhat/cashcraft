#ifndef NETCRAFT_ATMOSPHERE_H
#define NETCRAFT_ATMOSPHERE_H

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MAX_BURSTS 16

typedef struct {
    float position[3];
    float age;
} DepartureBurst;

typedef struct {
    float storm, target, celebration;
    DepartureBurst bursts[MAX_BURSTS];
    int count;
} Atmosphere;

static inline void weather_update(Atmosphere *sky, const char *packet) {
    if (strncmp(packet, "WX,", 3) || packet[3] < '0' || packet[3] > '9') return;
    char *end;
    float pending = strtoul(packet + 3, &end, 10);
    if (strcmp(end, ",0") && strcmp(end, ",1")) return;
    sky->target = pending / (pending + 400.0f);
    if (end[1] == '1') sky->celebration = 1.0f;
}

static inline void departure_burst(Atmosphere *sky, const float position[3]) {
    if (sky->count == MAX_BURSTS) return;
    DepartureBurst *burst = &sky->bursts[sky->count++];
    memcpy(burst->position, position, sizeof(burst->position));
    burst->age = 0;
}

static inline void atmosphere_tick(Atmosphere *sky, float dt) {
    sky->storm += (sky->target - sky->storm) * fminf(dt * 0.5f, 1.0f);
    sky->celebration = fmaxf(0, sky->celebration - dt / 3.0f);
    for (int i = sky->count - 1; i >= 0; --i) {
        sky->bursts[i].age += dt;
        if (sky->bursts[i].age >= 1.0f) sky->bursts[i] = sky->bursts[--sky->count];
    }
}

#endif
