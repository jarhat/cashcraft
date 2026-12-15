#include <assert.h>
#include "../NetCraft/src/inventory.h"

int main(void) {
    Inventory inventory;
    int items[INVENTORY_COUNT_LEN];
    Inventory_reset(&inventory);
    assert(Inventory_items(&inventory, items) == 0);
    assert(Inventory_snapshot(&inventory, "5:42;83:2,6:3,64,-1,240"));
    assert(Inventory_snapshot(&inventory, "5:42;83:2,6:3,64,-1,240"));
    assert(Inventory_getCount(&inventory, 5) == 42);
    assert(Inventory_getCount(&inventory, 6) == 0);
    assert(!Inventory_snapshot(&inventory, "5:2;256:1"));
    assert(!Inventory_snapshot(&inventory, "5:2;5:1"));
    assert(!Inventory_snapshot(&inventory, "5:4294967296"));
    assert(Inventory_getCount(&inventory, 5) == 42);
    assert(Inventory_snapshot(&inventory, ",6:3,-1,-1,0"));
    assert(Inventory_items(&inventory, items) == 0);
    Inventory_collect(&inventory, 83);
    Inventory_collect(&inventory, 6);
    Inventory_collect(&inventory, 6);
    assert(Inventory_items(&inventory, items) == 2);
    assert(items[0] == 6 && items[1] == 83);
    Inventory_use(&inventory, 6);
    assert(Inventory_items(&inventory, items) == 2);
    Inventory_use(&inventory, 6);
    assert(Inventory_items(&inventory, items) == 1 && items[0] == 83);
    Inventory_reset(&inventory);
    assert(Inventory_items(&inventory, items) == 0);
    return 0;
}
