#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "animals.h"
#include "config.h"
#include "cube.h"
#include "item.h"
#include "matrix.h"
#include "rendering.h"
#include "util.h"

#define ANIMAL_PARTS 8
#define MAX_MOB_HEALTH 10
enum { TIGER = 1, MONKEY, ELEPHANT, GIRAFFE, DEER, FOX, BIRD, FISH, SPECIES_COUNT };

typedef struct {
    unsigned int id;
    float from[3];
    float to[3];
    double updated;
    int heading;
    bool pacified;
    int health;
    int species;
    Monster monster;
    MobTransaction tx;
    char name[ANIMAL_NAME_LENGTH + 1];
} Animal;

static Animal *animals;
static size_t animal_count;
static size_t animal_capacity;
static GLuint animal_buffer;
static GLuint zombie_buffers[MONSTER_COUNT][2];
static int zombie_parts[MONSTER_COUNT];
static GLuint marking_buffers[16][4][2];
static GLuint wildlife_buffers[SPECIES_COUNT][2];
static int wildlife_parts[SPECIES_COUNT];

static void interpolate_position(const Animal *animal, double now, float *position) {
    float t = (float)(now - animal->updated);
    t = fmaxf(0, fminf(1, t));
    for (int i = 0; i < 3; ++i) {
        position[i] = animal->from[i] + (animal->to[i] - animal->from[i]) * t;
    }
}

static void animal_position(const Animal *animal, double now, float *position) {
    interpolate_position(animal, now, position);
    if (animal->species == BIRD) {
        position[1] += .22f * sinf((float)now * 2 + animal->id);
    } else if (animal->species == FISH) {
        // Let the back and dorsal fin break the opaque water surface.
        position[1] += .43f;
    }
}

static size_t animal_index(unsigned int id) {
    size_t lo = 0, hi = animal_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (animals[mid].id < id) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

void animals_update(unsigned int id, float x, float y, float z, int heading, const char *name, bool pacified, int species, int health) {
    if (!id || !isfinite(x) || !isfinite(y) || !isfinite(z) ||
        heading < 0 || heading > 3 || species < 0 || species >= SPECIES_COUNT) return;
    size_t i = animal_index(id);
    double now = glfwGetTime();
    if (i == animal_count || animals[i].id != id) {
        if (animal_count == animal_capacity) {
            size_t capacity = animal_capacity ? animal_capacity * 2 : 32;
            Animal *grown = realloc(animals, capacity * sizeof(*animals));
            if (!grown) return;
            animals = grown;
            animal_capacity = capacity;
        }
        memmove(animals + i + 1, animals + i, (animal_count - i) * sizeof(*animals));
        ++animal_count;
        animals[i] = (Animal){.id = id, .from = {x, y, z}, .to = {x, y, z},
            .tx = {.scale = 100, .speed = 100, .max_health = ZOMBIE_HEALTH}};
    } else {
        interpolate_position(&animals[i], now, animals[i].from);
    }
    animals[i].to[0] = x; animals[i].to[1] = y; animals[i].to[2] = z;
    animals[i].heading = heading;
    animals[i].pacified = pacified;
    animals[i].health = health;
    animals[i].species = species;
    animals[i].updated = now;
    if (species) {
        static const char *names[] = {"", "Tiger", "Monkey", "Elephant", "Giraffe", "Deer", "Fox", "Bird", "Fish"};
        strcpy(animals[i].name, names[species]);
        return;
    }
    if (strlen(name) == ANIMAL_NAME_LENGTH &&
        strspn(name, "0123456789abcdef.") == ANIMAL_NAME_LENGTH) {
        memcpy(animals[i].name, name, ANIMAL_NAME_LENGTH + 1);
    }
}

Monster transaction_monster(unsigned int bytes, const char *kind) {
    if (!strcmp(kind, "nft")) return REGENT;
    if (!strcmp(kind, "token")) return WRAITH;
    return bytes >= 4000 ? GOLEM : bytes >= 500 ? BRUTE : ZOMBIE;
}

static unsigned int trait_hash(const char *text) {
    unsigned int hash = 0;
    while (*text) hash = hash * 31 + (unsigned char)*text++;
    return hash;
}

static bool valid_number(const char *s, unsigned long long max) {
    return *s && strlen(s) <= 19 && !s[strspn(s, "0123456789")] && strtoull(s, NULL, 10) <= max;
}

static bool hex_id(const char *s) {
    return strlen(s) == 64 && strspn(s, "0123456789abcdef") == 64;
}

void animals_transaction(const char *packet) {
    char copy[576], *field[18];
    if (strlen(packet) >= sizeof(copy)) return;
    strcpy(copy, packet);
    int n = 0;
    char *next = copy;
    while (next && n < 18) {
        field[n++] = next;
        next = strchr(next, ',');
        if (next) *next++ = 0;
    }
    if (next || (n != 4 && n != 5 && n != 7 && n != 18) || strcmp(field[0], "MT") ||
        !valid_number(field[1], 4294967295U) || !valid_number(field[2], 1000000) ||
        (n >= 5 && !hex_id(field[4]))) return;
    unsigned int id = strtoul(field[1], NULL, 10), bytes = atoi(field[2]);
    const char *kind = field[3];
    size_t i = animal_index(id);
    if (i == animal_count || animals[i].id != id || animals[i].species || !bytes) return;
    Animal *a = &animals[i];
    MobTransaction tx = {.scale = 100, .speed = 100, .damage = 1, .max_health = ZOMBIE_HEALTH};
    if (n >= 5) strcpy(tx.txid, field[4]);
    Monster form = transaction_monster(bytes, kind);
    const char *type = !strcmp(kind, "nft") ? "CashToken NFT" : !strcmp(kind, "token") ? "CashToken" :
        !strcmp(kind, "bch") ? "BCH" : "Unknown";
    static const char *names[] = {"Zombie", "Brute", "Golem", "Wraith", "Regent", "Skitter", "Bat", "Drake", "Sprite"};
    char value[32] = "";
    if (n >= 7) {
        if (!valid_number(field[5], 2100000000000000ULL)) return;
        unsigned long long sats = strtoull(field[5], NULL, 10);
        const char *category = field[6];
        if (!strcmp(kind, "bch") && !strcmp(category, "-")) {
            form = sats < 1000000 ? SKITTER : sats < 100000000 ? BRUTE : GOLEM;
        } else if ((!strcmp(kind, "token") || !strcmp(kind, "nft")) && hex_id(category)) {
            static const Monster species[] = {WRAITH, REGENT, BAT, SKITTER};
            unsigned int hash = trait_hash(category);
            form = species[hash >> 30];
            tx.color = 1 + ((hash >> 12) % 14);
        } else return;
        snprintf(value, sizeof(value), "%llu.%08llu BCH", sats / 100000000, sats % 100000000);
        if (!strcmp(kind, "bch")) type = "";
    }
    // Extended MT suffix: inputs, outputs, sat/kB, first seen, categories, commitment,
    // species override, max HP, speed %, scale %, damage. Apply only complete records.
    if (n == 18) {
        const char *fee = field[9], *commitment = field[12], *rule = field[13];
        if (!valid_number(field[7], bytes) || !atoi(field[7]) || !valid_number(field[8], bytes) || !atoi(field[8]) ||
            (strcmp(fee, "-") && !valid_number(fee, 2100000000000000000ULL)) ||
            !valid_number(field[10], 9999999999ULL) || !valid_number(field[11], atoi(field[8])) ||
            (!!atoi(field[11]) != !!tx.color) ||
            (strcmp(commitment, "-") && (strcmp(kind, "nft") || !*commitment || strlen(commitment) > 256 ||
             strlen(commitment) % 2 || commitment[strspn(commitment, "0123456789abcdef")]))) return;
        if (strcmp(rule, "-")) {
            static const char *rules[] = {"", "brute", "golem", "wraith", "regent", "skitter", "bat", "drake", "sprite"};
            if (!tx.color) return;
            for (form = BRUTE; form < MONSTER_COUNT && strcmp(rule, rules[form]); form++) {}
            if (form == MONSTER_COUNT) return;
        }
        if (!valid_number(field[14], MAX_MOB_HEALTH) || !valid_number(field[15], 150) ||
            !valid_number(field[16], 150) || !valid_number(field[17], 2)) return;
        tx.max_health = atoi(field[14]);
        tx.speed = atoi(field[15]);
        tx.scale = atoi(field[16]);
        tx.damage = atoi(field[17]);
        if (!tx.max_health || tx.speed < 50 || tx.scale < 50 || !tx.damage) return;
        tx.first_seen = strtod(field[10], NULL);
        tx.hybrid = atoi(field[11]) > 1;
        tx.marking = (trait_hash(strcmp(commitment, "-") ? commitment : tx.txid) ^
                      (unsigned)atoi(field[7]) * 31u ^ (unsigned)atoi(field[8])) % 3;
        if (tx.damage > 1) tx.marking = 3;
        if (!tx.color) tx.color = 1 + trait_hash(tx.txid) % 14;
        static const char *markings[] = {"Horns", "Fins", "Crest", "Crown"};
        static const char *colors[] = {"", "Orange", "Magenta", "Sky", "Yellow", "Lime", "Pink",
            "Gray", "Silver", "Cyan", "Purple", "Blue", "Brown", "Green", "Red"};
        snprintf(tx.traits, sizeof(tx.traits), "%s %s | %u HP | %u%% speed | %u%% size | %u damage\n%s in / %s out | %s categories",
            colors[tx.color], markings[tx.marking], tx.max_health, tx.speed, tx.scale, tx.damage, field[7], field[8], field[11]);
    }
    snprintf(tx.details, sizeof(tx.details), "%s%s%s | %u B | %s%s%s", tx.damage > 1 ? "Boss " : "",
        tx.hybrid ? "Hybrid " : "", names[form], bytes, type, *type && *value ? " | " : "", value);
    a->tx = tx;
    a->monster = form;
}

const MobTransaction *animals_inspect(float x, float y, float z, float vx, float vy, float vz, float range) {
    const MobTransaction *target = NULL;
    double now = glfwGetTime();
    for (size_t i = 0; i < animal_count; ++i) {
        if (!animals[i].tx.txid[0] || animals[i].species) continue;
        float pos[3];
        animal_position(&animals[i], now, pos);
        float scale = animals[i].tx.scale / 100.f;
        float dx = pos[0] - x, dy = pos[1] + scale - y, dz = pos[2] - z;
        float d = dx * vx + dy * vy + dz * vz;
        if (d <= 0 || d > range || fabsf(dx - d * vx) > .65f * scale ||
            fabsf(dy - d * vy) > scale || fabsf(dz - d * vz) > .65f * scale) continue;
        range = d;
        target = &animals[i].tx;
    }
    return target;
}

unsigned int animals_target(float x, float y, float z, float vx, float vy, float vz, float *distance) {
    double now = glfwGetTime();
    for (int step = 0; step <= 128; ++step) {
        float d = step / 32.0f;
        float px = x + vx * d, py = y + vy * d, pz = z + vz * d;
        for (size_t i = 0; i < animal_count; ++i) {
            if (animals[i].species || animals[i].pacified) continue;
            float pos[3];
            animal_position(&animals[i], now, pos);
            float scale = animals[i].tx.scale / 100.f;
            if (fabsf(px - pos[0]) <= .5f * scale && fabsf(pz - pos[2]) <= .5f * scale &&
                py >= pos[1] && py <= pos[1] + 2.1f * scale) {
                *distance = d;
                return animals[i].id;
            }
        }
    }
    return 0;
}

float animals_nearest_distance(float x, float y, float z, float range) {
    float nearest = range * range;
    double now = glfwGetTime();
    for (size_t i = 0; i < animal_count; ++i) {
        if (animals[i].species || animals[i].pacified) continue;
        float pos[3];
        animal_position(&animals[i], now, pos);
        float dx = pos[0] - x, dy = pos[1] + 1.0f - y, dz = pos[2] - z;
        float distance = dx * dx + dy * dy + dz * dz;
        if (distance < nearest) nearest = distance;
    }
    return sqrtf(nearest);
}

bool animals_position(unsigned int id, float position[3]) {
    size_t i = animal_index(id);
    if (i == animal_count || animals[i].id != id) return false;
    animal_position(&animals[i], glfwGetTime(), position);
    return true;
}

void animals_remove(unsigned int id) {
    size_t i = animal_index(id);
    if (i < animal_count && animals[i].id == id) {
        --animal_count;
        memmove(animals + i, animals + i + 1, (animal_count - i) * sizeof(*animals));
    }
}

void animals_clear(void) {
    animal_count = 0;
}

void animals_shutdown(void) {
    animals_clear();
    free(animals);
    animals = NULL;
    animal_capacity = 0;
    del_buffer(animal_buffer);
    animal_buffer = 0;
    for (int c = 0; c < 16; ++c) {
        for (int m = 0; m < 4; ++m) {
            for (int h = 0; h < 2; ++h) {
                del_buffer(marking_buffers[c][m][h]);
                marking_buffers[c][m][h] = 0;
            }
        }
    }
    for (int i = 0; i < MONSTER_COUNT; ++i) {
        for (int pose = 0; pose < 2; ++pose) {
            del_buffer(zombie_buffers[i][pose]);
            zombie_buffers[i][pose] = 0;
        }
    }
    for (int i = 1; i < SPECIES_COUNT; ++i) {
        for (int pose = 0; pose < 2; ++pose) {
            del_buffer(wildlife_buffers[i][pose]);
            wildlife_buffers[i][pose] = 0;
        }
    }
}

static void animal_part(float *data, float x, float y, float z,
                        float sx, float sy, float sz, int block) {
    float ao[6][4] = {{0}};
    float light[6][4] = {{0}};
    make_cube(data, ao, light, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0.5, block);
    for (int i = 0; i < 36; ++i) {
        data[i * 10] = data[i * 10] * sx + x;
        data[i * 10 + 1] = data[i * 10 + 1] * sy + y;
        data[i * 10 + 2] = data[i * 10 + 2] * sz + z;
    }
}

static GLuint make_animal_buffer(void) {
    GLfloat *data = malloc_faces(10, ANIMAL_PARTS * 6);
    animal_part(data, 0, .65f, 0, .8f, .65f, 1.1f, 9);
    animal_part(data + 360, 0, .85f, -.7f, .6f, .6f, .55f, 5);
    for (int i = 0; i < 4; ++i) {
        animal_part(data + (2 + i) * 360, (i & 1) ? .27f : -.27f,
            .2f, (i & 2) ? .38f : -.38f, .2f, .4f, .2f, 5);
    }
    animal_part(data + 6 * 360, -.14f, .9f, -.98f, .08f, .08f, .03f, 13);
    animal_part(data + 7 * 360, .14f, .9f, -.98f, .08f, .08f, .03f, 13);
    return gen_faces(10, ANIMAL_PARTS * 6, data);
}

// Share a small set of colored accessories across the entire herd, not one mesh per txid.
static GLuint make_marking_buffer(const MobTransaction *tx) {
    GLfloat *data = malloc_faces(10, 3 * 6);
    int wool = block_id_by_name("White Wool");
    int primary = wool + tx->color;
    int secondary = tx->hybrid ? wool + ((int)tx->color + 7) % 16 : primary;
    bool crown = tx->marking == 3, crest = tx->marking == 2, fins = tx->marking == 1;
    animal_part(data, 0, .04f, 0, crest ? .12f : .58f, crest ? .32f : .12f,
                crest ? .54f : .20f, crown ? wool + 4 : primary);
    for (int i = 0; i < 2; ++i) {
        animal_part(data + 360 * (i + 1), (i ? 1 : -1) * (fins ? .39f : .22f),
                    fins ? -.04f : .13f, 0, fins ? .48f : .12f,
                    crest ? .14f : .31f, fins ? .33f : .14f, i ? secondary : primary);
    }
    return gen_faces(10, 3 * 6, data);
}

static GLuint make_zombie_buffer(Monster monster, int pose) {
    GLfloat *data = malloc_faces(10, 16 * 6);
    int parts = 0;
#define PART(x, y, z, sx, sy, sz, material) \
    animal_part(data + parts++ * 360, x, y, z, sx, sy, sz, material)
    float stride = pose ? .15f : -.15f;
    if (monster == SKITTER || monster == BAT || monster == DRAKE) {
        bool bat = monster != SKITTER;
        float y = bat ? 1.35f + stride * .4f : .5f;
        PART(0, y, 0, .68f, .54f, .85f, monster == DRAKE ? 46 : bat ? 42 : 47);
        PART(0, y + .1f, -.5f, .5f, .45f, .38f, 47);
        if (monster == DRAKE) {
            PART(0, y, -.81f, .39f, .18f, .32f, 46);
            PART(0, y - .08f, .72f, .22f, .22f, .68f, 46);
            PART(stride, y - .19f, 1.1f, .23f, .17f, .36f, 36);
        }
        for (int s = -1; s <= 1; s += 2) {
            PART(s * .13f, y + .14f, -.7f, .1f, .09f, .04f, bat ? 36 : 46);
            if (bat) {
                PART(s * .17f, y + .39f, -.5f, .13f, .23f, .15f, 42);
                PART(s * .57f, y + stride, 0, .55f, .1f, .66f, 42);
                PART(s * .98f, y + stride * 2, 0, .3f, .1f, .4f, 41);
            } else {
                for (int j = -1; j <= 1; ++j) {
                    float z = j * .34f + s * stride;
                    PART(s * .5f, .4f, z, .43f, .13f, .14f, 47);
                    PART(s * .7f, .21f, z, .13f, .42f, .14f, 47);
                }
            }
        }
        zombie_parts[monster] = parts;
        return gen_faces(10, parts * 6, data);
    }
    bool heavy = monster == BRUTE || monster == GOLEM;
    bool royal = monster == REGENT;
    bool spirit = royal || monster == WRAITH || monster == SPRITE;
    int coat = monster == SPRITE ? 37 : royal ? 42 : spirit ? 45 : monster == GOLEM ? Item_COBBLE : heavy ? Item_BRICK : Item_SNOW;
    PART(0, 1.05f, 0, heavy ? .86f : .65f, .8f, heavy ? .62f : .4f, coat);
    PART(0, 1.75f, 0, .6f, .6f, .5f, monster == ZOMBIE ? block_id_by_name("Jack-o'-Lantern") : 47);
    if (spirit) {
        PART(0, .48f, 0, .78f, .52f, .55f, coat);
        PART(0, 1.1f, -.23f, .24f, .24f, .09f, royal ? 36 : 37);
        if (royal) PART(0, 1.98f, 0, .72f, .12f, .61f, 36);
    }
    for (int s = -1; s <= 1; s += 2) {
        if (monster != ZOMBIE) PART(s * .14f, 1.76f, -.26f, .13f, .065f, .04f, spirit ? 37 : 46);
        if (spirit) {
            if (monster == SPRITE) PART(s * .55f, 1.36f + stride, .18f, .58f, .5f, .1f, 35);
            PART(s * .34f, royal ? 2.02f : 1.74f, 0, .12f, .23f, .17f, royal ? 36 : 37);
            PART(s * .42f, 1.15f + s * stride, -.35f, .2f, .24f, .4f, 41);
        } else {
            PART(s * .19f, .32f, -s * stride, heavy ? .36f : .25f, .64f, .3f, heavy ? coat : Item_WOOD);
            PART(s * (heavy ? .52f : .43f), 1.15f, -.3f, heavy ? .33f : .2f,
                heavy ? .42f : .22f, .8f, heavy ? coat : Item_LEAVES);
            if (monster == GOLEM) PART(s * .5f, 1.43f, 0, .46f, .31f, .7f, Item_STONE);
        }
    }
#undef PART
    zombie_parts[monster] = parts;
    return gen_faces(10, parts * 6, data);
}

static GLuint make_wildlife_buffer(int species, int pose) {
    GLfloat *data = malloc_faces(10, 16 * 6);
    int parts = 0;
#define PART(x, y, z, sx, sy, sz, material) \
    animal_part(data + parts++ * 360, x, y, z, sx, sy, sz, material)
    int coat = species == ELEPHANT ? Item_STONE :
        species == GIRAFFE ? Item_SAND :
        species == TIGER || species == FOX ? Item_BRICK : Item_WOOD;
    if (species == BIRD) {
        float flap = pose ? .12f : -.12f;
        PART(0, 0, 0, .36f, .31f, .68f, Item_COLOR_00);
        PART(0, .13f, -.30f, .32f, .30f, .31f, Item_COLOR_11);
        PART(0, .09f, -.52f, .16f, .10f, .19f, Item_COLOR_04);
        PART(0, .04f, .45f, .29f, .09f, .34f, Item_COLOR_11);
        for (int side = -1; side <= 1; side += 2) {
            PART(side * .16f, .17f, -.36f, .04f, .07f, .07f, Item_COLOR_15);
            PART(side * .38f, flap * .5f, 0, .46f, .14f, .41f, Item_COLOR_09);
            PART(side * .78f, flap * 1.5f, .07f, .38f, .12f, .30f, Item_COLOR_11);
        }
    } else if (species == FISH) {
        float sway = pose ? .07f : -.07f;
        PART(0, 0, -.07f, .24f, .32f, .56f, Item_COLOR_04);
        PART(0, 0, -.04f, .25f, .33f, .10f, Item_COLOR_00);
        PART(0, .19f, .04f, .06f, .10f, .20f, Item_COLOR_14);
        PART(sway, 0, .31f, .10f, .37f, .23f, Item_COLOR_14);
        for (int side = -1; side <= 1; side += 2) {
            PART(side * .12f, .06f, -.26f, .04f, .07f, .07f, Item_COLOR_15);
            PART(side * .16f, -.06f, .09f, .10f, .06f, .17f, Item_COLOR_14);
        }
    } else if (species == MONKEY) {
        PART(0, .58f, 0, .45f, .49f, .35f, coat);
        PART(0, .99f, -.08f, .46f, .42f, .42f, coat);
        PART(0, .96f, -.30f, .32f, .26f, .09f, Item_PLANK);
        PART(0, .48f, .32f, .09f, .16f, .42f, coat);
        for (int side = -1; side <= 1; side += 2) {
            PART(side * .31f, .59f, 0, .17f, .48f, .17f, coat);
            PART(side * .15f, .21f, 0, .17f, .42f, .2f, coat);
            PART(side * .24f, 1.02f, -.08f, .13f, .16f, .14f, coat);
        }
    } else {
        float bulk = species == ELEPHANT ? 1.65f : species == FOX ? .61f : 1;
        float legs = species == GIRAFFE ? 1.45f : species == ELEPHANT ? .9f : .62f * bulk;
        float head_y = legs + (species == GIRAFFE ? 1.85f : .55f * bulk);
        PART(0, legs + .25f * bulk, 0, .75f * bulk, .65f * bulk, 1.35f * bulk, coat);
        PART(0, head_y, -.72f * bulk, .52f * bulk, .48f * bulk, .62f * bulk, coat);
        for (int side = -1; side <= 1; side += 2) {
            for (int end = -1; end <= 1; end += 2) {
                PART(side * .25f * bulk, legs / 2, end * .44f * bulk,
                    .20f * bulk, legs, .22f * bulk, coat);
            }
            float ear = species == ELEPHANT ? .56f : .17f * bulk;
            PART(side * .31f * bulk, head_y + .19f * bulk, -.65f * bulk,
                ear, ear, .14f * bulk, coat);
        }
        if (species == GIRAFFE) {
            PART(0, legs + 1.04f, -.57f, .34f, 1.66f, .36f, coat);
            PART(0, legs + .25f, 0, .76f, .26f, .32f, Item_WOOD);
        } else if (species == ELEPHANT) {
            PART(0, head_y - .42f, -1.12f * bulk, .24f, 1.02f, .29f, coat);
            PART(-.35f, head_y - .24f, -1.23f * bulk, .12f, .12f, .48f, Item_SNOW);
            PART(.35f, head_y - .24f, -1.23f * bulk, .12f, .12f, .48f, Item_SNOW);
        } else if (species == TIGER) {
            for (int stripe = -1; stripe <= 1; stripe++) {
                PART(0, legs + .25f, stripe * .34f, .76f, .66f, .10f, Item_DARK_STONE);
            }
            PART(0, legs + .35f, .91f, .12f, .13f, .55f, coat);
        } else if (species == DEER) {
            PART(-.20f, head_y + .30f, -.65f, .08f, .42f, .10f, Item_PLANK);
            PART(.20f, head_y + .30f, -.65f, .08f, .42f, .10f, Item_PLANK);
        } else {
            PART(0, legs + .16f, .59f, .25f, .22f, .58f, coat);
            PART(0, legs + .16f, .86f, .18f, .16f, .17f, Item_SNOW);
        }
    }
#undef PART
    wildlife_parts[species] = parts;
    return gen_faces(10, parts * 6, data);
}

void animals_render(Attrib *attrib, float *view, float x, float y, float z, int radius, bool night) {
    if (!animal_count) return;
    if (!animal_buffer) animal_buffer = make_animal_buffer();
    double now = glfwGetTime();
    for (size_t i = 0; i < animal_count; ++i) {
        float pos[3];
        animal_position(&animals[i], now, pos);
        float dx = x - pos[0], dy = y - pos[1], dz = z - pos[2];
        float distance = radius * CHUNK_SIZE;
        if (dx * dx + dz * dz > distance * distance) continue;
        float angle = animals[i].heading * 1.57079632679f;
        const MobTransaction *tx = &animals[i].tx;
        float scale = tx->scale / 100.f;
        float rotation[16], translation[16], model[16], matrix[16];
        mat_rotate(rotation, 0, 1, 0, angle);
        for (int j = 0; j < 12; ++j) rotation[j] *= scale;
        mat_translate(translation, pos[0], pos[1], pos[2]);
        mat_multiply(model, translation, rotation);
        mat_multiply(matrix, view, model);
        glUniformMatrix4fv(attrib->matrix, 1, GL_FALSE, matrix);
        glUniform3f(attrib->camera, cosf(angle) * dx + sinf(angle) * dz,
            dy, -sinf(angle) * dx + cosf(angle) * dz);
        int species = animals[i].species;
        float head_y = 1.13f, head_z = -.7f;
        if (species) {
            int pose = (species == BIRD || species == FISH) ? ((int)(now * 5) + animals[i].id) % 2 : 0;
            GLuint *buffer = &wildlife_buffers[species][pose];
            if (!*buffer) *buffer = make_wildlife_buffer(species, pose);
            draw_triangles_3d_ao(attrib, *buffer, wildlife_parts[species] * 36);
        } else if (night && !animals[i].pacified) {
            Monster monster = animals[i].monster;
            int pose = (int)(now * 3 * tx->speed / 100.) % 2;
            bool flying = monster == BAT || monster == DRAKE;
            head_y = flying ? 1.68f + (pose ? .06f : -.06f) : monster == SKITTER ? .82f : 2.03f;
            head_z = flying || monster == SKITTER ? -.5f : 0;
            GLuint *buffer = &zombie_buffers[monster][pose];
            if (!*buffer) *buffer = make_zombie_buffer(monster, pose);
            draw_triangles_3d_ao(attrib, *buffer, zombie_parts[monster] * 36);
        } else {
            draw_triangles_3d_ao(attrib, animal_buffer, ANIMAL_PARTS * 36);
        }
        if (!species && tx->color) {
            GLuint *buffer = &marking_buffers[tx->color][tx->marking][tx->hybrid];
            if (!*buffer) *buffer = make_marking_buffer(tx);
            mat_translate(translation, 0, head_y, head_z);
            mat_multiply(matrix, matrix, translation);
            glUniformMatrix4fv(attrib->matrix, 1, GL_FALSE, matrix);
            draw_triangles_3d_ao(attrib, *buffer, 3 * 36);
        }
    }
}

void animals_render_names(Attrib *attrib, float *view, float x, float y, float z, bool night) {
    const float glyph = .045f;
    const double now = glfwGetTime();
    float right[3] = {view[0], view[4], view[8]};
    float up[3] = {view[1], view[5], view[9]};
    normalize(right, right + 1, right + 2);
    normalize(up, up + 1, up + 2);
    float *data = NULL;
    size_t faces = 0, capacity = 0;
    for (size_t i = 0; i < animal_count; ++i) {
        if (!animals[i].name[0]) continue;
        float pos[3];
        animal_position(&animals[i], now, pos);
        float dx = pos[0] - x, dy = pos[1] - y, dz = pos[2] - z;
        if (dx * dx + dy * dy + dz * dz > 32 * 32) continue;
        static const float wildlife_height[] = {0, 1.75f, 1.45f, 2.55f, 3.85f, 2.02f, 1.10f, .65f, .58f};
        int species = animals[i].species;
        pos[1] += species ? wildlife_height[species] :
            (night && !animals[i].pacified ? 2.48f : 1.6f) * animals[i].tx.scale / 100.f;
        float clip[4], anchor[4] = {pos[0], pos[1], pos[2], 1};
        mat_vec_multiply(clip, view, anchor);
        if (clip[3] <= 0 || fabsf(clip[0]) > clip[3] || fabsf(clip[1]) > clip[3]) continue;
        char label[ANIMAL_NAME_LENGTH + MAX_MOB_HEALTH + 4];
        strcpy(label, animals[i].name);
        if (night && !species && !animals[i].pacified) {
            char *bar = label + strlen(label);
            *bar++ = ' ';
            *bar++ = '[';
            for (unsigned int hp = 0; hp < animals[i].tx.max_health; hp++) {
                *bar++ = (int)hp < animals[i].health ? '#' : '-';
            }
            *bar++ = ']';
            *bar = '\0';
        }
        int length = strlen(label);
        int extra = !species && dx * dx + dy * dy + dz * dz <= 12 * 12 ? strlen(animals[i].tx.details) : 0;
        if (faces + length + extra > capacity) {
            capacity = (faces + length + extra) * 2;
            float *grown = realloc(data, capacity * 30 * sizeof(*data));
            if (!grown) break;
            data = grown;
        }
        for (int j = 0; j < length + extra; ++j) {
            float vertices[24];
            bool detail = j >= length;
            int column = detail ? j - length : j;
            make_character(vertices, (column - ((detail ? extra : length) - 1) * .5f) * glyph,
                detail ? glyph * 2.5f : 0, glyph / 2, glyph,
                detail ? animals[i].tx.details[column] : label[column]);
            for (int v = 0; v < 6; ++v) {
                const float *vertex = vertices + v * 4;
                float *out = data + faces * 30 + v * 5;
                for (int axis = 0; axis < 3; ++axis) {
                    out[axis] = pos[axis] + right[axis] * vertex[0] + up[axis] * vertex[1];
                }
                out[3] = vertex[2];
                out[4] = vertex[3];
            }
            ++faces;
        }
    }
    if (faces) {
        glUseProgram(attrib->program);
        glUniformMatrix4fv(attrib->matrix, 1, GL_FALSE, view);
        glUniform1i(attrib->sampler, 1);
        glUniform1i(attrib->extra1, 0);
        glUniform1f(attrib->extra2, 1);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        GLuint buffer = gen_faces(5, faces, data);
        draw_triangles_3d_text(attrib, buffer, faces * 6);
        del_buffer(buffer);
        glDisable(GL_BLEND);
    } else {
        free(data);
    }
}
