// Run via netcraft-chunk-sync.test.js. Use the real WASM scheduler with a
// deterministic clock and stand-ins for the network, database and GL uploads.
#include <assert.h>
#define main game_main
#include "../NetCraft/src/main.c"
#undef main

double emscripten_get_now(void) {
    static double now;
    return now += 0.25;
}

void db_load_blocks(Map *map, int p, int q) {}
void db_load_lights(Map *map, int p, int q) {}
void db_load_signs(SignList *list, int p, int q) {}
int db_get_key(int p, int q) { return 0; }
void client_chunk(int p, int q, int key) {}
void client_send(char *data) {}
void del_buffer(GLuint buffer) {}
GLuint gen_buffer(GLsizei size, GLfloat *data) {
    assert(size && data);
    return 1;
}
GLfloat *malloc_faces(int components, int faces) { abort(); }
GLuint gen_faces(int components, int faces, GLfloat *data) { abort(); }
char *tokenize(char *str, const char *delim, char **key) { abort(); }
int char_width(char c) { abort(); }
int string_width(const char *s) { abort(); }
int wrap(const char *s, int width, char *out, int n) { abort(); }

static void frame(void) {
    streamed_this_frame = false;
    g->players->state.rx += 0.3f;
    force_chunks(g->players);
    int row = terrain_row;
    unsigned cursor = mesh.cursor;
    force_chunks(g->players + 1);
    assert(row == terrain_row && cursor == mesh.cursor);
    for (int i = 0; i < g->chunk_count; i++) {
        Chunk *chunk = &g->chunks[i];
        if (chunk->sync_pending) {
            chunk->sync_pending = 0;
            dirty_chunk(chunk);
        }
    }
}

static void check_mesh_border(Chunk *center) {
    WorkerItem compact = {0}, full = {0};
    bind_chunk_maps(&compact, center);
    // A removed edge block must override the center's generated padding.
    Map *east = compact.block_maps[2][1];
    assert(map_set(east, CHUNK_SIZE, WORLD_MIN_Y, 0, 0));
    map_set(east, CHUNK_SIZE, 201, 0, Item_WATER);
    map_set(&center->map, CHUNK_SIZE - 1, 201, 0, Item_WATER);
    compute_chunk(&compact);

    // A light outside propagation range selects the full grid without
    // affecting the center's geometry or vertex lighting.
    bind_chunk_maps(&full, center);
    Map *far = full.light_maps[0][0];
    assert(map_set(far, -CHUNK_SIZE, 32, -CHUNK_SIZE, 15));
    compute_chunk(&full);
    assert(compact.faces == full.faces && compact.miny == full.miny && compact.maxy == full.maxy);
    assert(!memcmp(compact.data, full.data, compact.faces * 40 * sizeof(float)));
    free(compact.data);
    free(full.data);
}

int main(void) {
    init_blocks();
    g->create_radius = 3;
    g->delete_radius = 4;
    g->mode = MODE_ONLINE;
    online_ready = true;
    State *s = &g->players->state;
    s->x = WORLD_SPAWN_X;
    prepare_spawn(g->players);
    Chunk *start = find_chunk(chunked(s->x), 0);
    for (int i = 0; i < 20 && !start->buffer; i++) frame();
    assert(start->buffer && g->chunk_count < 9);
    assert(find_chunk(chunked(s->x), -1));
    delete_all_chunks();

    s->x = s->z = 15;
    prepare_spawn(g->players);
    Chunk *spawn = find_chunk(0, 0);
    for (int i = 0; i < 12 && !spawn->buffer; i++) frame();
    assert(spawn->buffer && g->chunk_count < 9);
    for (int i = 0; i < 32 && g->chunk_count < 9; i++) frame();
    assert(g->chunk_count >= 9);
    for (int i = 0; i < 80; i++) {
        int ready = 0;
        for (int j = 0; j < g->chunk_count; j++) ready += g->chunks[j].buffer != 0;
        if (ready >= 9) break;
        frame();
    }
    for (int p = -1; p <= 1; p++) {
        for (int q = -1; q <= 1; q++) {
            Chunk *chunk = find_chunk(p, q);
            assert(chunk && chunk->buffer);
        }
    }
    check_mesh_border(spawn);

    // Cross several boundaries while editing every frame. No rebuild should
    // prevent a collision map from arriving before the player steps onto it.
    for (int i = 0; i < 384; i++) {
        Chunk *current = find_chunk(chunked(s->x), 0);
        assert(current && chunk_is_ready(current));
        map_set(&current->map, current->p * CHUNK_SIZE, 200, 0, i % 2 ? Item_GRASS : 0);
        dirty_chunk(current);
        frame();
        s->x += 0.5f;
        Chunk *ahead = find_chunk(chunked(s->x + 0.25f), 0);
        assert(ahead && chunk_is_ready(ahead));
        delete_chunks();
    }
    assert(!find_chunk(0, 0));
    int visible = 0;
    for (int i = 0; i < g->chunk_count; i++) visible += g->chunks[i].buffer != 0;
    assert(visible > 0);
    Chunk *last = find_chunk(chunked(s->x), 0);
    for (int i = 0; i < 500 && (!last->buffer || last->maxy != 200); i++) frame();
    assert(last->buffer && last->maxy == 200);
    Chunk *neighbor = find_chunk(last->p + 1, last->q);
    assert(neighbor);
    neighbor->needs_resync = 1;
    for (int i = 0; i < 4; i++) {
        dirty_chunk(last);
        frame();
    }
    assert(chunk_is_ready(neighbor));
    delete_all_chunks();
    assert(!terrain.data && !mesh.opaque && !mesh_snapshot.data);
}
