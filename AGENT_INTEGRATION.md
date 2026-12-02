# DuskGPU Integration Guide for Coding Agents

Use this guide when adding DuskGPU to another C++ application. It describes the
library as it exists in this repository; verify the public declarations in
`src/graphics.hpp` and `src/video.hpp` before relying on any API not shown here.

## What DuskGPU provides

DuskGPU is a C++20 rendering layer built on SDL3's GPU API. It supports textures,
sprites, filled and outlined rectangles, text, offscreen render targets,
grayscale, bloom, and optional video playback.

The CMake project defines a `duskgpu` library target and a separate `showcase`
demo executable that links the library. There is no install rule, exported
package, or stable binary ABI, so another project should include this
repository as a CMake subdirectory (or vendor its sources) rather than
assuming `find_package(DuskGPU)` is available. The public headers are
`src/graphics.hpp` and `src/video.hpp`.

## Dependencies and source integration

The graphics implementation requires:

- CMake 3.20 or newer and a C++20 compiler.
- SDL3, SDL3_image, and SDL3_ttf development packages.
- A working Vulkan-capable SDL3 GPU backend.
- `glslc` on `PATH` when a shader needs to be compiled.

The current `duskgpu` target always compiles video playback, so its CMake
configuration also requires FFmpeg development libraries for `libavformat`,
`libavcodec`, `libavutil`, `libswscale`, and `libswresample`, even if the host
application does not use `VideoPlayer`. The matching shared libraries must be
available at runtime.

For a host CMake target in a separate project, add this repository as a
subdirectory and link its library target:

```cmake
add_subdirectory(path/to/duskgpu
                 "${CMAKE_BINARY_DIR}/duskgpu"
                 EXCLUDE_FROM_ALL)
target_link_libraries(my_app PRIVATE duskgpu)
target_include_directories(my_app PRIVATE path/to/duskgpu/src)
```

`EXCLUDE_FROM_ALL` avoids building the repository's `showcase` executable unless
requested; the linked `duskgpu` library is still built as a dependency. The
current CMake file does not publish its `src` directory as an include directory,
so add that include path to the host target when including `graphics.hpp` or
`video.hpp`. The DuskGPU subdirectory finds SDL3, SDL3_image, SDL3_ttf, PkgConfig,
and FFmpeg itself. Its video implementation is part of the library, so FFmpeg
is currently a required dependency whether or not the host calls
`dusk::VideoPlayer`.

To build the repository's demo instead, use the `showcase` target. Its SDL
callback entry point is `src/demo/sdl_main.cpp`; it is separate from the
library:

```cmake
cmake -S path/to/duskgpu -B build
cmake --build build --target showcase
```

By default, the repository's `BUILD_TESTING` option is enabled and its test
configuration fetches GoogleTest. When embedding it, decide whether the host
build should enable DuskGPU's tests; `BUILD_TESTING` is a shared CMake option,
so disabling it also affects host tests that use the same option.

Do not link the demo executable into the host application or add its entry
point/showcase implementation to the host target. Link `duskgpu` and provide
the host application's own event loop.

## Initialization, frame loop, and ownership

`dusk::GraphicsContext` owns the SDL GPU device, window, and renderer. Initialize
it once before using rendering APIs. Start a frame with `Renderer::begin()`;
skip the iteration if it returns an empty `std::optional`. Draw only inside an
active `Target` render pass and submit through `Renderer::render()`.

```cpp
#include "graphics.hpp"

dusk::GraphicsContext graphics;
if (!graphics.init(1280, 720)) {
    // Report initialization failure using the host application's error path.
    return false;
}

dusk::Renderer &renderer = graphics.renderer();
auto frame = renderer.begin();
if (frame) {
    dusk::Target &target = frame->getSwapchainTarget();
    target.clear().color(Color(0.05F, 0.05F, 0.07F, 1.0F)).beginPass();
    renderer.drawRect(target, dusk::Rect(20, 20, 120, 60), Color::white());
    target.endPass();
    if (!renderer.render(*frame)) {
        // Report submission failure; do not treat it as a successful frame.
    }
}
```

The host app owns its event loop and SDL application callbacks. `GraphicsContext`
initializes SDL video and creates the window/device; do not copy this project's
SDL callback entry point into another app. Ensure frame passes are ended before
submitting, and handle initialization or submission failures explicitly.

GPU resource owners must not outlive the context/device. In particular, destroy
`VideoPlayer` instances before their `GraphicsContext`; keep `Frame` and
`Target` wrappers scoped to the frame in which they were acquired. The context
is non-copyable and releases its resources in its destructor.

## Textures and drawing

Register textures with the renderer's texture manager, then complete the upload
before drawing:

```cpp
auto &textures = renderer.textures();
textures.load("background", "assets/background.png");
if (!textures.execute()) {
    // Report the upload failure.
}

const dusk::TextureId id = textures.getId("background");
if (id == dusk::INVALID_TEXTURE_ID) {
    // Report the missing texture.
}
dusk::Texture &texture = textures.access(id);

// Inside an active render pass:
renderer.drawTexture(target, texture,
                     dusk::Rect(0, 0, texture.getWidth(), texture.getHeight()),
                     dusk::Rect(0, 0, 1280, 720));
```

`load()` registers a texture; `execute()` performs the GPU upload. Source
rectangles use texture pixels, while destination rectangles use target pixels.
Use `drawRect`, `drawRectOutline`, `drawTexture`, `drawSprite`, and the other
renderer draw methods only while a pass is active. `dusk::Rect` uses a
top-left origin and floating-point pixel dimensions. `Color` is declared in the
global namespace and takes normalized RGBA components (or RGB with alpha 1).

Use `drawTextureOpacity(target, texture, sourceRect, destinationRect, opacity)`
or `drawSpriteOpacity(target, sprite, state, destinationRect, opacity)` for
translucent images. The opacity fragment shader preserves sampled RGB and
multiplies the image's existing alpha by opacity; normal source-alpha blending
then composites it over the target. Zero hides the image, one preserves its
original appearance, finite values clamp to `[0, 1]`, and nonfinite values draw
nothing. Sprite drawing uses the state's current animation frame. Both methods
respect the target scissor and current sampler. The texture method also accepts
a final `SamplerMode` argument without changing the renderer's current sampler.
Existing texture and sprite drawing methods retain their behavior. Bundle
`shaders/frag/src/opacity.frag` along with the other shader sources; shader
initialization compiles its SPIR-V automatically.

`drawTextureAdditive(target, texture, sourceRect, destinationRect, intensity)`
draws a positioned region using the existing light-composite fragment shader.
It adds sampled RGB times a finite nonnegative intensity, without multiplying
by sampled alpha (use premultiplied artwork or effects authored on black).
Black contributes no color. Source rectangles use texture pixels; destination
rectangles use target pixels. It respects the current sampler and target
scissor. This overload leaves the fullscreen additive method unchanged.

For text, load a font through `renderer.texts().loadFont(...)`, then call
`createAtlas(fontId)` before `drawTextGlyphs(...)`. The default glyph atlas
covers ASCII, extended Latin, and combining marks; pass additional characters
to `createAtlas` for other scripts. Alternatively, `TextManager::createText`
creates a rasterized text texture.

The default atlas also supports `drawTextGlyphs(frame, target, text,
Rect destination, color, spacing)`, matching the named-atlas rectangle overload.
It scales both axes to the destination; preserve the measured aspect ratio for
uniform scaling. The current target scissor clips this overload. Existing x/y
and explicit-clip overloads continue drawing at their native font size.

Additional glyph atlases can coexist with the default atlas, for example for
large result numbers. The original `createAtlas(fontId)`, `drawTextGlyphs` and
`measureTextGlyphs` methods continue using the default atlas. Register an
additional atlas with a unique, nonempty name and retain its `FontAtlasId`:

```cpp
auto &texts = renderer.texts();
const auto bigFont = texts.loadFont("results", "/absolute/path/font.ttf", 96);
const auto results = texts.createAtlas("results", bigFont);
if (results == dusk::INVALID_FONT_ATLAS) {
    // Handle an invalid font, duplicate name or atlas upload failure.
}
const dusk::Size size = renderer.measureTextGlyphsFromAtlas(results, "20");
// Inside a render pass: native font size, optional clip, or a fitted rectangle.
renderer.drawTextGlyphsFromAtlas(*frame, target, results, "20", 100.f, 100.f);
renderer.drawTextGlyphsFromAtlas(*frame, target, results, "20", 100.f, 100.f,
                                dusk::Rect(100, 100, 80, 100), Color::white());
renderer.drawTextGlyphsFromAtlas(*frame, target, results, "20",
                                dusk::Rect(100, 100, size.w * 2, size.h * 2),
                                Color(1, .82f, .35f, .5f));
```

The rectangle overload scales both axes to fill the rectangle; preserve the
measured aspect ratio when fitting text without distortion. Kerning, tracking,
UTF-8 and tint alpha work with each atlas independently. `getAtlasId(name)`
returns a previously registered ID, or `INVALID_FONT_ATLAS` if missing. Invalid
IDs measure as zero and draw nothing. Creating or replacing the default atlas
does not change named atlases; creating a named atlas never selects it as the
default. Create atlases before starting a render pass. IDs remain valid until
`TextManager::destroy`, which releases every atlas and invalidates their IDs.

## Optional video

Include `video.hpp` and link `src/video.cpp` plus the FFmpeg dependencies. Keep
each player within the lifetime of the graphics device:

```cpp
dusk::VideoPlayer video(graphics.getDevice());
if (!video.open("assets/clip.mp4")) {
    // Report the open/decode error.
} else {
    video.play();
}

auto frame = renderer.begin();
if (frame) {
    // Before beginning any render pass on this frame:
    video.update(*frame);

    dusk::Target &target = frame->getSwapchainTarget();
    target.clear().beginPass();
    video.draw(renderer, target, dusk::Rect(100, 100, 640, 360),
               dusk::VideoScale::Contain);
    target.endPass();
    if (!renderer.render(*frame)) {
        // Report submission failure.
    }
}
```

`VideoPlayer::update` is non-blocking and must be called before starting a pass
on that frame. `VideoScale` supports `Stretch`, `Contain`, and `Cover`.

## Runtime files and working directory

The runtime expects the `shaders/` tree to be available relative to the process
working directory (`shaders/` or `../shaders/`). GLSL sources are in
`shaders/vert/src` and `shaders/frag/src`; initialization invokes `glslc` to
build missing or changed SPIR-V files and writes a `shaders/signatures` file.
The process therefore needs read access to shader sources and write access to
the shader output/signature locations. Bundle these files and define a
predictable working directory in the host app or adapt the path handling as a
deliberate integration change.

Texture, font, sprite-definition, and video paths are also runtime paths; stage
the host app's assets and pass paths appropriate to its working directory. Do
not assume assets from this repository are automatically installed or copied.

## Agent implementation checklist

When integrating DuskGPU into a consuming project:

1. Inspect the host app's existing SDL initialization, event loop, and CMake
   dependencies before editing; preserve its application lifecycle.
2. Link the `duskgpu` CMake target and account for its current mandatory
   SDL3/SDL3_image/SDL3_ttf and FFmpeg dependencies.
3. Keep the host app responsible for events and frame scheduling. Use
   `GraphicsContext` for the DuskGPU window/device/renderer.
4. Verify shader and asset deployment, runtime working directory, and
   `glslc` availability on the target platform.
5. Keep all GPU resources shorter-lived than their device; end render passes
   before submitting frames.
6. Handle false/error results from initialization, uploads, resource creation,
   video open, and frame submission; do not silently substitute success.
7. Build and run the consuming app, then test on a machine with a supported GPU
   backend. A successful compile alone does not validate runtime asset or
   shader lookup.

For full examples and current behavior/limitations, consult `TUTORIAL.md` and
`VIDEO_USAGE.md` in this repository.
