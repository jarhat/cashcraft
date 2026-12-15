#ifndef _animals_h_
#define _animals_h_

#include "attrib.h"
#include <stdbool.h>

#define ANIMAL_NAME_LENGTH 15
#define ZOMBIE_HEALTH 3

void animals_update(unsigned int id, float x, float y, float z, int heading, const char *name, bool pacified, int species, int health);
typedef enum { ZOMBIE, BRUTE, GOLEM, WRAITH, REGENT, MONSTER_COUNT } Monster;
Monster transaction_monster(unsigned int bytes, const char *kind);
void animals_transaction(unsigned int id, unsigned int bytes, const char *kind);
void animals_remove(unsigned int id);
void animals_clear(void);
void animals_shutdown(void);
void animals_render(Attrib *attrib, float *view, float x, float y, float z, int radius, bool night);
void animals_render_names(Attrib *attrib, float *view, float x, float y, float z, bool night);
unsigned int animals_target(float x, float y, float z, float vx, float vy, float vz, float *distance);
float animals_nearest_distance(float x, float y, float z, float range);

#endif
