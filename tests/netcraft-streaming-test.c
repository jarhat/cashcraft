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
static int floor_draws, far_draws;
void draw_chunk(Attrib *attrib, Chunk *chunk) {
    State *s = &g->players->state;
    int distance = chunk_distance(chunk, chunked(s->x), chunked(s->z));
    if (distance == 0) floor_draws++;
    if (distance == horizon_radius) far_draws++;
}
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

static void check_preview(bool touch, int radius) {
    browser_view_distance(touch);
    assert(horizon_radius == radius);
    State *s = &g->players->state;
    *s = (State){.x = -15, .z = 15, .y = 80};
    float planes[6][4] = {{0}};
    planes[0][3] = -1; // Reject everything outside the protected floor ring.
    travel_x = 40;
    for (int i = 0; i < 240; i++) {
        s->x += 40.0f / 30;
        update_horizon(g->players, planes, radius);
        floor_draws = 0;
        draw_horizon(NULL, g->players, planes, radius, radius * CHUNK_SIZE);
        assert(floor_draws == 1);
        assert(g->chunk_count == 0);
    }
    planes[0][3] = 0;
    for (int i = 0; i < 160; i++) update_horizon(g->players, planes, radius);
    far_draws = 0;
    draw_horizon(NULL, g->players, planes, radius, radius * CHUNK_SIZE);
    assert(far_draws > 0);
    prepare_spawn(g->players);
    Chunk *chunk = find_chunk(chunked(s->x), chunked(s->z));
    assert(chunk && chunk->sync_pending);
    chunk->buffer = 1;
    update_horizon(g->players, planes, radius);
    floor_draws = 0;
    draw_horizon(NULL, g->players, planes, radius, radius * CHUNK_SIZE);
    assert(floor_draws == 0);
    delete_all_chunks();
    assert(!horizon_slot(chunked(s->x), chunked(s->z))->buffer);
}

static void check_fast_travel(void) {
    browser_view_distance(false);
    State *s = &g->players->state;
    *s = (State){.x = 15, .z = 15};
    prepare_spawn(g->players);
    travel_x = 40;
    ChunkCandidate next;
    assert(next_collision_chunk(&next) && next.p == 1 && next.q == 0);
    for (int i = 0; i < 240; i++) {
        frame();
        s->x += 40.0f / 30;
        Chunk *floor = find_chunk(chunked(s->x + 0.25f), 0);
        assert(floor && chunk_is_ready(floor));
        assert(map_get(&floor->map, roundf(s->x + 0.25f), WORLD_MIN_Y, 15) == Item_BEDROCK);
        delete_chunks();
    }
    delete_all_chunks();
}

static void check_horizon(bool touch, int radius) {
    browser_view_distance(touch);
    State *s = &g->players->state;
    *s = (State){.x = 15, .z = 15};
    assert(g->render_radius == radius);
    prepare_spawn(g->players);
    Chunk *horizon = NULL;
    for (int i = 0; i < 500; i++) {
        s->rx = -0.3f; // frame() turns to face negative Z.
        frame();
        delete_chunks();
        horizon = find_chunk(0, -radius);
        if (horizon && horizon->buffer) break;
    }
    assert(horizon && horizon->buffer);
    assert(!find_chunk(0, radius));
    assert(chunk_distance_squared(s, 0, -radius) < radius * radius * CHUNK_SIZE * CHUNK_SIZE);
    assert(chunk_distance_squared(s, radius, radius) > radius * radius * CHUNK_SIZE * CHUNK_SIZE);
    float matrix[16], planes[6][4];
    set_matrix_3d(matrix, 1280, 720, s->x, 64, s->z, 0, 0, 65, 0, 0, g->render_radius);
    frustum_planes(planes, g->render_radius, matrix);
    assert(chunk_visible(planes, 0, -radius, horizon->miny, horizon->maxy, 0));
    for (int i = 0; i < 500; i++) {
        s->rx = PI - 0.3f;
        frame();
        Chunk *behind = find_chunk(0, radius);
        if (behind && behind->buffer) break;
    }
    assert(find_chunk(0, radius) && find_chunk(0, radius)->buffer);
    delete_all_chunks();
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
    assert(!terrain.blocks && !mesh.opaque && !mesh_snapshot.blocks);
    check_horizon(true, 4);
    check_horizon(false, 6);
    check_preview(true, 8);
    check_preview(false, 12);
    check_fast_travel();
}
