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

- CMake 3.21 or newer, Ninja, Git, and a C++20 compiler
- [vcpkg](https://github.com/microsoft/vcpkg), with `VCPKG_ROOT` set to its checkout
- A working SDL3 GPU backend (Vulkan support is recommended)
- `glslc` on `PATH` to compile GLSL shaders when they are new or have changed

By default, the pinned `vcpkg.json` manifest supplies SDL3 (including Vulkan support),
SDL3_image (PNG and JPEG), SDL3_ttf, and FFmpeg's decoding, format, scaling,
and resampling libraries. GoogleTest is installed when `BUILD_TESTING=ON`.
The bundled xxHash header remains in `include/third_party/`.

Bootstrap vcpkg once, outside this repository:

```sh
git clone https://github.com/microsoft/vcpkg.git "$HOME/vcpkg"
"$HOME/vcpkg/bootstrap-vcpkg.sh" -disableMetrics
export VCPKG_ROOT="$HOME/vcpkg"
```

On Windows, run `bootstrap-vcpkg.bat` and set the `VCPKG_ROOT` environment
variable to that checkout. Run CMake from a shell with the C++ compiler available.

Linux also needs native build tools and window/audio system headers. On
Debian/Ubuntu, install these prerequisites (SDL and FFmpeg themselves come from
vcpkg):

```sh
sudo apt-get install build-essential cmake ninja-build git curl zip unzip tar \
  pkg-config autoconf automake autoconf-archive libtool python3-jinja2 nasm \
  libx11-dev libxft-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxfixes-dev \
  libxss-dev libxtst-dev libwayland-dev libxkbcommon-dev libegl1-mesa-dev \
  libibus-1.0-dev libasound2-dev libudev-dev libltdl-dev libgcrypt20-dev \
  glslc libvulkan-dev mesa-vulkan-drivers
```

## Build and run

```sh
cmake --preset vcpkg
cmake --build --preset vcpkg
./build/vcpkg/showcase
```

CMake installs the manifest dependencies automatically during configuration.
Use `vcpkg-release` in place of `vcpkg` for a Release build. Both presets use
separate build directories so an existing `build/` cache can be left in place.
To run the lighting demo instead:

```sh
./build/vcpkg/light_demo
```

The showcase accepts an optional video file path. Its default is
`assets/video.mp4`:

```sh
./build/vcpkg/showcase /path/to/video.mp4
```

Run the demos from the repository root so they can find the `shaders/` and
`assets/` directories. Shader SPIR-V files are generated beside the GLSL
sources the first time they are needed. Press **Esc** or close the window to
exit.

The development font is AvQest. See [assets/README-FONT.md](assets/README-FONT.md)
for its download source and instructions for placing the font file in `assets/`.

## Use system SDL (Wayland window decorations)

Set `DUSKGPU_USE_SYSTEM_SDL=ON` to use the system-installed SDL3, SDL3_image,
and SDL3_ttf. This preserves the capabilities of your system SDL build,
including its Wayland/libdecor support. FFmpeg and GoogleTest still come from
vcpkg. All three SDL development packages must be installed.

Use the dedicated preset, which keeps a separate build directory:

```sh
cmake --preset vcpkg-system-sdl
cmake --build --preset vcpkg-system-sdl
ctest --preset vcpkg-system-sdl
./build/vcpkg-system-sdl/showcase
```

Use `vcpkg-system-sdl-release` for Release. Alternatively, pass the option
explicitly in a new directory:

```sh
cmake --preset vcpkg -B build/system-sdl -DDUSKGPU_USE_SYSTEM_SDL=ON
cmake --build build/system-sdl
```

System mode searches system CMake package locations, bypassing vcpkg's search
prefixes. For a custom installation, pass `-DSDL3_DIR=/path/to/cmake/SDL3`,
`-DSDL3_image_DIR=/path/to/cmake/SDL3_image`, and
`-DSDL3_ttf_DIR=/path/to/cmake/SDL3_ttf`. Configure in a fresh directory when
changing SDL providers so cached package locations and headers are not mixed.

The manifest's `sdl` feature is selected automatically in the default mode and
omitted in system mode. If you invoke `vcpkg install` directly, use
`vcpkg install --x-feature=sdl` for the SDL dependencies.

## Use as a CMake dependency

Configure the host project with the vcpkg toolchain and include DuskGPU's
FFmpeg dependency and the dependencies from its `sdl` feature in the host's
`vcpkg.json` (omit the SDL dependencies in system mode); vcpkg uses the top-level
manifest and does not install nested manifests. Then add this repository as a
subdirectory and link the library target:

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

CTest is enabled by default for standalone builds. GoogleTest comes from the
manifest's `tests` feature:

```sh
cmake --preset vcpkg
cmake --build --preset vcpkg
ctest --preset vcpkg
```

On a headless Linux machine, use `xvfb-run -a ctest --preset vcpkg` with a
Vulkan driver installed. Tests that cannot initialize a GPU skip themselves. Font and video tests also
skip when their optional local assets are absent.

Disable tests and their GoogleTest dependency with
`cmake --preset vcpkg -DBUILD_TESTING=OFF`. Disable demo executables with
`-DDUSKGPU_BUILD_DEMOS=OFF`. Demos and tests default to off when this project
is embedded in another CMake project (an existing `BUILD_TESTING` setting is
respected).

You can also configure without presets:

```sh
cmake -S . -B build/custom -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" \
  -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build/custom
ctest --test-dir build/custom --output-on-failure
```

## License

This project is released under the Unlicense. See [UNLICENSE](UNLICENSE).
