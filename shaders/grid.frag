#version 450
#pragma lx_common
layout(location = 0) in vec3 v_world;
layout(location = 0) out vec4 o_color;
layout(push_constant) uniform Grid { vec4 grid; } g;   // x: cell (m), y: heavy lines every (m)
// how much of a line of this grid is under the pixel; w: how many cells a pixel covers
float grid_line(vec2 p, float scale, out float w) {
    vec2 c = p / scale;
    vec2 fw = fwidth(c);
    w = max(fw.x, fw.y);
    vec2 d = abs(fract(c - 0.5) - 0.5) / fw;
    return 1.0 - min(min(d.x, d.y), 1.0);
}
void main() {
    float cell = g.grid.x > 0.0 ? g.grid.x : 1.0;
    float heavy = g.grid.y > 0.0 ? g.grid.y : 10.0;
    float dist = length(u.camera_pos.xyz - v_world);
    float far = max(160.0, heavy * 16.0);
    float fade = 1.0 - smoothstep(far * 0.2, far, dist);
    float wm, wh;
    float minor = grid_line(v_world.xz, cell, wm) * 0.18;
    float major = grid_line(v_world.xz, heavy, wh) * 0.35;
    // small cells fade out before their lines run together into grey
    minor *= 1.0 - smoothstep(0.12, 0.45, wm);
    major *= 1.0 - smoothstep(0.25, 0.6, wh);
    float a = max(minor, major) * fade;
    vec3 col = vec3(0.6);
    vec2 axis = abs(v_world.xz) / fwidth(v_world.xz);
    if (axis.y < 1.5) { col = vec3(0.9, 0.25, 0.25); a = max(a, 0.8 * fade); }   // X axis (z = 0)
    if (axis.x < 1.5) { col = vec3(0.25, 0.45, 0.95); a = max(a, 0.8 * fade); }  // Z axis (x = 0)
    if (a < 0.003) discard;
    o_color = vec4(col, a);
}
