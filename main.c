/*
 * sdl3_gpu_demo.c
 *
 * Demo scene: a voxel pagoda garden on a floating island — a five-story
 * pagoda with a golden spire, cherry-blossom and pine trees, flowers and
 * floating petals — rendered at night with real perspective projection,
 * depth testing, per-vertex lighting (cool ambient + moonlight, sixteen
 * warm point lights, emissive lanterns and windows) and an orbit camera
 * via the SDL_gpu API (SDL 3.x, SPIR-V).
 *
 * Build:  make            (requires glslc from the glslang-tools package)
 * Run:    ./sdl3_gpu_demo
 *
 * Windowed application: drag with the left mouse button to orbit the
 * camera, scroll to zoom, ESC or window close to quit. Headless
 * screenshotting is intentionally NOT part of the program; capture the
 * window with an external tool instead (see tools/capture_x11.c).
 *
 * The SPIR-V shader code is embedded into the executable at compile time
 * via generated .inc headers, so no files need to be on disk at runtime.
 */

#include <SDL3/SDL.h>
/* On Android this renames main() to SDL_main() and exports it, which is
 * the symbol SDLActivity's JNI glue looks for; on desktop it is a no-op. */
#include <SDL3/SDL_main.h>
#include <SDL3/SDL_gpu.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <math.h>

#include "shaders/vert_spv.inc"
#include "shaders/frag_spv.inc"

#define SCREEN_W 1280
#define SCREEN_H 720

/*
 * Vertex layout used for the vertex buffer (32 bytes per vertex):
 *   offset 0  : float3 pos   (x, y, z)
 *   offset 12 : float  nidx  (face normal index 0..5; keeps the color
 *                             attribute 16-byte aligned)
 *   offset 16 : float4 color (r, g, b albedo; a = emissive strength)
 *
 * Matches the vertex shader inputs (in_pos at location 0, in_color at 1,
 * in_nidx at 2). Lighting happens in the vertex shader from the uniform
 * buffer, so no baked per-face shades are needed.
 */
typedef struct
{
    float pos[3];
    float nidx;
    float color[4];
} Vertex;

/* Emissive strength written into the color alpha of the vertices pushed
 * while g_emit is non-zero (lanterns, windows). */
static float g_emit = 0.0f;

/* Column-major 4x4 matrix, stored as m[column * 4 + row]. */
typedef struct
{
    float m[16];
} Mat4;

#define MAX_VERTS 200000

static Vertex g_verts[MAX_VERTS];
static size_t g_vert_count;

/* ---- lighting uniforms (mirrors the shader's storage buffer, std430:
 * every member is a 16-byte vector/array, so the layout matches) ---- */

#define NUM_LIGHTS 16

typedef struct
{
    float projection[16];
    float ambient[4];
    float dir_dir[4];
    float dir_color[4];
    float lights[NUM_LIGHTS][4];
    float light_colors[NUM_LIGHTS][4];
} Uniforms;

static Uniforms g_uniforms;

/* Lantern lights: the first 12 hang under the three lower pagoda roofs
 * (filled in by fill_lights()), the last 4 are garden lamps. */
static const float g_garden_light_pos[4][3] = {
    { -2.6f, 0.12f, 6.0f }, { 6.0f, 0.12f, -2.6f },
    {  2.6f, 0.12f, -6.0f }, { -6.0f, 0.12f, 2.6f }
};

/* World position of light i (used to place the glowing lantern voxels). */
static void light_pos(int i, float *x, float *y, float *z)
{
    if (i < 12) {
        int story = i / 4;
        float off = (4.7f - 0.4f * (float)story) * 0.5f - 0.15f;
        *x = (i & 1) ? off : -off;
        *y = 0.9f + 2.1f * (float)story + 1.45f;
        *z = (i & 2) ? off : -off;
    } else {
        *x = g_garden_light_pos[i - 12][0];
        *y = g_garden_light_pos[i - 12][1];
        *z = g_garden_light_pos[i - 12][2];
    }
}

/* Fills g_uniforms with the static light setup; the projection matrix is
 * written separately whenever the camera changes. */
static void fill_lights(void)
{
    int i;

    memset(&g_uniforms, 0, sizeof(g_uniforms));

    /* Cool dim ambient + pale moonlight from above. */
    g_uniforms.ambient[0] = 0.40f; g_uniforms.ambient[1] = 0.38f;
    g_uniforms.ambient[2] = 0.52f; g_uniforms.ambient[3] = 0.18f;
    g_uniforms.dir_dir[0] = 0.45f; g_uniforms.dir_dir[1] = 0.80f;
    g_uniforms.dir_dir[2] = 0.40f;
    g_uniforms.dir_color[0] = 0.50f; g_uniforms.dir_color[1] = 0.58f;
    g_uniforms.dir_color[2] = 0.85f; g_uniforms.dir_color[3] = 0.22f;

    /* Pagoda lanterns: four corners under each of the three lower roofs. */
    for (i = 0; i < 12; i++) {
        float x, y, z;

        light_pos(i, &x, &y, &z);
        g_uniforms.lights[i][0] = x;
        g_uniforms.lights[i][1] = y;
        g_uniforms.lights[i][2] = z;
        g_uniforms.lights[i][3] = 1.2f;
        g_uniforms.light_colors[i][0] = 1.0f;
        g_uniforms.light_colors[i][1] = 0.62f;
        g_uniforms.light_colors[i][2] = 0.26f;
        g_uniforms.light_colors[i][3] = 5.0f;
    }

    /* Garden lamps. */
    for (i = 0; i < 4; i++) {
        g_uniforms.lights[12 + i][0] = g_garden_light_pos[i][0];
        g_uniforms.lights[12 + i][1] = g_garden_light_pos[i][1];
        g_uniforms.lights[12 + i][2] = g_garden_light_pos[i][2];
        g_uniforms.lights[12 + i][3] = 1.0f;
        g_uniforms.light_colors[12 + i][0] = 1.0f;
        g_uniforms.light_colors[12 + i][1] = 0.58f;
        g_uniforms.light_colors[12 + i][2] = 0.28f;
        g_uniforms.light_colors[12 + i][3] = 5.0f;
    }
}

/* ---- matrices (column-major, gluPerspective/lookAt style) ---- */

static void mat_perspective(Mat4 *out, float fovy_rad, float aspect,
                            float z_near, float z_far)
{
    const float f = 1.0f / tanf(fovy_rad * 0.5f);
    memset(out, 0, sizeof(*out));
    out->m[0] = f / aspect;
    out->m[5] = f;
    out->m[10] = (z_far + z_near) / (z_near - z_far);
    out->m[11] = -1.0f;
    out->m[14] = (2.0f * z_far * z_near) / (z_near - z_far);
}

static void mat_look_at(Mat4 *out,
                        float ex, float ey, float ez,
                        float cx, float cy, float cz,
                        float ux, float uy, float uz)
{
    /* Camera basis: z = normalize(eye - center), x = normalize(cross(up, z)),
     * y = cross(z, x). */
    float zx = ex - cx, zy = ey - cy, zz = ez - cz;
    float len = sqrtf(zx * zx + zy * zy + zz * zz);
    zx /= len; zy /= len; zz /= len;

    float xx = uy * zz - uz * zy;
    float xy = uz * zx - ux * zz;
    float xz = ux * zy - uy * zx;
    len = sqrtf(xx * xx + xy * xy + xz * xz);
    xx /= len; xy /= len; xz /= len;

    float yx = zy * xz - zz * xy;
    float yy = zz * xx - zx * xz;
    float yz = zx * xy - zy * xx;

    memset(out, 0, sizeof(*out));
    out->m[0] = xx;  out->m[1] = yx;  out->m[2] = zx;
    out->m[4] = xy;  out->m[5] = yy;  out->m[6] = zy;
    out->m[8] = xz;  out->m[9] = yz;  out->m[10] = zz;
    out->m[12] = -(xx * ex + xy * ey + xz * ez);
    out->m[13] = -(yx * ex + yy * ey + yz * ez);
    out->m[14] = -(zx * ex + zy * ey + zz * ez);
    out->m[15] = 1.0f;
}

/* out = a * b (both column-major). */
static void mat_multiply(Mat4 *out, const Mat4 *a, const Mat4 *b)
{
    Mat4 t;
    int c, r, k;
    for (c = 0; c < 4; c++) {
        for (r = 0; r < 4; r++) {
            float sum = 0.0f;
            for (k = 0; k < 4; k++) {
                sum += a->m[k * 4 + r] * b->m[c * 4 + k];
            }
            t.m[c * 4 + r] = sum;
        }
    }
    *out = t;
}

/* ---- scene geometry (world coordinates, y up) ---- */

static void push_vertex(float x, float y, float z, float nidx,
                        float r, float g, float b)
{
    if (g_vert_count >= MAX_VERTS) {
        return; /* scene is sized to fit; bail out safely if it isn't */
    }
    Vertex *v = &g_verts[g_vert_count++];
    v->pos[0] = x;
    v->pos[1] = y;
    v->pos[2] = z;
    v->nidx = nidx;
    v->color[0] = r;
    v->color[1] = g;
    v->color[2] = b;
    v->color[3] = g_emit;
}

/* One quad (a-b-c, a-c-d); nidx is the face normal index (0..5). */
static void push_quad(float ax, float ay, float az,
                      float bx, float by, float bz,
                      float cx, float cy, float cz,
                      float dx, float dy, float dz,
                      float r, float g, float b, float nidx)
{
    push_vertex(ax, ay, az, nidx, r, g, b);
    push_vertex(bx, by, bz, nidx, r, g, b);
    push_vertex(cx, cy, cz, nidx, r, g, b);
    push_vertex(ax, ay, az, nidx, r, g, b);
    push_vertex(cx, cy, cz, nidx, r, g, b);
    push_vertex(dx, dy, dz, nidx, r, g, b);
}

/* Axis-aligned box centered at (cx, cy, cz) with full size (sx, sy, sz).
 * Each face carries its axis normal index; the vertex shader does the
 * lighting. */
static void push_box(float cx, float cy, float cz,
                     float sx, float sy, float sz,
                     float r, float g, float b)
{
    const float x0 = cx - sx * 0.5f, x1 = cx + sx * 0.5f;
    const float y0 = cy - sy * 0.5f, y1 = cy + sy * 0.5f;
    const float z0 = cz - sz * 0.5f, z1 = cz + sz * 0.5f;

    push_quad(x0, y1, z0, x0, y1, z1, x1, y1, z1, x1, y1, z0,
              r, g, b, 0.0f); /* top (+y) */
    push_quad(x0, y0, z0, x1, y0, z0, x1, y0, z1, x0, y0, z1,
              r, g, b, 1.0f); /* bottom (-y) */
    push_quad(x1, y0, z0, x1, y1, z0, x1, y1, z1, x1, y0, z1,
              r, g, b, 2.0f); /* +x */
    push_quad(x0, y0, z0, x0, y0, z1, x0, y1, z1, x0, y1, z0,
              r, g, b, 3.0f); /* -x */
    push_quad(x0, y0, z1, x1, y0, z1, x1, y1, z1, x0, y1, z1,
              r, g, b, 4.0f); /* +z */
    push_quad(x0, y0, z0, x0, y1, z0, x1, y1, z0, x1, y0, z0,
              r, g, b, 5.0f); /* -z */
}

/* ---- deterministic pseudo-random numbers (same scene every run) ---- */

static unsigned g_rng = 20261209u;

static float rnd01(void)
{
    g_rng = g_rng * 1664525u + 1013904223u;
    return (float)((g_rng >> 8) & 0xFFFFFFu) / 16777216.0f;
}

/* Cherry-blossom tree rooted at (x, z); grass surface is at y = 0. */
static void push_cherry(float x, float z, float scale)
{
    int dx, dy, dz;

    push_box(x, 1.1f * scale, z,
             0.5f * scale, 2.2f * scale, 0.5f * scale,
             0.40f, 0.27f, 0.16f);

    for (dx = -2; dx <= 2; dx++) {
        for (dz = -2; dz <= 2; dz++) {
            for (dy = 0; dy <= 3; dy++) {
                float rx = (float)dx, rz = (float)dz;
                float ry = (float)dy - 1.5f;
                float d = sqrtf(rx * rx + ry * ry * 1.7f + rz * rz);
                float t;
                if (d > 2.4f || rnd01() < 0.20f) {
                    continue;
                }
                t = 0.85f + 0.30f * rnd01();
                push_box(x + rx * 0.85f * scale,
                         (2.3f + (float)dy * 0.8f) * scale,
                         z + rz * 0.85f * scale,
                         0.85f * scale, 0.8f * scale, 0.85f * scale,
                         0.98f * t, 0.62f * t, 0.76f * t);
            }
        }
    }
}

/* Pine tree rooted at (x, z); grass surface is at y = 0. */
static void push_pine(float x, float z, float scale)
{
    int i;

    push_box(x, 0.6f * scale, z,
             0.4f * scale, 1.2f * scale, 0.4f * scale,
             0.35f, 0.24f, 0.14f);

    for (i = 0; i < 4; i++) {
        float w = (2.6f - 0.6f * (float)i) * scale;
        float t = 0.85f + 0.15f * rnd01();
        push_box(x, (1.3f + 0.75f * (float)i) * scale, z,
                 w, 0.85f * scale, w,
                 0.16f * t, 0.42f * t, 0.22f * t);
    }
}

/* Five-story pagoda with a golden spire, standing on the grass. */
static void push_pagoda(void)
{
    int i;
    float y = 0.9f;

    /* Stone base platform. */
    push_box(0.0f, 0.45f, 0.0f, 5.2f, 0.9f, 5.2f,
             0.55f, 0.55f, 0.58f);

    for (i = 0; i < 5; i++) {
        float w = 3.4f - 0.4f * (float)i;  /* body width */
        float rw = w + 1.3f;               /* roof width */

        /* Red wall body with a light trim band at its base. */
        push_box(0.0f, y + 0.8f, 0.0f, w, 1.6f, w,
                 0.72f, 0.18f, 0.15f);
        push_box(0.0f, y + 0.15f, 0.0f, w + 0.15f, 0.3f, w + 0.15f,
                 0.90f, 0.85f, 0.75f);

        /* Dark overhanging roof slab. */
        push_box(0.0f, y + 1.75f, 0.0f, rw, 0.35f, rw,
                 0.20f, 0.22f, 0.30f);

        /* Warm glowing windows on the four walls (emissive voxels). */
        g_emit = 1.0f;
        push_box( w * 0.5f, y + 0.8f, 0.0f, 0.12f, 0.7f, 0.8f,
                  1.0f, 0.55f, 0.16f);
        push_box(-w * 0.5f, y + 0.8f, 0.0f, 0.12f, 0.7f, 0.8f,
                  1.0f, 0.55f, 0.16f);
        push_box(0.0f, y + 0.8f,  w * 0.5f, 0.8f, 0.7f, 0.12f,
                  1.0f, 0.55f, 0.16f);
        push_box(0.0f, y + 0.8f, -w * 0.5f, 0.8f, 0.7f, 0.12f,
                  1.0f, 0.55f, 0.16f);
        g_emit = 0.0f;

        y += 2.1f;
    }

    /* Golden spire. */
    push_box(0.0f, y + 0.5f, 0.0f, 0.3f, 1.6f, 0.3f,
             0.95f, 0.78f, 0.25f);
    push_box(0.0f, y + 1.5f, 0.0f, 0.7f, 0.5f, 0.7f,
             0.95f, 0.78f, 0.25f);
    push_box(0.0f, y + 2.0f, 0.0f, 0.25f, 0.6f, 0.25f,
             1.00f, 0.85f, 0.35f);
}

/* Builds the whole scene: floating island, pagoda garden, trees,
 * flowers and floating petals. Grass surface is at y = 0. */
static void build_scene(void)
{
    int i, j;

    g_vert_count = 0;

    /* Grass top: 15x15 slab grid, top surface at y = 0. */
    for (i = 0; i < 15; i++) {
        for (j = 0; j < 15; j++) {
            float t = 0.9f + 0.2f * rnd01();
            push_box((float)i - 7.0f, -0.3f, (float)j - 7.0f,
                     1.0f, 0.6f, 1.0f,
                     0.30f * t, 0.62f * t, 0.24f * t);
        }
    }

    /* Dirt/rock underside: shrinking layers tapering to a point. The
     * first layer is flush with the grass edge so its side reads as a
     * dirt cliff under the floating island. */
    {
        static const float layers[][2] = {
            { 15.0f, -1.2f }, { 13.4f, -2.4f }, { 11.8f, -3.6f },
            { 10.2f, -4.8f }, { 8.6f, -6.0f }, { 7.0f, -7.2f },
            { 5.4f, -8.4f }, { 3.8f, -9.6f }
        };
        for (i = 0; i < 8; i++) {
            float t = 0.85f + 0.3f * rnd01();
            push_box(0.0f, layers[i][1], 0.0f,
                     layers[i][0], 1.2f, layers[i][0],
                     0.42f * t, 0.30f * t, 0.20f * t);
        }
    }

    push_pagoda();

    /* Cherry-blossom and pine trees around the pagoda. */
    push_cherry(-5.0f,  4.5f, 1.0f);
    push_cherry( 5.2f, -4.8f, 0.9f);
    push_cherry(-4.8f, -5.2f, 0.8f);
    push_pine( 5.0f,  4.8f, 1.0f);
    push_pine( 0.5f,  6.2f, 0.8f);
    push_pine(-6.3f,  0.5f, 0.9f);

    /* Flowers scattered on the grass (pagoda base kept clear). */
    for (i = 0; i < 70; i++) {
        float fx = (rnd01() * 2.0f - 1.0f) * 6.5f;
        float fz = (rnd01() * 2.0f - 1.0f) * 6.5f;
        float r, g, b;
        if (fabsf(fx) < 3.2f && fabsf(fz) < 3.2f) {
            continue;
        }
        switch (i % 4) {
        case 0: r = 0.95f; g = 0.30f; b = 0.35f; break; /* red */
        case 1: r = 0.98f; g = 0.85f; b = 0.30f; break; /* yellow */
        case 2: r = 0.95f; g = 0.95f; b = 0.95f; break; /* white */
        default: r = 0.80f; g = 0.45f; b = 0.85f; break; /* violet */
        }
        push_box(fx, 0.12f, fz, 0.18f, 0.24f, 0.18f, r, g, b);
    }

    /* Floating petals drifting around the island. */
    for (i = 0; i < 45; i++) {
        float px = (rnd01() * 2.0f - 1.0f) * 9.0f;
        float py = 1.0f + rnd01() * 9.0f;
        float pz = (rnd01() * 2.0f - 1.0f) * 9.0f;
        float t = 0.85f + 0.3f * rnd01();
        push_box(px, py, pz, 0.14f, 0.10f, 0.14f,
                 0.98f * t, 0.72f * t, 0.80f * t);
    }

    /* Glowing lantern voxels at every point-light position. */
    g_emit = 1.0f;
    for (i = 0; i < NUM_LIGHTS; i++) {
        float lx, ly, lz;
        light_pos(i, &lx, &ly, &lz);
        push_box(lx, ly, lz, 0.16f, 0.16f, 0.16f,
                 1.0f, 0.58f, 0.18f);
    }
    g_emit = 0.0f;
}

static SDL_GPUShader *make_shader(SDL_GPUDevice *device,
                                  const unsigned char *code, size_t size,
                                  SDL_GPUShaderStage stage,
                                  const char *entrypoint,
                                  Uint32 num_storage_buffers)
{
    SDL_GPUShaderCreateInfo info;
    memset(&info, 0, sizeof(info));
    info.code_size = size;
    info.code = code;
    info.entrypoint = entrypoint;
    info.format = SDL_GPU_SHADERFORMAT_SPIRV;
    info.stage = stage;
    info.num_samplers = 0;
    info.num_storage_textures = 0;
    info.num_storage_buffers = num_storage_buffers;
    info.num_uniform_buffers = 0;
    info.props = 0;
    return SDL_CreateGPUShader(device, &info);
}

/* Orbit camera: eye position for yaw/pitch/distance around the
 * target (0, 4.5, 0), which sits midway up the pagoda. */
static void orbit_eye(float yaw, float pitch, float dist,
                      float *ex, float *ey, float *ez)
{
    *ex = dist * cosf(pitch) * sinf(yaw);
    *ey = 4.5f + dist * sinf(pitch);
    *ez = dist * cosf(pitch) * cosf(yaw);
}

int main(int argc, char *argv[])
{
    int exit_code = 1;

    /* Android's SDLActivity glue calls main(argc, argv); the desktop
     * entry point ignores both. */
    (void)argc;
    (void)argv;

    SDL_Window *window = NULL;
    SDL_GPUDevice *device = NULL;
    SDL_GPUShader *vs = NULL, *fs = NULL;
    SDL_GPUGraphicsPipeline *pipeline = NULL;
    SDL_GPUBuffer *vbo = NULL, *proj_buffer = NULL;
    SDL_GPUTransferBuffer *upload = NULL;
    SDL_GPUTexture *depth_tex = NULL;
    Uint32 depth_w = 0, depth_h = 0;

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }

    window = SDL_CreateWindow("SDL3 GPU demo - voxel pagoda garden",
                              SCREEN_W, SCREEN_H, 0);
    if (!window) {
        SDL_Log("SDL_CreateWindow failed: %s", SDL_GetError());
        goto cleanup;
    }

    /* Some mobile GPUs (e.g. Mali with Vulkan 1.0) lack depthClamp and
     * shaderClipDistance. The scene does not use either, so disable them
     * to keep device compatibility. */
    {
        SDL_PropertiesID props = SDL_CreateProperties();
        if (props) {
            SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN, true);
            SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_DEPTH_CLAMPING_BOOLEAN, false);
            SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_CLIP_DISTANCE_BOOLEAN, false);
            device = SDL_CreateGPUDeviceWithProperties(props);
            SDL_DestroyProperties(props);
        }
    }
    if (!device) {
        SDL_Log("SDL_CreateGPUDevice failed: %s", SDL_GetError());
        goto cleanup;
    }

    if (!SDL_ClaimWindowForGPUDevice(device, window)) {
        SDL_Log("SDL_ClaimWindowForGPUDevice failed: %s", SDL_GetError());
        goto cleanup;
    }

    /* ---- shaders ---- */

    vs = make_shader(device, shaders_vert_spv, shaders_vert_spv_len,
                     SDL_GPU_SHADERSTAGE_VERTEX, "main", 1);
    fs = make_shader(device, shaders_frag_spv, shaders_frag_spv_len,
                     SDL_GPU_SHADERSTAGE_FRAGMENT, "main", 0);
    if (!vs || !fs) {
        SDL_Log("SDL_CreateGPUShader failed: %s", SDL_GetError());
        goto cleanup;
    }

    /* ---- pipeline ---- */

    SDL_GPUGraphicsPipelineCreateInfo pi;
    memset(&pi, 0, sizeof(pi));
    pi.vertex_shader = vs;
    pi.fragment_shader = fs;
    pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;

    static const SDL_GPUVertexBufferDescription vbuf_desc = {
        .slot = 0,
        .pitch = (Uint32)sizeof(Vertex),
        .input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX,
        .instance_step_rate = 0
    };
    static const SDL_GPUVertexAttribute vattrs[] = {
        { .location = 0, .buffer_slot = 0,
          .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3,
          .offset = (Uint32)offsetof(Vertex, pos) },
        { .location = 1, .buffer_slot = 0,
          .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,
          .offset = (Uint32)offsetof(Vertex, color) },
        { .location = 2, .buffer_slot = 0,
          .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT,
          .offset = (Uint32)offsetof(Vertex, nidx) }
    };
    pi.vertex_input_state.vertex_buffer_descriptions = &vbuf_desc;
    pi.vertex_input_state.num_vertex_buffers = 1;
    pi.vertex_input_state.vertex_attributes = vattrs;
    pi.vertex_input_state.num_vertex_attributes = 3;

    pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pi.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
    /* Clipping mode (no depthClamp feature needed); required on devices
     * like Mali with Vulkan 1.0, and SDL's default elsewhere. */
    pi.rasterizer_state.enable_depth_clip = true;

    pi.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;

    pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS;
    pi.depth_stencil_state.enable_depth_test = true;
    pi.depth_stencil_state.enable_depth_write = true;

    /* The window's swapchain format may differ from RGBA8 (e.g. BGRA8 on
     * some backends), so the pipeline must target exactly that format. */
    SDL_GPUColorTargetDescription color_desc;
    memset(&color_desc, 0, sizeof(color_desc));
    color_desc.format = SDL_GetGPUSwapchainTextureFormat(device, window);
    color_desc.blend_state.enable_blend = false;
    pi.target_info.color_target_descriptions = &color_desc;
    pi.target_info.num_color_targets = 1;
    pi.target_info.depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
    pi.target_info.has_depth_stencil_target = true;

    pipeline = SDL_CreateGPUGraphicsPipeline(device, &pi);
    if (!pipeline) {
        SDL_Log("SDL_CreateGPUGraphicsPipeline failed: %s", SDL_GetError());
        goto cleanup;
    }

    /* ---- geometry: camera matrices + vertex data ---- */

    Mat4 proj, view, view_proj;
    float last_aspect = 0.0f; /* 0 = projection matrix not uploaded yet */
    float cam_yaw = 0.65f, cam_pitch = 0.18f, cam_dist = 22.0f;
    int dragging = 0;
    float last_mx = 0.0f, last_my = 0.0f;
    int cam_dirty = 1; /* view-projection must be uploaded once at start */

    build_scene();
    fill_lights();
    if (g_vert_count == 0) {
        SDL_Log("Scene geometry is empty");
        goto cleanup;
    }

    const Uint32 vert_bytes = (Uint32)(g_vert_count * sizeof(Vertex));

    SDL_GPUBufferCreateInfo binfo;
    memset(&binfo, 0, sizeof(binfo));
    binfo.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    binfo.size = vert_bytes;
    vbo = SDL_CreateGPUBuffer(device, &binfo);
    if (!vbo) {
        SDL_Log("SDL_CreateGPUBuffer failed: %s", SDL_GetError());
        goto cleanup;
    }

    binfo.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
    binfo.size = (Uint32)sizeof(Uniforms);
    proj_buffer = SDL_CreateGPUBuffer(device, &binfo);
    if (!proj_buffer) {
        SDL_Log("SDL_CreateGPUBuffer failed: %s", SDL_GetError());
        goto cleanup;
    }

    /* ---- upload vertex data through a transfer buffer ----
     * The buffer keeps a Uniforms slot after the vertices; the render loop
     * reuses it to push the lighting uniforms + view-projection matrix
     * whenever the camera or the aspect ratio changes. */

    SDL_GPUTransferBufferCreateInfo tinfo;
    memset(&tinfo, 0, sizeof(tinfo));
    tinfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tinfo.size = vert_bytes + (Uint32)sizeof(Uniforms);
    upload = SDL_CreateGPUTransferBuffer(device, &tinfo);
    if (!upload) {
        SDL_Log("SDL_CreateGPUTransferBuffer failed: %s", SDL_GetError());
        goto cleanup;
    }

    {
        SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device);
        SDL_GPUCopyPass *cp;
        void *mem;

        if (!cmd) {
            SDL_Log("SDL_AcquireGPUCommandBuffer failed: %s", SDL_GetError());
            goto cleanup;
        }

        cp = SDL_BeginGPUCopyPass(cmd);
        mem = SDL_MapGPUTransferBuffer(device, upload, false);
        if (!mem) {
            SDL_Log("SDL_MapGPUTransferBuffer failed: %s", SDL_GetError());
            SDL_CancelGPUCommandBuffer(cmd);
            goto cleanup;
        }
        memcpy(mem, g_verts, vert_bytes);
        SDL_UnmapGPUTransferBuffer(device, upload);

        SDL_GPUTransferBufferLocation src = { upload, 0 };
        SDL_GPUBufferRegion dst = { vbo, 0, vert_bytes };
        SDL_UploadToGPUBuffer(cp, &src, &dst, false);
        SDL_EndGPUCopyPass(cp);

        if (!SDL_SubmitGPUCommandBuffer(cmd)) {
            SDL_Log("SDL_SubmitGPUCommandBuffer failed: %s", SDL_GetError());
            goto cleanup;
        }
    }

    /* ---- depth target (recreated whenever the drawable size changes) ---- */

    SDL_GPUTextureCreateInfo depth_info;
    memset(&depth_info, 0, sizeof(depth_info));
    depth_info.type = SDL_GPU_TEXTURETYPE_2D;
    depth_info.format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
    depth_info.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
    depth_info.layer_count_or_depth = 1;
    depth_info.num_levels = 1;
    depth_info.sample_count = SDL_GPU_SAMPLECOUNT_1;

    /* ---- main loop: render the scene to the window swapchain ---- */

    while (1) {
        SDL_Event event;
        SDL_GPUCommandBuffer *cmd;
        SDL_GPUTexture *swapchain_tex = NULL;
        SDL_GPUColorTargetInfo ct;
        SDL_GPUDepthStencilTargetInfo dt;
        SDL_GPURenderPass *pass;
        SDL_GPUTransferBufferLocation msrc;
        SDL_GPUBufferRegion mdst;
        SDL_GPUCopyPass *cp;
        Uint32 swap_w = 0, swap_h = 0;
        float aspect;
        int quit = 0;

        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) {
                quit = 1;
            } else if (event.type == SDL_EVENT_KEY_DOWN &&
                       event.key.scancode == SDL_SCANCODE_ESCAPE) {
                quit = 1;
            } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                       event.button.button == SDL_BUTTON_LEFT) {
                dragging = 1;
                last_mx = event.button.x;
                last_my = event.button.y;
            } else if (event.type == SDL_EVENT_MOUSE_BUTTON_UP &&
                       event.button.button == SDL_BUTTON_LEFT) {
                dragging = 0;
            } else if (event.type == SDL_EVENT_MOUSE_MOTION && dragging) {
                cam_yaw -= (event.motion.x - last_mx) * 0.005f;
                cam_pitch += (event.motion.y - last_my) * 0.005f;
                if (cam_pitch < 0.05f) {
                    cam_pitch = 0.05f;
                }
                if (cam_pitch > 1.40f) {
                    cam_pitch = 1.40f;
                }
                last_mx = event.motion.x;
                last_my = event.motion.y;
                cam_dirty = 1;
            } else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                cam_dist *= (event.wheel.y > 0.0f) ? 0.9f : 1.1f;
                if (cam_dist < 8.0f) {
                    cam_dist = 8.0f;
                }
                if (cam_dist > 45.0f) {
                    cam_dist = 45.0f;
                }
                cam_dirty = 1;
            }
        }
        if (quit) {
            break;
        }

        cmd = SDL_AcquireGPUCommandBuffer(device);
        if (!cmd) {
            SDL_Log("SDL_AcquireGPUCommandBuffer failed: %s", SDL_GetError());
            goto cleanup;
        }

        if (!SDL_WaitAndAcquireGPUSwapchainTexture(
                cmd, window, &swapchain_tex, &swap_w, &swap_h)) {
            SDL_Log("SDL_WaitAndAcquireGPUSwapchainTexture failed: %s", SDL_GetError());
            SDL_CancelGPUCommandBuffer(cmd);
            goto cleanup;
        }

        /* Recreate the depth target if the drawable size changed. */
        if (!depth_tex || depth_w != swap_w || depth_h != swap_h) {
            SDL_GPUTexture *new_depth;
            depth_info.width = swap_w;
            depth_info.height = swap_h;
            new_depth = SDL_CreateGPUTexture(device, &depth_info);
            if (!new_depth) {
                SDL_Log("SDL_CreateGPUTexture failed: %s", SDL_GetError());
                SDL_CancelGPUCommandBuffer(cmd);
                goto cleanup;
            }
            if (depth_tex) {
                SDL_ReleaseGPUTexture(device, depth_tex);
            }
            depth_tex = new_depth;
            depth_w = swap_w;
            depth_h = swap_h;
        }

        /* Re-upload view-projection when the camera or aspect changed. */
        aspect = (float)swap_w / (float)swap_h;
        if (cam_dirty || aspect != last_aspect) {
            float ex, ey, ez;
            void *mem;

            orbit_eye(cam_yaw, cam_pitch, cam_dist, &ex, &ey, &ez);
            mat_look_at(&view, ex, ey, ez, 0.0f, 4.5f, 0.0f,
                        0.0f, 1.0f, 0.0f);
            mat_perspective(&proj, 55.0f * SDL_PI_F / 180.0f, aspect,
                            0.5f, 120.0f);
            mat_multiply(&view_proj, &proj, &view);
            memcpy(g_uniforms.projection, view_proj.m, sizeof(view_proj.m));

            mem = SDL_MapGPUTransferBuffer(device, upload, false);
            if (!mem) {
                SDL_Log("SDL_MapGPUTransferBuffer failed: %s", SDL_GetError());
                SDL_CancelGPUCommandBuffer(cmd);
                goto cleanup;
            }
            memcpy((char *)mem + vert_bytes, &g_uniforms, sizeof(Uniforms));
            SDL_UnmapGPUTransferBuffer(device, upload);

            cp = SDL_BeginGPUCopyPass(cmd);
            msrc.transfer_buffer = upload;
            msrc.offset = vert_bytes;
            mdst.buffer = proj_buffer;
            mdst.offset = 0;
            mdst.size = (Uint32)sizeof(Uniforms);
            SDL_UploadToGPUBuffer(cp, &msrc, &mdst, false);
            SDL_EndGPUCopyPass(cp);

            last_aspect = aspect;
            cam_dirty = 0;
        }

        memset(&ct, 0, sizeof(ct));
        ct.texture = swapchain_tex;
        ct.load_op = SDL_GPU_LOADOP_CLEAR;
        ct.store_op = SDL_GPU_STOREOP_STORE;
        ct.clear_color = (SDL_FColor){ 0.14f, 0.10f, 0.16f, 1.0f };

        memset(&dt, 0, sizeof(dt));
        dt.texture = depth_tex;
        dt.clear_depth = 1.0f;
        dt.load_op = SDL_GPU_LOADOP_CLEAR;
        dt.store_op = SDL_GPU_STOREOP_DONT_CARE;
        dt.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
        dt.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;

        pass = SDL_BeginGPURenderPass(cmd, &ct, 1, &dt);
        if (!pass) {
            SDL_Log("SDL_BeginGPURenderPass failed: %s", SDL_GetError());
            SDL_CancelGPUCommandBuffer(cmd);
            goto cleanup;
        }

        {
            SDL_GPUViewport vp = {
                .x = 0.0f, .y = 0.0f,
                .w = (float)swap_w, .h = (float)swap_h,
                .min_depth = 0.0f, .max_depth = 1.0f
            };
            SDL_GPUBufferBinding vb = { vbo, 0 };
            SDL_GPUBuffer *storage_bindings[] = { proj_buffer };

            SDL_SetGPUViewport(pass, &vp);
            SDL_BindGPUGraphicsPipeline(pass, pipeline);
            SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
            SDL_BindGPUVertexStorageBuffers(pass, 0, storage_bindings, 1);
            SDL_DrawGPUPrimitives(pass, (Uint32)g_vert_count, 3, 0, 0);
        }
        SDL_EndGPURenderPass(pass);

        if (!SDL_SubmitGPUCommandBuffer(cmd)) {
            SDL_Log("SDL_SubmitGPUCommandBuffer failed: %s", SDL_GetError());
            goto cleanup;
        }
    }

    exit_code = 0;

cleanup:
    if (device) {
        if (upload) SDL_ReleaseGPUTransferBuffer(device, upload);
        if (depth_tex) SDL_ReleaseGPUTexture(device, depth_tex);
        if (proj_buffer) SDL_ReleaseGPUBuffer(device, proj_buffer);
        if (vbo) SDL_ReleaseGPUBuffer(device, vbo);
        if (pipeline) SDL_ReleaseGPUGraphicsPipeline(device, pipeline);
        if (fs) SDL_ReleaseGPUShader(device, fs);
        if (vs) SDL_ReleaseGPUShader(device, vs);
        SDL_DestroyGPUDevice(device);
    }
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    return exit_code;
}