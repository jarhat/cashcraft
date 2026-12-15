#include <assert.h>
#include "../NetCraft/src/atmosphere.h"
#include "../NetCraft/src/lighting.h"

static char opaque[XZ_SIZE * XZ_SIZE * Y_SIZE];
static char light[sizeof(opaque)];

int main(void) {
    // Same source and sample viewed from opposite chunks across a corner.
    int x = XZ_LO, y = 32, z = XZ_LO;
    opaque[XYZ(x, y, z)] = 1;
    light_fill(opaque, light, x, y, z, 15);
    int diagonal = light[XYZ(x + 1, y, z + 1)];
    assert(diagonal == 13);
    assert(light[XYZ(x + 14, y, z)] == 1 && light[XYZ(x + 15, y, z)] == 0);
    x += CHUNK_SIZE;
    z += CHUNK_SIZE;
    light_fill(opaque, light, x, y, z, 15);
    assert(light[XYZ(x + 1, y, z + 1)] == diagonal);
    memset(light, 0, sizeof(light));
    opaque[XYZ(x + 1, y, z)] = 1;
    light_fill(opaque, light, x, y, z, 15);
    assert(light[XYZ(x + 1, y, z)] == 0);
    assert(light[XYZ(x + 2, y, z)] == 11); // around the obstacle
    light_fill(opaque, light, x + 3, y, z, 15);
    assert(light[XYZ(x + 2, y, z)] == 14);
    light_fill(opaque, light, x, 0, z, 15);
    light_fill(opaque, light, x, Y_SIZE - 1, z, 15);
    assert(light[XYZ(x, Y_SIZE - 2, z)] == 14);

    Atmosphere sky = {0};
    weather_update(&sky, "WX,400,0");
    atmosphere_tick(&sky, 0.2f);
    assert(sky.storm > 0 && sky.storm < sky.target && !sky.celebration);
    float first = sky.target;
    weather_update(&sky, "WX,4000,1");
    assert(sky.target > first && sky.celebration > 0);
    weather_update(&sky, "WX,0,0");
    assert(!sky.target && sky.celebration > 0);
    const float position[] = {1, 2, 3};
    for (int i = 0; i < 500; ++i) departure_burst(&sky, position);
    assert(sky.count == MAX_BURSTS);
    atmosphere_tick(&sky, 1.0f);
    assert(!sky.count && sky.celebration > 0);
    atmosphere_tick(&sky, 3.0f);
    assert(!sky.storm && !sky.celebration);
    weather_update(&sky, "WX,-1,1");
    weather_update(&sky, "WX,19,11");
    assert(!sky.target && !sky.celebration);
}
