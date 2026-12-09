# SDL3 GPU Voxel Tree Demo

A demonstration of rendering a voxel tree (trunk + canopy) on a platform using SDL3 GPU API with SPIR-V shaders.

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

4. **Fixed Tree Rendering**: 
   - Removed the code that was setting `tree_count = 0` to skip tree rendering
   - Implemented proper upload of tree geometry to GPU buffers
   - Added code to render both platform and voxel tree in the main loop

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

The application opens a normal window and renders a voxel tree (trunk +
canopy) standing on a 3D checkerboard platform, with real perspective
projection, depth testing and per-face shading. Resize the window to see
the projection adapt; press ESC or close the window to quit.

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
  passed to the shader through a storage buffer
- Renders using SDL3 GPU API with proper pipeline setup, depth testing and
  a resize-aware windowed event loop