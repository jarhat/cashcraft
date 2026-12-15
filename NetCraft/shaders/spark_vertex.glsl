#ifdef GL_ES
precision highp float;
#endif

uniform mat4 matrix;
attribute vec4 position;
varying vec3 pixel_color;

void main() {
    gl_Position = matrix * vec4(position.xyz, 1.0);
    float age = position.w;
    gl_PointSize = clamp(95.0 * (1.0 - age) / max(1.0, gl_Position.w), 1.0, 10.0);
    pixel_color = mix(vec3(1.0, 0.94, 0.60), vec3(0.08, 0.87, 0.72), age);
}
