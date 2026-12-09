/*
 * sdl3_gpu_demo.c
 *
 * Demo scene: a voxel tree (trunk + canopy) standing on a 3D platform,
 * rendered with real perspective projection and depth testing via the
 * SDL_gpu API (SDL 3.x, SPIR-V shaders).
 *
 * Build:  make            (requires glslc from the glslang-tools package)
 * Run:    ./sdl3_gpu_demo
 *
 * The program is a normal windowed application: it opens a window and
 * renders the scene in an event loop (resize-aware, ESC or window close
 * to quit). Headless screenshotting is intentionally NOT part of the
 * program; capture the window with an external tool instead, e.g. under
 * xvfb-run use `xwd -root` (x11-apps) plus an image converter.
 *
 * The SPIR-V shader code (shaders/vert.spv, shaders/frag.spv) is embedded
 * into the executable at compile time via generated .inc headers, so no
 * files need to be on disk at runtime besides the binary itself.
 */

#include <SDL3/SDL.h>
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
 *   offset 12 : float  pad   (keeps the color attribute 16-byte aligned)
 *   offset 16 : float4 color (r, g, b, a)
 *
 * Matches the vertex shader inputs (in_pos at location 0, in_color at 1).
 */
typedef struct
{
    float pos[3];
    float pad;
    float color[4];
} Vertex;

/* Column-major 4x4 matrix, stored as m[column * 4 + row]. */
typedef struct
{
    float m[16];
} Mat4;

#define MAX_VERTS 8192

static Vertex g_verts[MAX_VERTS];
static size_t g_vert_count;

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

static void push_vertex(float x, float y, float z,
                        float r, float g, float b)
{
    if (g_vert_count >= MAX_VERTS) {
        return; /* scene is sized to fit; bail out safely if it isn't */
    }
    Vertex *v = &g_verts[g_vert_count++];
    v->pos[0] = x;
    v->pos[1] = y;
    v->pos[2] = z;
    v->pad = 0.0f;
    v->color[0] = r;
    v->color[1] = g;
    v->color[2] = b;
    v->color[3] = 1.0f;
}

/* One quad (a-b-c, a-c-d) with a per-face brightness baked into the color. */
static void push_quad(float ax, float ay, float az,
                      float bx, float by, float bz,
                      float cx, float cy, float cz,
                      float dx, float dy, float dz,
                      float r, float g, float b, float shade)
{
    r *= shade; g *= shade; b *= shade;
    push_vertex(ax, ay, az, r, g, b);
    push_vertex(bx, by, bz, r, g, b);
    push_vertex(cx, cy, cz, r, g, b);
    push_vertex(ax, ay, az, r, g, b);
    push_vertex(cx, cy, cz, r, g, b);
    push_vertex(dx, dy, dz, r, g, b);
}

/* Axis-aligned box centered at (cx, cy, cz) with full size (sx, sy, sz).
 * Per-face shading baked into vertex colors gives the voxels depth without
 * needing any lighting code. */
static void push_box(float cx, float cy, float cz,
                     float sx, float sy, float sz,
                     float r, float g, float b)
{
    const float x0 = cx - sx * 0.5f, x1 = cx + sx * 0.5f;
    const float y0 = cy - sy * 0.5f, y1 = cy + sy * 0.5f;
    const float z0 = cz - sz * 0.5f, z1 = cz + sz * 0.5f;

    /* Top (+y, brightest) and bottom (-y, darkest). */
    push_quad(x0, y1, z0, x0, y1, z1, x1, y1, z1, x1, y1, z0, r, g, b, 1.00f);
    push_quad(x0, y0, z0, x1, y0, z0, x1, y0, z1, x0, y0, z1, r, g, b, 0.45f);
    /* Sides: fake sun from +x/+z, so +x and +z faces are brighter. */
    push_quad(x1, y0, z0, x1, y1, z0, x1, y1, z1, x1, y0, z1, r, g, b, 0.80f);
    push_quad(x0, y0, z0, x0, y0, z1, x0, y1, z1, x0, y1, z0, r, g, b, 0.60f);
    push_quad(x0, y0, z1, x1, y0, z1, x1, y1, z1, x0, y1, z1, r, g, b, 0.90f);
    push_quad(x0, y0, z0, x0, y1, z0, x1, y1, z0, x1, y0, z0, r, g, b, 0.55f);
}

/* Builds the whole scene: checkerboard platform slab, trunk, canopy. */
static void build_scene(void)
{
    int i;

    g_vert_count = 0;

    /* Platform: 8x8 checkerboard of 1x1x0.5 slabs, top surface at y = 0. */
    for (i = 0; i < 8; i++) {
        int j;
        for (j = 0; j < 8; j++) {
            float base = ((i + j) & 1) ? 0.46f : 0.60f;
            push_box((float)i - 3.5f, -0.25f, (float)j - 3.5f,
                     1.0f, 0.5f, 1.0f, base, base, base * 1.06f);
        }
    }

    /* Trunk: three 0.9-unit cubes stacked on the platform (y = 0 .. 2.7). */
    for (i = 0; i < 3; i++) {
        push_box(0.0f, 0.45f + (float)i * 0.9f, 0.0f,
                 0.9f, 0.9f, 0.9f, 0.44f, 0.29f, 0.15f);
    }

    /* Canopy: leafy blob of 0.9-unit cubes around the trunk top
     * (y = 2.7 .. 6.3): plus-shaped layers, a full 3x3 middle layer,
     * plus-shaped upper layer and a single top cube. */
    static const float canopy[][3] = {
        {  0.0f, 3.15f,  0.0f },
        {  0.9f, 3.15f,  0.0f },
        { -0.9f, 3.15f,  0.0f },
        {  0.0f, 3.15f,  0.9f },
        {  0.0f, 3.15f, -0.9f },
        { -0.9f, 4.05f, -0.9f },
        {  0.0f, 4.05f, -0.9f },
        {  0.9f, 4.05f, -0.9f },
        { -0.9f, 4.05f,  0.0f },
        {  0.0f, 4.05f,  0.0f },
        {  0.9f, 4.05f,  0.0f },
        { -0.9f, 4.05f,  0.9f },
        {  0.0f, 4.05f,  0.9f },
        {  0.9f, 4.05f,  0.9f },
        {  0.0f, 4.95f,  0.0f },
        {  0.9f, 4.95f,  0.0f },
        { -0.9f, 4.95f,  0.0f },
        {  0.0f, 4.95f,  0.9f },
        {  0.0f, 4.95f, -0.9f },
        {  0.0f, 5.85f,  0.0f }
    };
    const int canopy_count = (int)(sizeof(canopy) / sizeof(canopy[0]));
    for (i = 0; i < canopy_count; i++) {
        /* Deterministic per-cube tint variation for a leafy look. */
        float tint = 0.85f + 0.075f * (float)((i * 7) % 3);
        push_box(canopy[i][0], canopy[i][1], canopy[i][2],
                 0.9f, 0.9f, 0.9f,
                 0.20f * tint, 0.52f * tint, 0.18f * tint);
    }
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

int main(void)
{
    int exit_code = 1;

    SDL_Window *window = NULL;
    SDL_GPUDevice *device = NULL;
    SDL_GPUShader *vs = NULL, *fs = NULL;
    SDL_GPUGraphicsPipeline *pipeline = NULL;
    SDL_GPUBuffer *vbo = NULL, *proj_buffer = NULL;
    SDL_GPUTransferBuffer *upload = NULL;
    SDL_GPUTexture *depth_tex = NULL;
    Uint32 depth_w = 0, depth_h = 0;

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    window = SDL_CreateWindow("SDL3 GPU demo - voxel tree on platform",
                              SCREEN_W, SCREEN_H, 0);
    if (!window) {
        fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        goto cleanup;
    }

    device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, NULL);
    if (!device) {
        fprintf(stderr, "SDL_CreateGPUDevice failed: %s\n", SDL_GetError());
        goto cleanup;
    }

    if (!SDL_ClaimWindowForGPUDevice(device, window)) {
        fprintf(stderr, "SDL_ClaimWindowForGPUDevice failed: %s\n",
                SDL_GetError());
        goto cleanup;
    }

    /* ---- shaders ---- */

    vs = make_shader(device, shaders_vert_spv, shaders_vert_spv_len,
                     SDL_GPU_SHADERSTAGE_VERTEX, "main", 1);
    fs = make_shader(device, shaders_frag_spv, shaders_frag_spv_len,
                     SDL_GPU_SHADERSTAGE_FRAGMENT, "main", 0);
    if (!vs || !fs) {
        fprintf(stderr, "SDL_CreateGPUShader failed: %s\n", SDL_GetError());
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
          .offset = (Uint32)offsetof(Vertex, color) }
    };
    pi.vertex_input_state.vertex_buffer_descriptions = &vbuf_desc;
    pi.vertex_input_state.num_vertex_buffers = 1;
    pi.vertex_input_state.vertex_attributes = vattrs;
    pi.vertex_input_state.num_vertex_attributes = 2;

    pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pi.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;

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
        fprintf(stderr, "SDL_CreateGPUGraphicsPipeline failed: %s\n",
                SDL_GetError());
        goto cleanup;
    }

    /* ---- geometry: camera matrices + vertex data ---- */

    Mat4 proj, view, view_proj;
    float last_aspect = 0.0f; /* 0 = projection matrix not uploaded yet */

    mat_look_at(&view, 8.0f, 5.0f, 8.0f, 0.0f, 2.4f, 0.0f, 0.0f, 1.0f, 0.0f);

    build_scene();
    if (g_vert_count == 0) {
        fprintf(stderr, "Scene geometry is empty\n");
        goto cleanup;
    }

    const Uint32 vert_bytes = (Uint32)(g_vert_count * sizeof(Vertex));

    SDL_GPUBufferCreateInfo binfo;
    memset(&binfo, 0, sizeof(binfo));
    binfo.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    binfo.size = vert_bytes;
    vbo = SDL_CreateGPUBuffer(device, &binfo);
    if (!vbo) {
        fprintf(stderr, "SDL_CreateGPUBuffer failed: %s\n", SDL_GetError());
        goto cleanup;
    }

    binfo.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
    binfo.size = (Uint32)sizeof(Mat4);
    proj_buffer = SDL_CreateGPUBuffer(device, &binfo);
    if (!proj_buffer) {
        fprintf(stderr, "SDL_CreateGPUBuffer failed: %s\n", SDL_GetError());
        goto cleanup;
    }

    /* ---- upload vertex data through a transfer buffer ----
     * The buffer keeps a Mat4 slot after the vertices; the render loop
     * reuses it to push the projection matrix whenever the aspect changes. */

    SDL_GPUTransferBufferCreateInfo tinfo;
    memset(&tinfo, 0, sizeof(tinfo));
    tinfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tinfo.size = vert_bytes + (Uint32)sizeof(Mat4);
    upload = SDL_CreateGPUTransferBuffer(device, &tinfo);
    if (!upload) {
        fprintf(stderr, "SDL_CreateGPUTransferBuffer failed: %s\n",
                SDL_GetError());
        goto cleanup;
    }

    {
        SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device);
        SDL_GPUCopyPass *cp;
        void *mem;

        if (!cmd) {
            fprintf(stderr, "SDL_AcquireGPUCommandBuffer failed: %s\n",
                    SDL_GetError());
            goto cleanup;
        }

        cp = SDL_BeginGPUCopyPass(cmd);
        mem = SDL_MapGPUTransferBuffer(device, upload, false);
        if (!mem) {
            fprintf(stderr, "SDL_MapGPUTransferBuffer failed: %s\n",
                    SDL_GetError());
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
            fprintf(stderr, "SDL_SubmitGPUCommandBuffer failed: %s\n",
                    SDL_GetError());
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
            }
        }
        if (quit) {
            break;
        }

        cmd = SDL_AcquireGPUCommandBuffer(device);
        if (!cmd) {
            fprintf(stderr, "SDL_AcquireGPUCommandBuffer failed: %s\n",
                    SDL_GetError());
            goto cleanup;
        }

        if (!SDL_WaitAndAcquireGPUSwapchainTexture(
                cmd, window, &swapchain_tex, &swap_w, &swap_h)) {
            fprintf(stderr,
                    "SDL_WaitAndAcquireGPUSwapchainTexture failed: %s\n",
                    SDL_GetError());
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
                fprintf(stderr, "SDL_CreateGPUTexture failed: %s\n",
                        SDL_GetError());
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

        /* Re-upload the projection matrix when the aspect ratio changes. */
        aspect = (float)swap_w / (float)swap_h;
        if (aspect != last_aspect) {
            void *mem;
            mat_perspective(&proj, 55.0f * SDL_PI_F / 180.0f, aspect,
                            0.5f, 60.0f);
            mat_multiply(&view_proj, &proj, &view);

            mem = SDL_MapGPUTransferBuffer(device, upload, false);
            if (!mem) {
                fprintf(stderr, "SDL_MapGPUTransferBuffer failed: %s\n",
                        SDL_GetError());
                SDL_CancelGPUCommandBuffer(cmd);
                goto cleanup;
            }
            memcpy((char *)mem + vert_bytes, &view_proj, sizeof(Mat4));
            SDL_UnmapGPUTransferBuffer(device, upload);

            cp = SDL_BeginGPUCopyPass(cmd);
            msrc.transfer_buffer = upload;
            msrc.offset = vert_bytes;
            mdst.buffer = proj_buffer;
            mdst.offset = 0;
            mdst.size = (Uint32)sizeof(Mat4);
            SDL_UploadToGPUBuffer(cp, &msrc, &mdst, false);
            SDL_EndGPUCopyPass(cp);

            last_aspect = aspect;
        }

        memset(&ct, 0, sizeof(ct));
        ct.texture = swapchain_tex;
        ct.load_op = SDL_GPU_LOADOP_CLEAR;
        ct.store_op = SDL_GPU_STOREOP_STORE;
        ct.clear_color = (SDL_FColor){ 0.09f, 0.13f, 0.20f, 1.0f };

        memset(&dt, 0, sizeof(dt));
        dt.texture = depth_tex;
        dt.clear_depth = 1.0f;
        dt.load_op = SDL_GPU_LOADOP_CLEAR;
        dt.store_op = SDL_GPU_STOREOP_DONT_CARE;
        dt.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
        dt.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;

        pass = SDL_BeginGPURenderPass(cmd, &ct, 1, &dt);
        if (!pass) {
            fprintf(stderr, "SDL_BeginGPURenderPass failed: %s\n",
                    SDL_GetError());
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
            fprintf(stderr, "SDL_SubmitGPUCommandBuffer failed: %s\n",
                    SDL_GetError());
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