# DuskGPU

DuskGPU is a C++20 rendering library built on SDL3's GPU API. It provides a
small rendering layer for 2D applications, including textures, sprites,
rectangles, text, offscreen targets, color and bloom effects, and FFmpeg-backed
video playback. The repository also includes two SDL demos.

## Features

- SDL3 GPU rendering with a Vulkan-capable backend
- Texture and sprite drawing, including opacity, rotation, and additive effects
- Filled and outlined rectangles, text, and glyph atlases
- Offscreen render targets, grayscale, HSV adjustment, and bloom
- Optional video playback with FFmpeg decoding and SDL audio output

## Requirements

- CMake 3.20 or newer and a C++20 compiler
- SDL3, SDL3_image, and SDL3_ttf development packages
- FFmpeg development packages for `libavformat`, `libavcodec`, `libavutil`,
  `libswscale`, and `libswresample`, discoverable through `pkg-config`
- A working SDL3 GPU backend (Vulkan support is recommended)
- `glslc` on `PATH` to compile GLSL shaders when they are new or have changed

On Debian or Ubuntu, the FFmpeg packages are `libavformat-dev
libavcodec-dev libavutil-dev libswscale-dev libswresample-dev`. Install SDL3
and its image and TTF extensions using packages available for your platform.

## Build and run

```sh
cmake -S . -B build
cmake --build build
./build/showcase
```

To run the lighting demo instead:

```sh
./build/light_demo
```

The showcase accepts an optional video file path. Its default is
`assets/video.mp4`:

```sh
./build/showcase /path/to/video.mp4
```

Run the demos from the repository root so they can find the `shaders/` and
`assets/` directories. Shader SPIR-V files are generated beside the GLSL
sources the first time they are needed. Press **Esc** or close the window to
exit.

The development font is AvQest. See [assets/README-FONT.md](assets/README-FONT.md)
for its download source and instructions for placing the font file in `assets/`.

## Use as a CMake dependency

Add this repository as a subdirectory and link the library target:

```cmake
add_subdirectory(path/to/duskgpu EXCLUDE_FROM_ALL)
target_link_libraries(my_app PRIVATE DuskGPU::DuskGPU)
```

Then include the public umbrella header:

```cpp
#include <duskgpu/duskgpu.hpp>
```

`GraphicsContext` owns the SDL window, GPU device, and renderer. Create it
before GPU resources, and destroy dependent resources before the context.
Rendering happens inside an active target pass, with each frame submitted
through `Renderer::render()`:

```cpp
dusk::GraphicsContext context;
if (!context.init(1280, 720)) {
    return false;
}

dusk::Renderer &renderer = context.renderer();
auto frame = renderer.begin();
if (frame) {
    dusk::Target &target = frame->getSwapchainTarget();
    target.clear().color(Color(0.05F, 0.05F, 0.07F, 1.0F)).beginPass();
    renderer.drawRect(target, dusk::Rect(20, 20, 120, 60), Color::white());
    target.endPass();
    if (!renderer.render(*frame)) {
        return false;
    }
}
```

For `VideoPlayer`, call `update(frame)` before opening a render pass, then draw
inside the pass. Keep the player alive only while its graphics device is alive.
See [VIDEO_USAGE.md](VIDEO_USAGE.md) for playback details and
[AGENT_INTEGRATION.md](AGENT_INTEGRATION.md) for a longer integration guide.

## Tests

CTest is enabled by default. Configuring with testing enabled fetches GoogleTest
from GitHub:

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

Disable tests with `-DBUILD_TESTING=OFF` if you do not want the GoogleTest
dependency fetched. For more rendering examples and API notes, see
[TUTORIAL.md](TUTORIAL.md) and [VULKAN_SDL3_SHADER_GUIDE.md](VULKAN_SDL3_SHADER_GUIDE.md).

## License

This project is released under the Unlicense. See [UNLICENSE](UNLICENSE).
