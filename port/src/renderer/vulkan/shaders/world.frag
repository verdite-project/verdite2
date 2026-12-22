#version 450
#extension GL_GOOGLE_include_directive : require
// The PS1's colour path: texture modulation, dither and 15-bit colour (or the
// true-colour extension), with blending left to the hardware. Each blend mode
// picks an output alpha that makes the fixed blend equation blend only the
// texels with the STP bit (see blend_output).
#include "draw.glsl"

// The pages with their mip chains (texture_mips.h): colour weighted by
// coverage, which is alpha. pages is nearest, smooth_pages trilinear.
layout(set = 0, binding = 0) uniform sampler2DArray pages;
layout(set = 0, binding = 2) uniform sampler2DArray smooth_pages;
// Light left by ambient occlusion and the camera depth it was measured at
// (vulkan_ambient_occlusion.h).
layout(set = 1, binding = 0) uniform sampler2D occlusion;
// The light sets (LightSetRows in vulkan_pipelines.h), light_set_rows each.
layout(set = 0, binding = 3) readonly buffer LightSets {
    vec4 rows[];
} light_sets;
// The lights GAME's effects cast (PointLightRows in vulkan_backend.cpp), in the shown camera's space.
struct PointLight {
    vec4 place;   // and its radius
    vec4 color;
};
layout(set = 0, binding = 4) readonly buffer PointLights {
    uvec4 count;
    PointLight lights[];
} point_lights;

layout(location = 0) in vec2 in_uv;
layout(location = 1) in vec3 in_shade;
layout(location = 2) flat in uvec4 in_uv_bounds;
layout(location = 3) flat in uvec4 in_flags;   // layer, texturing, dither, world
layout(location = 4) in vec3 in_camera;        // z = 0: not world
layout(location = 5) in vec3 in_clear;         // the colour before the depth cue
layout(location = 6) flat in uint in_fogged;      // by its light set's fog
layout(location = 7) in vec4 in_normal;            // model space, and its length
layout(location = 8) flat in uvec4 in_light;       // light set (0: none), tint
layout(location = 9) flat in uint in_keep;         // its share over what is behind it, 255: all

layout(location = 10) in vec2 in_tile;             // x and z in model space, in map tiles from the middle

layout(location = 11) flat in uint in_one_sided;   // 1: not drawn seen from behind

layout(location = 12) flat in uint in_scroll;      // rows its texture moved since the update before

layout(location = 13) flat in uint in_water;       // water_*

// What the water shows (vulkan_water.h): the world it mirrors, and the surfaces under it.
layout(set = 2, binding = 0) uniform sampler2D mirror;
layout(set = 2, binding = 1) uniform sampler2D surfaces;   // normal xyz, camera depth (0: none)

layout(location = 0) out vec4 out_color;

const uint light_set_rows = 12u;

const float rgb8_max = 255.0;
// The GTE's IR registers saturate here.
const float ir_max = 32767.0;
const float game_unity = 4096.0;
const int rgb5_max = 31;
// Level 0 marks transparent texels with alpha 0, STP with 254, opaque with 255.
const float stp_alpha_threshold = 254.5 / 255.0;
// Depths this far apart, relative to the nearer, are different surfaces.
const float same_surface = 0.05;
const int dither_offsets[16] = int[16](-4, 0, -3, 1, 2, -2, 3, -1, -3, 1, -4, 0, 3, -1, 2, -2);

// A world fragment past the enhanced depth is drawn the game's way.
bool plain() {
    return draw.enhanced_depth > 0.0 && in_camera.z > draw.enhanced_depth;
}

// The face's texel rectangle at level 0: its first and last texel.
ivec4 face_texels() {
    ivec2 low = ivec2(in_uv_bounds.xy);
    return ivec4(low, max(low, ivec2(in_uv_bounds.zw) - 1));
}

// The mip levels whose texels stay inside the smallest aligned square that
// holds the face's rectangle, so a face never takes in a far neighbour's texels.
int square_levels(ivec4 rect) {
    ivec2 spread = rect.xy ^ rect.zw;
    return findMSB(spread.x | spread.y) + 1;
}

// The level a fragment's footprint (dx, dy: in_uv's derivatives) is nearest to,
// held inside the face's square.
int mip_level(vec2 dx, vec2 dy) {
    vec2 size = vec2(textureSize(pages, 0).xy);
    float footprint = max(length(dx * size), length(dy * size));
    int level = int(floor(log2(max(footprint, 1e-6)) + 0.5));
    return clamp(level, 0, square_levels(face_texels()));
}

// A mipmapped texel as its covered texels' colour, nearest's transparency and
// STP kept, so cut-outs keep their original edge. Nothing covered: nearest.
vec4 uncovered(vec4 texel, vec4 nearest) {
    return texel.a > 0.0 ? vec4(texel.rgb / texel.a, nearest.a) : nearest;
}

// Smoothed sampling for world surfaces (Balanced) at a level: bilinear or
// three-point taps inside the face's rectangle, weighted by their coverage.
// Sharp keeps each texel flat and blends only the screen pixel its edge
// crosses, so magnified texels come out evenly sized.
vec4 filtered(vec2 uv, vec4 nearest, int level, vec2 dx, vec2 dy) {
    vec2 size = vec2(textureSize(pages, level).xy);
    vec2 position = uv * size - 0.5;
    vec2 f = fract(position);
    if ((draw.flags & draw_filter_sharp) != 0u) {
        vec2 texels_per_pixel = (abs(dx) + abs(dy)) * size;
        f = clamp((f - 0.5) / clamp(texels_per_pixel, 1e-6, 1.0) + 0.5, 0.0, 1.0);
    }
    ivec2 base = ivec2(floor(position));
    ivec4 rect = face_texels() >> level;
    int layer = int(in_flags.x);
    vec4 t00 = texelFetch(pages, ivec3(clamp(base, rect.xy, rect.zw), layer), level);
    vec4 t10 = texelFetch(pages, ivec3(clamp(base + ivec2(1, 0), rect.xy, rect.zw), layer), level);
    vec4 t01 = texelFetch(pages, ivec3(clamp(base + ivec2(0, 1), rect.xy, rect.zw), layer), level);
    vec4 t11 = texelFetch(pages, ivec3(clamp(base + ivec2(1, 1), rect.xy, rect.zw), layer), level);
    vec4 w;
    if ((draw.flags & draw_filter_three_point) != 0u)
        w = f.x + f.y < 1.0 ? vec4(1.0 - f.x - f.y, f.x, f.y, 0.0) : vec4(0.0, 1.0 - f.y, 1.0 - f.x, f.x + f.y - 1.0);
    else
        w = vec4((1.0 - f.x) * (1.0 - f.y), f.x * (1.0 - f.y), (1.0 - f.x) * f.y, f.x * f.y);
    vec4 sum = t00 * w.x + t10 * w.y + t01 * w.z + t11 * w.w;
    return uncovered(sum, nearest);
}

// Texels a fragment's footprint spans at level 0: the short axis, or the long
// one over the anisotropy, as the hardware picks its level.
float anisotropic_footprint(vec2 dx, vec2 dy) {
    vec2 size = vec2(textureSize(pages, 0).xy);
    float x_axis = length(dx * size), y_axis = length(dy * size);
    return max(min(x_axis, y_axis), max(x_axis, y_axis) / draw.anisotropy);
}

// Bilinear filtering from the mip chain by the hardware, trilinear and
// anisotropic. The footprint is held inside the face's square, and the centre
// inside its rectangle.
vec4 trilinear(vec2 at, vec4 nearest, vec2 dx, vec2 dy) {
    vec2 size = vec2(textureSize(pages, 0).xy);
    ivec4 rect = face_texels();
    float footprint = anisotropic_footprint(dx, dy);
    float limit = exp2(float(square_levels(rect)));
    float scale = footprint > limit ? limit / footprint : 1.0;
    // Half a texel of the coarser level blended, so its taps stay in the rectangle.
    float inset = 0.5 * exp2(ceil(max(log2(max(footprint * scale, 1e-6)), 0.0)));
    vec2 centre = vec2(rect.xy + rect.zw + 1) * 0.5;
    vec2 low = min(vec2(rect.xy) + inset, centre), high = max(vec2(rect.zw + 1) - inset, centre);
    vec2 uv = clamp(at * size, low, high) / size;
    return uncovered(textureGrad(smooth_pages, vec3(uv, float(in_flags.x)), dx * scale, dy * scale), nearest);
}

// Nearest (or sharp) filtering with mipmaps: the original texel while it covers
// a pixel or more, fading into trilinear as it shrinks to half a pixel, where
// nearest only shimmers. Measured along the footprint's long axis: nearest takes
// one tap, so a slanted face skips texels along it whatever the anisotropy.
vec4 minified_nearest(vec2 uv, vec4 nearest, vec2 dx, vec2 dy) {
    vec2 size = vec2(textureSize(pages, 0).xy);
    float long_axis = max(length(dx * size), length(dy * size));
    float fade = clamp(log2(max(long_axis, 1e-6)), 0.0, 1.0);
    return fade > 0.0 ? mix(nearest, trilinear(uv, nearest, dx, dy), fade) : nearest;
}

// A world surface's texel, as the filter and mipmap options draw it.
vec4 world_texel(vec2 uv, vec4 nearest, vec2 dx, vec2 dy) {
    bool mipmapped = (draw.flags & draw_mipmaps) != 0u;
    if ((draw.flags & draw_filter_sharp) != 0u) {
        vec4 sharp = filtered(uv, nearest, 0, dx, dy);
        return mipmapped ? minified_nearest(uv, sharp, dx, dy) : sharp;
    }
    bool smoothed = (draw.flags & (draw_filter_bilinear | draw_filter_three_point)) != 0u;
    if (!smoothed)
        return mipmapped ? minified_nearest(uv, nearest, dx, dy) : nearest;
    if (mipmapped && (draw.flags & draw_filter_bilinear) != 0u)
        return trilinear(uv, nearest, dx, dy);
    return filtered(uv, nearest, mipmapped ? mip_level(dx, dy) : 0, dx, dy);
}

// The face's texel at uv as it is drawn; alpha 0: none there.
vec4 texel_at(vec2 uv, vec2 dx, vec2 dy) {
    vec4 nearest = textureLod(pages, vec3(uv, float(in_flags.x)), 0.0);
    return nearest.a > 0.0 && in_flags.w != 0u && !plain() ? world_texel(uv, nearest, dx, dy) : nearest;
}

// uv inside its scrolling texture, which repeats.
vec2 wrapped(vec2 uv) {
    vec2 size = vec2(textureSize(pages, 0).xy);
    vec2 low = vec2(in_uv_bounds.xy) / size, across = vec2(in_uv_bounds.zw) / size - low;
    return low + fract((uv - low) / across) * across;
}

// A texture the game scrolls holds the update's own rows. Between updates it is shown part of the
// way from where it was: the two whole-row places that is between, blended.
vec4 scrolling_texel(vec2 uv, vec2 dx, vec2 dy) {
    float row = 1.0 / float(textureSize(pages, 0).y);
    float back = float(in_scroll) * draw.carry;
    float whole = floor(back), part = back - whole;
    vec4 a = texel_at(wrapped(uv + vec2(0.0, whole * row)), dx, dy);
    if (part == 0.0)
        return a;
    vec4 b = texel_at(wrapped(uv + vec2(0.0, (whole + 1.0) * row)), dx, dy);
    vec4 nearer = part < 0.5 ? a : b;
    return a.a > 0.0 && b.a > 0.0 ? vec4(mix(a.rgb, b.rgb, part), nearer.a) : nearer;
}

// main's ripples (its WaterWaves), as judged there, in world units.
const float ripple_length = 700.0;
const float ripple_push = 139.0;
const float ripple_shade = 0.51;

// One wave's slope at a place across the ground: its period goes as the root of its length, as deep water's.
vec2 wave_slope(vec2 place, vec2 heading, float length_, float height) {
    const float turn = 6.2831853;
    float period = 2.4 * sqrt(length_ / 700.0);
    return heading * (height * cos(turn / length_ * dot(heading, place) - turn / period * draw.water_seconds));
}

// Four at unrelated headings and lengths, so their sum does not repeat with the tiles.
vec2 ripple_slope(vec2 place) {
    return wave_slope(place, vec2(0.80, 0.60), ripple_length, 0.40) +
           wave_slope(place, vec2(-0.39, 0.92), ripple_length * 0.61, 0.28) +
           wave_slope(place, vec2(0.97, -0.26), ripple_length * 0.37, 0.20) +
           wave_slope(place, vec2(-0.70, -0.71), ripple_length * 0.23, 0.12);
}

// Where the water's texture is seen through its ripples, and how they shade it.
struct Ripple {
    vec2 uv;
    float light;
    vec2 slope; // across the ground
};
// The slope pushes the texel in the world, taken into the texture through the face's own mapping, so
// tiles agree however each is turned. It fades before a pixel spans too much of a wave to show it.
Ripple ripple_here(vec2 uv_dx, vec2 uv_dy) {
    vec4 camera = vec4(in_camera, 1.0);
    vec2 place = vec2(dot(draw.world_x, camera), dot(draw.world_z, camera));
    vec2 dx = dFdx(place), dy = dFdy(place);
    float area = dx.x * dy.y - dx.y * dy.x;
    if (in_water != water_surface || (draw.flags & draw_ripples) == 0u || in_camera.z <= 0.0 || plain() || abs(area) <= 1e-6)
        return Ripple(in_uv, 1.0, vec2(0.0));
    float footprint = max(length(dx), length(dy));
    vec2 slope = ripple_slope(place) * (1.0 - smoothstep(ripple_length * 0.03, ripple_length * 0.09, footprint));
    vec2 push = slope * ripple_push;
    vec2 on_screen = vec2(dy.y * push.x - dy.x * push.y, dx.x * push.y - dx.y * push.x) / area;
    return Ripple(wrapped(in_uv + uv_dx * on_screen.x + uv_dy * on_screen.y),
                  max(1.0 + ripple_shade * dot(slope, vec2(0.6, 0.8)), 0.05), slope);
}

// The light ambient occlusion leaves this fragment: the measured texels around
// it that are its own surface, by bilinear weight. 1 where none are: the HUD,
// the held weapon, translucent faces, a face drawn over a nearer one.
float occlusion_light() {
    if ((draw.flags & draw_occlusion) == 0u || in_camera.z <= 0.0 || plain())
        return 1.0;
    vec2 target = vec2(draw.view_columns.y * 2.0, 240.0) * float(draw.pixel_scale);
    ivec2 size = textureSize(occlusion, 0);
    vec2 position = gl_FragCoord.xy / target * vec2(size) - 0.5;
    ivec2 base = ivec2(floor(position));
    vec2 f = fract(position);
    float sum = 0.0, total = 0.0;
    for (int i = 0; i < 4; ++i) {
        ivec2 offset = ivec2(i & 1, i >> 1);
        vec2 texel = texelFetch(occlusion, clamp(base + offset, ivec2(0), size - 1), 0).rg;
        if (abs(texel.g - in_camera.z) > same_surface * in_camera.z)
            continue;
        float weight = max((offset.x == 1 ? f.x : 1.0 - f.x) * (offset.y == 1 ? f.y : 1.0 - f.y), 1e-3);
        sum += texel.r * weight;
        total += weight;
    }
    return total > 0.0 ? sum / total : 1.0;
}

bool lit_per_pixel() {
    return (draw.flags & draw_pixel_lighting) != 0u && in_light.x != 0u && !plain();
}

// The light sets this pixel takes its colour and fog from, and their shares: its own, or for
// a map tile's those of the four tiles whose centres are around it.
struct Blend {
    uvec4 sets; // index + 1
    vec4 shares;
};
Blend blend_here() {
    uint row = (in_light.x - 1u) * light_set_rows + 9u;
    if (light_sets.rows[row].w == 0.0)
        return Blend(uvec4(in_light.x), vec4(1.0, 0.0, 0.0, 0.0));
    vec2 across = min(abs(in_tile), vec2(0.5)); // a tile's mesh reaches a little past it
    ivec2 beside = ivec2(in_tile.x < 0.0 ? 0 : 2, in_tile.y < 0.0 ? 0 : 2);
    uvec4 sets = uvec4(light_sets.rows[row + 1u][1], light_sets.rows[row + 1u][beside.x],
                       light_sets.rows[row + uint(beside.y)][1], light_sets.rows[row + uint(beside.y)][beside.x]);
    vec4 shares = vec4((1.0 - across.x) * (1.0 - across.y), across.x * (1.0 - across.y), (1.0 - across.x) * across.y,
                       across.x * across.y);
    shares *= vec4(notEqual(sets, uvec4(0u)));
    return Blend(max(sets, uvec4(1u)), shares / dot(shares, vec4(1.0)));
}

// The colour the game lights this pixel's normal with, before its depth cue
// (render_light_normal, without its rounding). The blended normal is held to
// the length blended from its corners, so at a corner it is the game's own.
vec3 lit_clear(Blend blend) {
    uint row = (in_light.x - 1u) * light_set_rows;
    float blended = length(in_normal.xyz);
    vec3 normal = blended > 0.0 ? in_normal.xyz * (in_normal.w / blended) : in_normal.xyz;
    vec3 dots = clamp(vec3(dot(light_sets.rows[row].xyz, normal), dot(light_sets.rows[row + 1u].xyz, normal),
                           dot(light_sets.rows[row + 2u].xyz, normal)), 0.0, ir_max);
    vec4 r = vec4(0.0), g = vec4(0.0), b = vec4(0.0);
    for (int i = 0; i < 4; ++i) {
        uint from = (blend.sets[i] - 1u) * light_set_rows;
        r += light_sets.rows[from + 3u] * blend.shares[i];
        g += light_sets.rows[from + 4u] * blend.shares[i];
        b += light_sets.rows[from + 5u] * blend.shares[i];
    }
    vec3 intensity = vec3(r.w, g.w, b.w) * 16.0 + vec3(dot(r.xyz, dots), dot(g.xyz, dots), dot(b.xyz, dots));
    return min(vec3(in_light.yzw) * clamp(intensity, 0.0, ir_max) / game_unity, rgb8_max);
}

// How far the game's cue at the corners, blended across the face, took of
// the clear colour, 0..1.
float corner_cue() {
    float reach = dot(in_clear, in_clear);
    return reach < 1.0 ? 0.0 : clamp(1.0 - dot(in_shade, in_clear) / reach, 0.0, 1.0);
}

// How far the game fogs a point of this light set at this depth or distance, 0..1: the geometry
// library's cue (in floats, without its rounding), bent as the game bends it
// (fog_cue in frontend.h).
float set_fog_at(uint set, float measured) {
    uint row = (set - 1u) * light_set_rows;
    uint curve = uint(light_sets.rows[row].w);
    float slope = light_sets.rows[row + 1u].w;
    float cue = clamp(16.0 * draw.cue_projection_distance * slope / measured + 5120.0, 0.0, game_unity);
    if (curve == fog_curve_bent)
        cue += max(cue - 2800.0, 0.0) * 2.0;
    else if (curve == fog_curve_shifted)
        cue = max(cue - 800.0, 0.0) * 2.0;
    else
        cue = 0.0;
    return min(cue / game_unity, 1.0);
}

float fog_at(Blend blend, float measured) {
    float fog = 0.0;
    for (int i = 0; i < 4; ++i)
        if (blend.shares[i] > 0.0)
            fog += set_fog_at(blend.sets[i], measured) * blend.shares[i];
    return fog;
}

// Whether the fog is worked out at this pixel. The corners' own is for the way straight to the eye,
// not the longer one over the water.
bool fogged_here() {
    bool per_pixel = (draw.flags & (draw_fog_depth | draw_fog_distance | draw_mirror)) != 0u && !plain();
    return per_pixel && in_fogged != 0u && in_camera.z > 0.0;
}

// The depth or distance the fog goes by. The game draws the map as far as its fog reaches looking
// level, so what the water shows, seen looking up, is fogged by no less than that: the map would
// end in plain sight.
float fog_reach() {
    if ((draw.flags & draw_fog_distance) != 0u)
        return length(in_camera);
    if ((draw.flags & draw_mirror) == 0u)
        return in_camera.z;
    vec2 ahead = vec2(draw.world_x.z, draw.world_z.z);
    vec2 across = vec2(dot(draw.world_x.xyz, in_camera), dot(draw.world_z.xyz, in_camera));
    return max(in_camera.z, dot(across, ahead) / max(length(ahead), 1e-3));
}

// This pixel's face's normal in the camera's space, towards the eye; 0 where it has none. Taken before
// any fragment discards.
vec3 face_normal = vec3(0.0);
vec3 face_normal_here() {
    vec3 normal = cross(dFdx(in_camera), dFdy(in_camera));
    float size = length(normal);
    if (in_camera.z <= 0.0 || size <= 0.0)
        return vec3(0.0);
    return normal * ((dot(normal, in_camera) > 0.0 ? -1.0 : 1.0) / size);
}

// What the point lights add here, in shares of the face's tint. In the mirror they stand where
// their images do. The sky is out of their reach, though its dome is not.
vec3 point_light() {
    vec3 sum = vec3(0.0);
    if (in_water == water_none)
        return sum;
    for (uint i = 0u; i < point_lights.count.x; ++i) {
        vec4 light = point_lights.lights[i].place;
        if ((draw.flags & draw_mirror) != 0u)
            light.xyz += 2.0 * (draw.mirror_height - dot(draw.world_y, vec4(light.xyz, 1.0))) * draw.world_y.xyz;
        vec3 way = light.xyz - in_camera;
        float near = 1.0 - dot(way, way) / (light.w * light.w);
        if (near <= 0.0)
            continue;
        float facing = max(dot(face_normal, way) / max(length(way), 1e-3), 0.0);
        sum += point_lights.lights[i].color.rgb * (facing * near * near);
    }
    return sum;
}

// The game's colour bytes at this fragment. Fog is black, and drawn per pixel
// takes its share of the clear colour at this pixel's depth or distance. Lit per
// pixel, the clear colour is this pixel's own, and fog at the corners moves it
// as far as the corners' cue moved theirs.
vec3 shade() {
    bool lit = lit_per_pixel();
    Blend blend = in_light.x != 0u ? blend_here() : Blend(uvec4(1u), vec4(0.0));
    vec3 clear = lit ? min(lit_clear(blend) + vec3(in_light.yzw) * point_light(), rgb8_max) : in_clear;
    if (fogged_here())
        return clear * (1.0 - fog_at(blend, fog_reach()));
    if (!lit)
        return in_shade;
    return in_shade + (clear - in_clear) * (1.0 - corner_cue());
}

// The PS1's 15-bit colour: 5-bit channels, dithered on the original pixel grid.
// Returns 0..1 in steps of 1/31. light: what ambient occlusion leaves, 0..1.
vec3 classic_color(vec3 game_shade, vec4 texel_color, uint texturing, float light) {
    ivec3 shade = ivec3(clamp(floor(game_shade), 0.0, rgb8_max));
    ivec3 texel = ivec3(floor(texel_color.rgb * float(rgb5_max) + 0.5));
    ivec3 foreground = shade;
    if (texturing == texturing_modulated)
        foreground = (texel * shade) >> 4;
    if (texturing == texturing_raw)
        foreground = texel << 3;
    foreground = ivec3(floor(vec3(foreground) * light + 0.5));
    int offset = 0;
    if (in_flags.z != 0u) {
        ivec2 logical = ivec2(gl_FragCoord.xy) / int(draw.pixel_scale);
        offset = dither_offsets[(logical.y & 3) * 4 + (logical.x & 3)];
    }
    return vec3(clamp((foreground + ivec3(offset)) >> 3, ivec3(0), ivec3(rgb5_max))) / float(rgb5_max);
}

// 24-bit colour, no dither (Balanced's true colour), 0..1.
vec3 true_color(vec3 game_shade, vec4 texel_color, uint texturing, float light) {
    vec3 shade = clamp(floor(game_shade), 0.0, rgb8_max);
    vec3 base = shade;
    if (texturing == texturing_modulated)
        base = texel_color.rgb * float(rgb5_max) * shade / 16.0;
    if (texturing == texturing_raw)
        base = texel_color.rgb * float(rgb5_max << 3);
    return clamp(base * light, 0.0, rgb8_max) / rgb8_max;
}

// A quarter of the colour, truncated to 15 bits as the PS1 did unless in true colour.
vec3 quarter(vec3 color) {
    if ((draw.flags & draw_true_color) != 0u)
        return color * 0.25;
    return floor(color * float(rgb5_max) / 4.0) / float(rgb5_max);
}

// Colour and alpha for the run's blend pipeline:
//   average: src * a + dst * (1 - a), a = 1/2 for STP texels, 1 otherwise
//   add, add quarter, subtract's opaque pass: src + dst * a, a = 1 STP, 0 otherwise
//   subtract's STP pass: dst - src
// A texel the pass must leave alone outputs what the equation keeps dst with.
vec4 blend_output(vec3 color, bool stp) {
    switch (draw.blend) {
    case blend_average:
        return vec4(color, stp ? 0.5 : 1.0);
    case blend_add:
        return vec4(color, stp ? 1.0 : 0.0);
    case blend_add_quarter:
        return vec4(stp ? quarter(color) : color, stp ? 1.0 : 0.0);
    case blend_subtract:
        if ((draw.flags & draw_subtract_stp_pass) != 0u)
            return vec4(stp ? color : vec3(0.0), 1.0);
        return vec4(stp ? vec3(0.0) : color, stp ? 1.0 : 0.0);
    default:
        return vec4(color, 1.0);
    }
}

// main's water (its SurfaceMaterial, WaterMurk and PlanarReflections), as judged there.
const float mirrored_straight_down = 0.12, mirrored_at_a_glance = 0.6;
const float mirror_bend = 4.0;            // game pixels a ripple's slope of 1 moves the image
const float mirror_within = 48.0;         // world units off mirror_height that still mirror
const float highest_swell = 338.0;        // water_field.cpp
const float clear_of_water = 8.0;         // above it, for its own floor not to show in it
const vec3 murk_color = vec3(0.03, 0.05, 0.06);
const float level_cosine = 0.75;

float world_height(vec3 camera) { return dot(draw.world_y, vec4(camera, 1.0)); }

// Where this pixel is on the target, 0..1.
vec2 on_target() { return gl_FragCoord.xy / (vec2(draw.view_columns.y * 2.0, 240.0) * float(draw.pixel_scale)); }

// The share of the mirror this pixel of the water shows (Schlick's), and its colour.
vec4 mirrored(vec3 normal, vec2 slope) {
    float within = mirror_within + ((draw.flags & draw_ripples) != 0u ? highest_swell : 0.0);
    if ((draw.flags & draw_reflections) == 0u || abs(world_height(in_camera) - draw.mirror_height) > within)
        return vec4(0.0);
    float facing = clamp(abs(dot(normalize(in_camera), normal)), 0.0, 1.0);
    float share = mirrored_straight_down + (mirrored_at_a_glance - mirrored_straight_down) * pow(1.0 - facing, 5.0);
    vec2 ahead = vec2(draw.world_x.z, draw.world_z.z);
    ahead /= max(length(ahead), 1e-3);
    vec2 bend = vec2(dot(slope, vec2(draw.world_x.x, draw.world_z.x)), dot(slope, ahead)) * mirror_bend;
    vec2 at = on_target() + bend / vec2(draw.view_columns.y * 2.0, 240.0);
    return vec4(texture(mirror, clamp(at, 0.0, 1.0)).rgb, share);
}

// The camera depth of the floor under this pixel of the water; 0: none. A hairline crack between two
// of the floor's tiles takes the depth beside it, but not that of what stands in front of the water.
float floor_depth() {
    ivec2 size = textureSize(surfaces, 0);
    ivec2 at = ivec2(on_target() * vec2(size));
    float here = texelFetch(surfaces, clamp(at, ivec2(0), size - 1), 0).w;
    if (here > 0.0)
        return here;
    const ivec2 beside[4] = ivec2[4](ivec2(-1, 0), ivec2(1, 0), ivec2(0, -1), ivec2(0, 1));
    float nearest = 0.0;
    for (int i = 0; i < 4; ++i) {
        float depth = texelFetch(surfaces, clamp(at + beside[i], ivec2(0), size - 1), 0).w;
        if (depth > in_camera.z && (nearest == 0.0 || depth < nearest))
            nearest = depth;
    }
    return nearest;
}

// How much the water between this pixel and the floor hides it, 0..1. No floor is all water.
float murk() {
    if (draw.murk_distance <= 0.0 || plain())
        return 0.0;
    float depth = floor_depth();
    if (depth <= 0.0)
        return 1.0;
    float through = max(depth - in_camera.z, 0.0) * length(in_camera) / in_camera.z;
    return 1.0 - exp(-through / draw.murk_distance);
}

float fog_here() {
    if (in_fogged == 0u || in_light.x == 0u)
        return 0.0;
    return fogged_here() ? fog_at(blend_here(), fog_reach()) : corner_cue();
}

// A water face's output (blend_output's) with the murk over what is seen through it, and what it
// mirrors over both.
vec4 over_water(vec4 drawn, vec2 slope) {
    bool averaged = draw.blend == blend_average || draw.blend == blend_opaque;
    vec3 normal = face_normal;
    if (normal == vec3(0.0) || draw.blend == blend_subtract)
        return drawn;
    float murky = abs(dot(normal, draw.world_y.xyz)) >= level_cosine ? murk() : 0.0;
    vec4 image = mirrored(normal, slope);
    // What the face adds, and how much of what is behind it stays.
    vec3 added = averaged ? drawn.rgb * drawn.a : drawn.rgb;
    float kept = averaged ? 1.0 - drawn.a : drawn.a;
    added = mix(added, murk_color * (1.0 - fog_here()), murky);
    added = mix(added, image.rgb, image.a);
    kept *= (1.0 - murky) * (1.0 - image.a);
    return averaged ? vec4(added / max(1.0 - kept, 1e-3), 1.0 - kept) : vec4(added, kept);
}

void main() {
    // Taken before any fragment discards.
    vec2 uv_dx = dFdx(in_uv), uv_dy = dFdy(in_uv);
    Ripple ripple = ripple_here(uv_dx, uv_dy);
    face_normal = face_normal_here();
    // The game's front faces are clockwise on the screen, the pipeline's counter-clockwise.
    // In the mirror they go round the other way, and nothing shows its back.
    bool in_mirror = (draw.flags & draw_mirror) != 0u;
    if (in_mirror ? !gl_FrontFacing : in_one_sided != 0u && gl_FrontFacing)
        discard;
    // The image of what is under the water, its floor, is above it.
    if (in_mirror && world_height(in_camera) < draw.mirror_height + clear_of_water)
        discard;
    uint texturing = in_flags.y;
    vec4 texel_color = vec4(1.0);
    if (texturing != texturing_solid) {
        texel_color = in_scroll != 0u && draw.carry > 0.0 ? scrolling_texel(ripple.uv, uv_dx, uv_dy)
                                                          : texel_at(ripple.uv, uv_dx, uv_dy);
        if (texel_color.a == 0.0)
            discard;
    }
    float light = occlusion_light() * ripple.light;
    vec3 game_shade = shade();
    vec3 color = (draw.flags & draw_true_color) != 0u ? true_color(game_shade, texel_color, texturing, light)
                                                      : classic_color(game_shade, texel_color, texturing, light);
    // A textured face blends only its STP texels; an untextured one blends whole.
    bool stp = texturing == texturing_solid || texel_color.a < stp_alpha_threshold;
    // A face drawn in part (a slain monster's body fading) is in an average run
    // (frame_batch.cpp): its share is the alpha, whatever its texels' STP bits.
    if (in_keep < 255u) {
        out_color = vec4(color, float(in_keep) / 255.0);
        return;
    }
    out_color = blend_output(color, stp);
    if (in_water == water_surface && in_camera.z > 0.0)
        out_color = over_water(out_color, ripple.slope);
}
