#version 450
// Present [C CB3GraphicsManager::PresentDrawBuffer 0x2270B0 -> CBlit::BuildPacket 0x22B540]: the render buffer is
// drawn into the display buffer as a texture with TFX = MODULATE and vertex colour luBrightness = min(255,
// 256 * brightness), brightness 1.0 by default: every channel is multiplied by 255/128 and clamped.
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 out_color;
layout(set = 2, binding = 0) uniform sampler2D scene;
layout(set = 2, binding = 1) uniform sampler2D pre2d;   // hdr: the frame before the 2D stage (hdr2.z 1), else the frame again
// x: brightness factor, y: dither (perf1), z: the PS2 output (ps2out, 1 on), w: its matrix (0-3); size: the output's
// width and height in pixels; hdr (GitHub #44, include/b3gfx/hdr_map.h): x the output (0 SDR: the code below as before,
// 1 scRGB, 2 HDR10 / PQ), y paper white (nits), z 1 = Enhanced, w 1 = sRGB's curve below white (else 2.2); hdr2: x e (the
// frame's brightest, linear past white), y a (peak / paper - 1), z 1 = pre2d holds the frame before the 2D stage: a pixel the
// 2D changed is not expanded (the HUD, menus and prompts stay at or below paper white)
layout(set = 3, binding = 0) uniform PresentUniforms { vec4 scale; vec4 size; vec4 hdr; vec4 hdr2; };
// ps2out (issue #24, docs/native-renderer.md §11.1): the PS2's display buffer is PSMCT16S (DISPFB2 0x51400) and the blit
// draws into it with DTHE = 1 and DIMX = one of four matrices, the next every present (D_0049B520[lnRotate], lnRotate =
// (lnRotate + 1) % 4): each 8-bit channel plus the matrix's entry for the pixel (x & 3, y & 3), clamped, keeps its top
// 5 bits; the PCRTC shows them as 8-bit with the low 3 bits zero [L: PCSX2's 16-bit expansion, read as a reference].
// The PS2's pixel is the 640 x 448 frame's (the dither's grid scaled to the output, its 4:3 pixel 448 / 480 as wide as
// it is high).
const uvec2 kDimx[4] = uvec2[4](uvec2(0x71603524u, 0x60712435u), uvec2(0x04156273u, 0x15047362u),
                                uvec2(0x53421706u, 0x42530617u), uvec2(0x26374051u, 0x37265140u));
// hdr: hdr_map.h's decode / highlight / map_linear / encode_*, line for line
float hdr_decode(float v, bool srgb) {
    if (v <= 0.0) return 0.0;
    if (srgb && v <= 1.0) return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4);
    return pow(v, 2.2);
}
float hdr_highlight(float x, float e, float a) {
    if (x <= 0.0 || a <= 0.0) return 0.0;
    if (a >= e) {
        const float t = min(x / e, 1.0);
        return min(x + (a - e) * t * t, a);
    }
    return a * (1.0 - exp(-x / a));
}
float hdr_channel(float v, bool expand) {
    float o = hdr_decode(min(v, 1.0), hdr.w > 0.5);
    if (expand && v > 1.0) o += hdr_highlight(hdr_decode(v, false) - 1.0, hdr2.x, hdr2.y);
    return o;
}
float hdr_pq(float nits) {
    const float m1 = 2610.0 / 16384.0, m2 = 2523.0 / 4096.0 * 128.0;
    const float c1 = 3424.0 / 4096.0, c2 = 2413.0 / 4096.0 * 32.0, c3 = 2392.0 / 4096.0 * 32.0;
    const float y = pow(clamp(nits / 10000.0, 0.0, 1.0), m1);
    return pow((c1 + c2 * y) / (1.0 + c3 * y), m2);
}
vec3 hdr_out(vec3 v, bool expand) {
    const vec3 lin = vec3(hdr_channel(v.r, expand), hdr_channel(v.g, expand), hdr_channel(v.b, expand));
    if (hdr.x < 1.5) return lin * (hdr.y / 80.0);   // scRGB: 1.0 = 80 nits
    const vec3 w = vec3(dot(vec3(0.627404, 0.329283, 0.043313), lin), dot(vec3(0.069097, 0.919540, 0.011362), lin),
                        dot(vec3(0.016391, 0.088013, 0.895595), lin)) * hdr.y;
    return vec3(hdr_pq(w.r), hdr_pq(w.g), hdr_pq(w.b));
}
void main() {
    if (hdr.x > 0.5) {   // hdr: the frame unclamped (the PS2 output: its 15-bit value, at most white) into the HDR output
        vec3 v = texture(scene, v_uv).rgb * scale.x;
        if (scale.z > 0.5) {
            const vec3 ct = floor(texture(scene, v_uv).rgb * 255.0 + 0.5);
            const vec3 v8 = min(floor(ct * (scale.x * 128.0) / 128.0), vec3(255.0));
            const float px = floor(gl_FragCoord.x * 480.0 / size.y), py = floor(gl_FragCoord.y * 448.0 / size.y);
            const uvec2 m = kDimx[int(scale.w) & 3];
            const uint row = uint(py) & 3u, col = uint(px) & 3u;
            const uint word = row < 2u ? m.x : m.y;
            uint e = (word >> ((row & 1u) * 16u + col * 4u)) & 7u;
            const float d = e >= 4u ? float(e) - 8.0 : float(e);
            v = floor(clamp(v8 + d, 0.0, 255.0) / 8.0) * 8.0 / 255.0;
        }
        // Enhanced, and the 3D's own pixel (the 2D left it as it was)
        const bool expand = hdr.z > 0.5 && (hdr2.z < 0.5 || texture(scene, v_uv).rgb == texture(pre2d, v_uv).rgb);
        out_color = vec4(hdr_out(max(v, vec3(0.0)), expand), 1.0);
        return;
    }
    vec3 c = min(texture(scene, v_uv).rgb * scale.x, vec3(1.0));
    if (scale.z > 0.5) {
        // the GS's 8-bit result of the blit: the render buffer's byte x luBrightness >> 7
        const vec3 ct = floor(texture(scene, v_uv).rgb * 255.0 + 0.5);
        const vec3 v8 = min(floor(ct * (scale.x * 128.0) / 128.0), vec3(255.0));
        const float px = floor(gl_FragCoord.x * 480.0 / size.y), py = floor(gl_FragCoord.y * 448.0 / size.y);
        const uvec2 m = kDimx[int(scale.w) & 3];
        const uint row = uint(py) & 3u, col = uint(px) & 3u;
        const uint word = row < 2u ? m.x : m.y;
        uint e = (word >> ((row & 1u) * 16u + col * 4u)) & 7u;
        const float d = e >= 4u ? float(e) - 8.0 : float(e);
        const vec3 q = floor(clamp(v8 + d, 0.0, 255.0) / 8.0);
        out_color = vec4(q * 8.0 / 255.0, 1.0);
        return;
    }
    if (scale.y > 0.0) {
        const float bayer[16] = float[16](0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);
        ivec2 p = ivec2(gl_FragCoord.xy) & 3;
        c = clamp(c + ((bayer[p.y * 4 + p.x] + 0.5) / 16.0 - 0.5) * scale.y / 255.0, 0.0, 1.0);
    }
    out_color = vec4(c, 1.0);
}
