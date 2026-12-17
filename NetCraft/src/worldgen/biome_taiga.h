#ifndef _biome_taiga_h_
#define _biome_taiga_h_

#include "world.h"
#include <stdbool.h>

void generateTaiga(int dx, int dz, int x, int z, int start_h, int h, int flag, bool spruce, world_func func, void *arg);

#endif // _biome_taiga_h_
