#ifndef _inventory_h_
#define _inventory_h_

#include <stdint.h>
#include "item.h"

#define BELT_SIZE 9

typedef struct {
    #define INVENTORY_COUNT_LEN 256
    uint32_t count[INVENTORY_COUNT_LEN];
    uint8_t belt[BELT_SIZE];
} Inventory;

void Inventory_reset(Inventory *m);
bool Inventory_snapshot(Inventory *m, const char *stacks);
int Inventory_collect(Inventory *m, int w);
int Inventory_use(Inventory *m, int w);
uint32_t Inventory_getCount(Inventory *m, int w);
int Inventory_items(Inventory *m, int *items);
bool Inventory_assign(Inventory *m, int item, int slot);

#endif // _inventory_h_
