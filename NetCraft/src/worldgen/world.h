#ifndef _world_h_
#define _world_h_

#define WORLD_MIN_Y (-27)
#define DEEP_BEDROCK_Y (-24)
#define WORLD_SPAWN_X (-72)
#define WORLD_MAX_Y 255
#define WORLD_LAKE_LEVEL 43

typedef enum {
    Biome_TEMPERATE,
    Biome_DESERT,
    Biome_RAINFOREST,
    Biome_TAIGA,
    Biome_max
} Biome;

typedef void (*world_func)(int, int, int, int, void *);

void create_world(int p, int q, world_func func, void *arg);
void create_world_rows(int p, int q, int first, int end, world_func func, void *arg);
void world_set_legacy_radius(int radius);
int world_stream(int x, int z, int *bottom, int *top);
int world_stream_direction(int x);
int world_spawn_x(void);
int world_surface(int x, int z, Biome *biome, int *water);
Biome biome_at_pos(int x, int z);

#endif // _world_h_
