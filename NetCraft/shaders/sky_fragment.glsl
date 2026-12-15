#ifdef GL_ES
precision mediump float;
#endif

uniform sampler2D sampler;
uniform float timer;
uniform vec2 weather;

varying vec2 fragment_uv;

void main() {
    vec2 uv = vec2(timer, fragment_uv.t);
    vec3 sky = texture2D(sampler, uv).rgb;
    sky *= mix(vec3(1.0), vec3(0.48, 0.56, 0.68), weather.x);
    if (weather.y > 0.0) {
        float wave = abs(fragment_uv.t - (1.0 - weather.y));
        float glow = 1.0 - smoothstep(0.0, 0.23, wave);
        vec3 aurora = mix(vec3(0.12, 0.94, 0.63), vec3(1.0, 0.79, 0.27), glow);
        sky = mix(sky, aurora, (0.9 + 2.0 * glow) * weather.y * (1.0 - weather.y));
    }
    gl_FragColor = vec4(sky, 1.0);
}
