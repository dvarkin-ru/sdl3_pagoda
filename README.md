# SDL3 GPU Voxel Pagoda Garden Demo

A demonstration of rendering a voxel pagoda garden on a floating island
using SDL3 GPU API with SPIR-V shaders.

## The scene

- A floating island: 15x15 grass top slab with a stepped dirt/rock
  underside that tapers to a point
- A five-story pagoda with red walls, dark overhanging roofs and a
  golden spire
- Three cherry-blossom trees and three pine trees
- Flowers scattered across the grass and petals drifting in the air
- A pink sky background color

The scene is built from real 3D world-coordinate geometry (no 2D
sprites), rendered with a perspective projection, depth testing and
per-face brightness baked into vertex colors.

## Fixes Made

This version addresses the following issues:

1. **Segmentation Fault Fix**: Implemented proper error checking for all SDL calls and fixed the environment handling that was causing crashes in Wayland environments.

2. **Removed Debug Prints**: All printf debug statements were removed from the code.

3. **Proper Error Handling**: Added comprehensive error checking for:
   - SDL initialization
   - Window creation
   - GPU device creation
   - Buffer creation
   - Shader creation
   - Pipeline creation
   - Frame submission

4. **Fixed scene rendering**:
   - The floating island, pagoda, trees, flowers and petals are all
     generated in world coordinates and uploaded to GPU buffers in one
     deterministic pass

5. **Environment Compatibility**:
   - Removed problematic `SDL_setenv` calls that were not supported in the SDL3 version
   - Improved fallback handling for graphics contexts

## Building

```bash
make
```

This requires:
- SDL3 development libraries
- glslc from the glslang-tools package for SPIR-V compilation

## Running

```bash
./sdl3_gpu_demo
```

The application opens a normal window and renders the voxel pagoda
garden on its floating island, with real perspective projection, depth
testing and per-face shading. Resize the window to see the projection
adapt.

## Controls

- **Left mouse drag** — orbit the camera around the island
  (pitch is clamped so you cannot flip under the island)
- **Mouse wheel** — zoom in / out
- **ESC / close window** — quit

## Headless verification (optional, external)

The program itself is windowed-only and has no screenshot mode. To verify
it headlessly (e.g. in CI), run it under `xvfb-run` and capture the window
with the external helper in `tools/`:

```bash
make
gcc -Wall -Wextra tools/capture_x11.c -lX11 -o tools/capture_x11
xvfb-run -a -s "-screen 0 1920x1080x24" bash -c '
  env SDL_VIDEO_DRIVER=x11 ./sdl3_gpu_demo & APP=$!
  sleep 4
  tools/capture_x11 "SDL3 GPU demo" frame.ppm
  kill $APP'
```

Then convert `frame.ppm` to PNG with any image tool (e.g. ImageMagick or
Pillow).

## Architecture

- Uses SPIR-V shaders compiled from GLSL vertex and fragment shaders,
  embedded into the binary via generated `.inc` headers
- Real 3D world-coordinate geometry with view + perspective projection
  passed to the shader through a storage buffer; the matrix is
  re-uploaded only when the camera or aspect ratio changes
- Orbit camera (yaw/pitch/distance) with drag and wheel input
- Renders using SDL3 GPU API with proper pipeline setup, depth testing and
  a resize-aware windowed event loop