#include "inventory.h"
#include <string.h>

static bool read_number(const char **text, uint32_t *number) {
    const char *s = *text;
    uint32_t n = 0;
    while (*s >= '0' && *s <= '9') {
        unsigned digit = *s++ - '0';
        if (n > (UINT32_MAX - digit) / 10) return false;
        n = n * 10 + digit;
    }
    if (!n) return false;
    *number = n;
    *text = s;
    return true;
}

// Apply a complete carried-items field, never a partially parsed delta.
bool Inventory_snapshot(Inventory *m, const char *stacks) {
    Inventory next = {0};
    while (*stacks && *stacks != ',') {
        uint32_t w, n;
        if (!read_number(&stacks, &w) || w >= INVENTORY_COUNT_LEN ||
            next.count[w] || *stacks++ != ':' || !read_number(&stacks, &n)) return false;
        next.count[w] = n;
        if (*stacks == ',' || !*stacks) break;
        if (*stacks++ != ';' || !*stacks || *stacks == ',') return false;
    }
    memcpy(m->count, next.count, sizeof(m->count));
    return true;
}

void Inventory_reset(Inventory *m) {
    *m = (Inventory){0};
}

int Inventory_collect(Inventory *m, int w) {
    if(w > 0 && w < INVENTORY_COUNT_LEN && m->count[w] < UINT32_MAX) {
        m->count[w]++;
        return 1;
    } else {
        return 0;
    }
}

int Inventory_use(Inventory *m, int w) {
    if(w > 0 && w < INVENTORY_COUNT_LEN && m->count[w]) {
        m->count[w]--;
        return 1;
    } else {
        return 0;
    }
}

uint32_t Inventory_getCount(Inventory *m, int w) {
    return w > 0 && w < INVENTORY_COUNT_LEN ? m->count[w] : 0;
}

int Inventory_items(Inventory *m, int *items) {
    int count = 0;
    bool used[INVENTORY_COUNT_LEN] = {false};
    for (int i = 0; i < BELT_SIZE; i++) {
        int w = m->belt[i];
        if (m->count[w]) {
            items[count++] = w;
            used[w] = true;
        }
    }
    for (int w = 1; w < INVENTORY_COUNT_LEN; w++) {
        if (m->count[w] && !used[w]) items[count++] = w;
    }
    return count;
}

bool Inventory_assign(Inventory *m, int item, int slot) {
    if (!Inventory_getCount(m, item) || slot < 0 || slot >= BELT_SIZE) return false;
    int items[INVENTORY_COUNT_LEN] = {0};
    if (slot >= Inventory_items(m, items)) return false;
    for (int i = 0; i < BELT_SIZE; i++) {
        m->belt[i] = items[i] == item ? items[slot] : items[i];
    }
    m->belt[slot] = item;
    return true;
}
