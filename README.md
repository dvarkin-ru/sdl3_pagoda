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

## Lighting

The scene is lit at night by a shader-based light rig:

- **Per-vertex normals** — each box face carries its axis normal index in
  the vertex `nidx` field (location 2); the vertex shader does the
  lighting, so no baked per-face shades are needed.
- **Uniform buffer** (`set=0 binding=0`) holds the projection matrix plus
  the light rig: cool ambient term, a pale moonlight directional term
  (Lambert), and 16 warm point lights with smooth squared falloff —
  twelve hang under the three lower pagoda roofs, four are garden lamps.
- **Emissive voxels** — the color alpha channel stores an emissive
  strength; lanterns and windows are pushed with alpha 1 and glow on top
  of the lit color.
- The night sky is a dark plum clear color.

## Android build

The `android/` directory holds a Gradle project (based on the SDL3
`android-project` template) that builds an APK for arm64 devices:

- `app/jni/CMakeLists.txt` builds SDL3 from source as a subdirectory and
  links the game library (`libmain.so` from `main.c`) against it
- the SDL3 source tree path is passed through the `SDL3_DIR` environment
  variable
- SPIR-V shaders are already embedded in `shaders/*.inc`, so no shader
  compiler is needed on Android; `SDL_GPU` uses the Vulkan backend there

Requirements: JDK 17, Android SDK with NDK r27 (`27.2.12479018`), and the
SDL3 source tree. Then:

```bash
export ANDROID_HOME=~/Android/sdk
export SDL3_DIR=~/Android/sdl3-src
cd android
./gradlew assembleDebug
```

The APK lands in `android/app/build/outputs/apk/debug/app-debug.apk`.
Install it with `adb install -r app-debug.apk`; copying the file to the
tablet and opening it from a file manager is unreliable (a truncated copy
makes EMUI report "app package is invalid or corrupted").
Touch drag orbits the camera (Android delivers touch as mouse events);
wheel zoom has no touch equivalent yet.

Mobile GPU compatibility: some devices (e.g. Mali with Vulkan 1.0) do not
implement the `depthClamp` and `shaderClipDistance` Vulkan features, and
SDL's Vulkan backend rejects such devices by default. The app therefore
creates its device with `SDL_CreateGPUDeviceWithProperties`, turning those
two features off (the scene does not use them), and sets
`rasterizer_state.enable_depth_clip = true`, which is the clipping mode
that needs no depth-clamp support and matches SDL's default elsewhere.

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

### Wayland alternative (analysis)

A pure-Wayland replacement for the xvfb + X11 capture route is possible,
but every option needs extra software that is not guaranteed to be present:

- **grim + headless wlroots compositor** (the standard CI approach):
  install `grim` and `sway` (or `cage`), run the demo under
  `WLR_BACKENDS=headless sway` with `SDL_VIDEO_DRIVER=wayland`, then
  `grim out.png`. Pros: direct PNG output, no X11 at all. Cons: two extra
  packages, and the wlroots backends need a software renderer
  (llvmpipe) in headless environments.
- **GNOME Shell D-Bus screenshot** (`org.gnome.Shell.Screenshot`): works
  only inside an active GNOME session and is commonly blocked by policy
  (on this machine it returns `AccessDenied`), so it is not automation-safe.
- **xdg-desktop-portal Screenshot**: interactive by design (user
  confirmation), unsuitable for headless verification.
- **weston headless + screencopy**: viable, but also requires installing
  weston.

Conclusion: keep the xvfb + `tools/capture_x11` recipe as the default —
it works everywhere X11/xvfb is available and needs no extra compositors.
Adopt the `grim` + headless `sway` route only if the project ever moves
to a Wayland-only CI image.

## Architecture

- Uses SPIR-V shaders compiled from GLSL vertex and fragment shaders,
  embedded into the binary via generated `.inc` headers
- Real 3D world-coordinate geometry with view + perspective projection
  passed to the shader through a storage buffer; the matrix is
  re-uploaded only when the camera or aspect ratio changes
- Orbit camera (yaw/pitch/distance) with drag and wheel input
- Renders using SDL3 GPU API with proper pipeline setup, depth testing and
  a resize-aware windowed event loop