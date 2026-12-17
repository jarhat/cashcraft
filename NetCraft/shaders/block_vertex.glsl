#ifdef GL_ES
precision highp float;
precision mediump int;
#endif

uniform mat4 matrix;
uniform vec3 camera;
uniform float fog_distance;
uniform int ortho;
uniform vec2 cloud_offset;
uniform float torch;
uniform float craft_grid;

attribute vec4 position;
attribute vec3 normal;
attribute vec4 uv;

varying vec3 fragment_uv;
varying float fragment_ao;
varying float fragment_light;
varying float fog_factor;
varying float fog_height;
varying float diffuse;
varying vec3 flow_position;
varying float horizontal_face;

const float pi = 3.14159265;
vec3 light_direction = normalize(vec3(-1.0, 1.0, -1.0));

// Both atlases count rows from the bottom. Keep NetCraft-only tiles on sampler 0.
float craft_tile(vec2 tile) {
    bool compact = craft_grid == 4.0;
    if (tile == vec2(0, 15)) return compact ? 0.0 : 32.0; // grass top
    if (tile == vec2(3, 15)) return compact ? 1.0 : 16.0; // grass side
    if (tile == vec2(2, 15)) return compact ? 2.0 : 6.0;  // dirt
    if (tile == vec2(2, 14)) return compact ? 3.0 : 1.0;  // sand
    if (tile == vec2(1, 15)) return compact ? 4.0 : 2.0;  // stone
    if (tile == vec2(7, 15)) return compact ? 5.0 : 3.0;  // brick
    if (tile == vec2(4, 14)) return compact ? 6.0 : 20.0; // bark
    if (tile == vec2(5, 14)) return compact ? 7.0 : 36.0; // end grain
    if (tile == vec2(4, 15)) return compact ? 8.0 : 7.0;  // planks
    if (tile == vec2(4, 11)) return compact ? 9.0 : 24.0; // snow side
    if (tile == vec2(8, 2) || tile == vec2(2, 11)) return compact ? 10.0 : 40.0;
    if (tile == vec2(0, 14)) return compact ? 11.0 : 10.0; // cobblestone
    if (tile == vec2(4, 12)) return compact ? 12.0 : 14.0; // leaves
    if (compact) {
        if (tile == vec2(4, 7)) return 13.0;
        if (tile == vec2(4, 8)) return 14.0;
        if (tile == vec2(5, 8)) return 15.0;
        return -1.0;
    }
    if (tile == vec2(1, 12)) return 9.0;  // glass
    if (tile == vec2(11, 14)) return 13.0; // chest
    return -1.0;
}

void main() {
    vec4 world_position = position;
    // Cloud atlas tile, shared by all six faces.
    if (floor(uv.xy * 32.0) == vec2(10.0, 0.0)) {
        world_position.xz += cloud_offset;
    }
    gl_Position = matrix * world_position;
    fragment_uv = vec3(uv.xy, 0.0);
    // Plant vertices sit on grid lines, not inside a cube's tile.
    if (craft_grid > 0.0 && all(greaterThan(fract(uv.xy * 32.0), vec2(0.0)))) {
        vec2 cell = uv.xy * 32.0;
        float index = craft_tile(floor(cell));
        if (index >= 0.0) {
            vec2 origin = vec2(mod(index, craft_grid), floor(index / craft_grid));
            // Undo the cube mesh inset and sample through the outer texel centers.
            vec2 local = (fract(cell) - 1.0 / 128.0) * (128.0 / 126.0);
            fragment_uv = vec3((origin + (local * 255.0 + 0.5) / 256.0) / craft_grid, 1.0);
        }
    }
    flow_position = vec3(mod(position.x, 64.0), position.y, position.z);
    horizontal_face = abs(normal.y);
    float depth = 1.0 - smoothstep(-10.0, 0.0, position.y);
    fragment_ao = (0.3 + (1.0 - uv.z) * 0.7) * (1.0 - depth * 0.72);
    fragment_light = uv.w;
    diffuse = max(0.0, dot(normal, light_direction));
    if (bool(ortho)) {
        fog_factor = 0.0;
        fog_height = 0.0;
    }
    else {
        float camera_distance = distance(camera, world_position.xyz);
        float beam = max(0.0, 1.0 - camera_distance / 10.0);
        fragment_light = max(fragment_light, torch * beam * beam);
        float fog = clamp(camera_distance / fog_distance, 0.0, 1.0);
        fog_factor = fog * fog * fog * fog;
        float dy = world_position.y - camera.y;
        float dx = distance(world_position.xz, camera.xz);
        fog_height = (atan(dy, dx) + pi / 2.0) / pi;
    }
}
