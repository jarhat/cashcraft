#include "inventory.h"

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
    *m = next;
    return true;
}

void Inventory_reset(Inventory *m) {
    for(int i = 0; i < INVENTORY_COUNT_LEN; i++) {
        m->count[i] = 0;
    }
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
    for (int w = 1; w < INVENTORY_COUNT_LEN; w++) {
        if (m->count[w]) items[count++] = w;
    }
    return count;
}
