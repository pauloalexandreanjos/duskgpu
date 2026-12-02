#include "graphics.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <functional>
#include <limits>

namespace {
struct HSVCase {
  const char *name;
  Color source;
  float hue;
  float saturation;
  float value;
  Color expected;
  bool grayscale = false;
};

class RendererHSVTest : public testing::Test {
protected:
  void SetUp() override {
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
      GTEST_SKIP() << "SDL video unavailable: " << SDL_GetError();
    }
    m_videoInitialized = true;
    if (!m_device.init()) {
      GTEST_SKIP() << "SDL GPU unavailable: " << SDL_GetError();
    }
    const auto window = m_device.createWindow(32, 32);
    ASSERT_NE(window, dusk::INVALID_WINDOW_ID) << SDL_GetError();
    const auto shaderDirectory =
        std::filesystem::path(DUSKGPU_SOURCE_DIR) / "shaders";
    ASSERT_TRUE(dusk::SDLInitializer::updateShaders(shaderDirectory));
    ASSERT_TRUE(m_renderer.init(m_device, window, shaderDirectory));

    const auto format = m_device.getSwapchainTextureFormat();
    if (format != SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM &&
        format != SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM) {
      GTEST_SKIP() << "Pixel checks require an RGBA8 or BGRA8 UNORM target";
    }
    m_bgra = format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
    SDL_GPUTextureCreateInfo textureInfo{};
    textureInfo.type = SDL_GPU_TEXTURETYPE_2D;
    textureInfo.format = format;
    textureInfo.usage =
        SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    textureInfo.width = 1;
    textureInfo.height = 1;
    textureInfo.layer_count_or_depth = 1;
    textureInfo.num_levels = 1;
    m_source = SDL_CreateGPUTexture(m_device.pointer(), &textureInfo);
    ASSERT_NE(m_source, nullptr) << SDL_GetError();
    textureInfo.width = 3;
    m_output = SDL_CreateGPUTexture(m_device.pointer(), &textureInfo);
    ASSERT_NE(m_output, nullptr) << SDL_GetError();

    SDL_GPUTransferBufferCreateInfo transferInfo{};
    transferInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    transferInfo.size = 12;
    m_download = SDL_CreateGPUTransferBuffer(m_device.pointer(), &transferInfo);
    ASSERT_NE(m_download, nullptr) << SDL_GetError();
  }

  void TearDown() override {
    if (m_device.pointer()) {
      SDL_WaitForGPUIdle(m_device.pointer());
      if (m_download)
        SDL_ReleaseGPUTransferBuffer(m_device.pointer(), m_download);
      if (m_output)
        SDL_ReleaseGPUTexture(m_device.pointer(), m_output);
      if (m_source)
        SDL_ReleaseGPUTexture(m_device.pointer(), m_source);
    }
    m_renderer.destroy();
    m_device.destroy();
    if (m_videoInitialized)
      SDL_QuitSubSystem(SDL_INIT_VIDEO);
  }

  void expectDraw(const HSVCase &testCase, bool positioned) {
    SCOPED_TRACE(testCase.name);
    SCOPED_TRACE(positioned ? "source/destination rectangles" : "fullscreen");
    std::array<Color, 3> expected{Color(0, 0, 0, 0), Color(0, 0, 0, 0),
                                  Color(0, 0, 0, 0)};
    for (int x = 0; x < 3; ++x) {
      const Color color =
          positioned && x != 1 ? Color(0, 0, 0, 0) : testCase.expected;
      expected[x] =
          Color(color.red() * color.alpha(), color.green() * color.alpha(),
                color.blue() * color.alpha(), color.alpha());
    }
    expectRender(
        testCase.source, Color(0, 0, 0, 0),
        [&](dusk::Target &outputTarget, const dusk::Texture &texture) {
          if (testCase.grayscale) {
            if (positioned) {
              m_renderer.drawGrayscale(outputTarget, texture,
                                       dusk::Rect(0, 0, 1, 1),
                                       dusk::Rect(1, 0, 1, 1));
            } else {
              m_renderer.drawGrayscale(outputTarget, texture);
            }
          } else if (positioned) {
            m_renderer.drawHSV(outputTarget, texture, dusk::Rect(0, 0, 1, 1),
                               dusk::Rect(1, 0, 1, 1), testCase.hue,
                               testCase.saturation, testCase.value);
          } else {
            m_renderer.drawHSV(outputTarget, texture, testCase.hue,
                               testCase.saturation, testCase.value);
          }
        },
        expected);
  }

  // Expected pixels contain the final blended target RGBA.
  void expectRender(
      Color source, Color background,
      const std::function<void(dusk::Target &, const dusk::Texture &)> &draw,
      const std::array<Color, 3> &expected) {
    auto *commandBuffer = SDL_AcquireGPUCommandBuffer(m_device.pointer());
    ASSERT_NE(commandBuffer, nullptr) << SDL_GetError();
    dusk::Target sourceTarget(commandBuffer, m_source, 1, 1);
    sourceTarget.clear().color(source).beginPass().endPass();
    dusk::Target outputTarget(commandBuffer, m_output, 3, 1);
    outputTarget.clear().color(background).beginPass();
    const dusk::Texture texture(m_source, 1, 1);
    draw(outputTarget, texture);
    outputTarget.endPass();

    auto *copyPass = SDL_BeginGPUCopyPass(commandBuffer);
    SDL_GPUTextureRegion region{};
    region.texture = m_output;
    region.w = 3;
    region.h = region.d = 1;
    SDL_GPUTextureTransferInfo transfer{};
    transfer.transfer_buffer = m_download;
    SDL_DownloadFromGPUTexture(copyPass, &region, &transfer);
    SDL_EndGPUCopyPass(copyPass);
    auto *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(commandBuffer);
    ASSERT_NE(fence, nullptr) << SDL_GetError();
    const bool completed =
        SDL_WaitForGPUFences(m_device.pointer(), true, &fence, 1);
    SDL_ReleaseGPUFence(m_device.pointer(), fence);
    ASSERT_TRUE(completed) << SDL_GetError();

    const auto *pixels = static_cast<const Uint8 *>(
        SDL_MapGPUTransferBuffer(m_device.pointer(), m_download, false));
    ASSERT_NE(pixels, nullptr) << SDL_GetError();
    for (int x = 0; x < 3; ++x) {
      const Color color = expected[x];
      const std::array<float, 4> rgba{color.red(), color.green(), color.blue(),
                                      color.alpha()};
      for (int channel = 0; channel < 4; ++channel) {
        const int storedChannel =
            m_bgra && channel != 3 ? 2 - channel : channel;
        EXPECT_NEAR(pixels[x * 4 + storedChannel],
                    std::round(rgba[channel] * 255.0f), 2.0f)
            << "pixel " << x << ", channel " << channel;
      }
    }
    SDL_UnmapGPUTransferBuffer(m_device.pointer(), m_download);
  }

  dusk::Device m_device;
  dusk::Renderer m_renderer;
  SDL_GPUTexture *m_source = nullptr;
  SDL_GPUTexture *m_output = nullptr;
  SDL_GPUTransferBuffer *m_download = nullptr;
  bool m_videoInitialized = false;
  bool m_bgra = false;
};

TEST_F(RendererHSVTest, FiltersColorsAndPreservesAlpha) {
  const HSVCase cases[] = {
      {"identity", Color(0.8f, 0.4f, 0.2f), 0, 1, 1, Color(0.8f, 0.4f, 0.2f)},
      {"hue rotation", Color(0.8f, 0.4f, 0.2f), 120, 1, 1,
       Color(0.2f, 0.8f, 0.4f)},
      {"negative hue", Color(0.8f, 0.4f, 0.2f), -120, 1, 1,
       Color(0.4f, 0.2f, 0.8f)},
      {"wrapped hue", Color(0.8f, 0.4f, 0.2f), 480, 1, 1,
       Color(0.2f, 0.8f, 0.4f)},
      {"green hue", Color(0, 1, 0), 120, 1, 1, Color(0, 0, 1)},
      {"blue hue", Color(0, 0, 1), 120, 1, 1, Color(1, 0, 0)},
      {"reduced saturation", Color(0.8f, 0.4f, 0.2f), 0, 0.5f, 1,
       Color(0.8f, 0.6f, 0.5f)},
      {"clamped saturation", Color(0.8f, 0.4f, 0.2f), 0, 2, 1,
       Color(0.8f, 0.2667f, 0)},
      {"reduced value", Color(0.8f, 0.4f, 0.2f), 0, 1, 0.5f,
       Color(0.4f, 0.2f, 0.1f)},
      {"clamped value", Color(0.8f, 0.4f, 0.2f), 0, 1, 2,
       Color(1, 0.5f, 0.25f)},
      {"zero value", Color(0.8f, 0.4f, 0.2f), 0, 1, 0, Color::black()},
      {"achromatic input", Color(0.4f, 0.4f, 0.4f), 60, 2, 1,
       Color(0.4f, 0.4f, 0.4f)},
      {"black input", Color::black(), 60, 2, 2, Color::black()},
      {"alpha", Color(0.8f, 0.4f, 0.2f, 0.5f), 120, 1, 1,
       Color(0.2f, 0.8f, 0.4f, 0.5f)},
      {"grayscale", Color(0.8f, 0.4f, 0.2f, 0.5f), 0, 0, 1,
       Color(0.8f, 0.8f, 0.8f, 0.5f), true},
      {"invalid hue", Color::white(), std::numeric_limits<float>::quiet_NaN(),
       1, 1, Color(0, 0, 0, 0)},
      {"invalid saturation", Color::white(), 0, -1, 1, Color(0, 0, 0, 0)},
      {"invalid value", Color::white(), 0, 1,
       std::numeric_limits<float>::infinity(), Color(0, 0, 0, 0)},
  };
  for (const auto &testCase : cases) {
    expectDraw(testCase, false);
    expectDraw(testCase, true);
  }
}

using RendererOpacityTest = RendererHSVTest;

TEST_F(RendererOpacityTest, MultipliesAlphaAndBlendsWithoutChangingColor) {
  const float opacities[] = {0,
                             .25f,
                             .5f,
                             1,
                             -1,
                             2,
                             std::numeric_limits<float>::quiet_NaN(),
                             std::numeric_limits<float>::infinity(),
                             -std::numeric_limits<float>::infinity()};
  for (const auto sampler :
       {dusk::SamplerMode::Nearest, dusk::SamplerMode::Linear}) {
    ASSERT_TRUE(m_renderer.changeSamplerMode(sampler));
    for (const float sourceAlpha : {0.f, .5f, 1.f}) {
      for (const auto background : {Color(0, 0, 0, 0), Color(.1f, .2f, .3f)}) {
        for (const float opacity : opacities) {
          SCOPED_TRACE(opacity);
          const float alpha = !std::isfinite(opacity)
                                  ? 0.f
                                  : sourceAlpha * std::clamp(opacity, 0.f, 1.f);
          const Color blended(.8f * alpha + background.red() * (1 - alpha),
                              .4f * alpha + background.green() * (1 - alpha),
                              .2f * alpha + background.blue() * (1 - alpha),
                              alpha + background.alpha() * (1 - alpha));
          expectRender(Color(.8f, .4f, .2f, sourceAlpha), background,
                       [&](dusk::Target &target, const dusk::Texture &texture) {
                         m_renderer.drawTextureOpacity(target, texture,
                                                       {0, 0, 1, 1},
                                                       {1, 0, 1, 1}, opacity);
                       },
                       {background, blended, background});
        }
      }
    }
  }
}

TEST_F(RendererOpacityTest,
       RespectsScissorAndExplicitSamplerWithoutAffectingNormalDraws) {
  ASSERT_TRUE(m_renderer.changeSamplerMode(dusk::SamplerMode::Nearest));
  expectRender(
      Color(.8f, .4f, .2f), Color(0, 0, 0, 0),
      [&](dusk::Target &target, const dusk::Texture &texture) {
        target.scissor({1, 0, 1, 1});
        m_renderer.drawTextureOpacity(target, texture, {0, 0, 1, 1},
                                      {0, 0, 3, 1}, .5f,
                                      dusk::SamplerMode::Linear);
        target.scissor({0, 0, 3, 1});
        EXPECT_EQ(m_renderer.getSamplerMode(), dusk::SamplerMode::Nearest);
        m_renderer.drawTexture(target, texture, {0, 0, 1, 1}, {2, 0, 1, 1});
      },
      {Color(0, 0, 0, 0), Color(.4f, .2f, .1f, .5f), Color(.8f, .4f, .2f)});
}

TEST_F(RendererOpacityTest,
       SpriteUsesCurrentAnimationFrameAndRetainsSourceAlpha) {
  struct TempFiles {
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        ("duskgpu-opacity-" + std::to_string(SDL_GetTicksNS()));
    ~TempFiles() {
      std::error_code error;
      std::filesystem::remove_all(path, error);
    }
  } files;
  ASSERT_TRUE(std::filesystem::create_directory(files.path));
  auto *surface = SDL_CreateSurface(2, 1, SDL_PIXELFORMAT_RGBA32);
  ASSERT_NE(surface, nullptr);
  ASSERT_TRUE(SDL_FillSurfaceRect(surface, nullptr,
                                  SDL_MapSurfaceRGBA(surface, 255, 0, 0, 255)));
  const SDL_Rect second{1, 0, 1, 1};
  ASSERT_TRUE(SDL_FillSurfaceRect(surface, &second,
                                  SDL_MapSurfaceRGBA(surface, 0, 255, 0, 128)));
  ASSERT_TRUE(SDL_SaveBMP(surface, (files.path / "sheet.bmp").c_str()));
  SDL_DestroySurface(surface);
  {
    std::ofstream file(files.path / "sprite.json");
    file << R"({"texture":{"name":"opacity-sheet","file":"sheet.bmp"},
      "frames":{"red":{"x":0,"y":0,"width":1,"height":1},
                "green":{"x":1,"y":0,"width":1,"height":1}},
      "states":{"idle":{"frames":["red","green"],"frame_duration_ms":100,"loop":true}}})";
    ASSERT_TRUE(file.good());
  }
  m_renderer.textures().load("opacity-sheet",
                             (files.path / "sheet.bmp").string());
  ASSERT_TRUE(m_renderer.textures().execute());
  auto &sprites = m_renderer.sprites();
  const auto id =
      sprites.load("opacity-sprite", (files.path / "sprite.json").string(),
                   m_renderer.textures());
  ASSERT_NE(id, dusk::INVALID_SPRITE_ID);
  const auto &sprite = sprites.access(id);
  dusk::SpriteState state;
  ASSERT_TRUE(state.play(sprite, "idle"));
  state.update(100);
  ASSERT_EQ(state.currentFrame()->source.x, 1);
  expectRender(
      Color::white(), Color(0, 0, 0, 0),
      [&](dusk::Target &target, const dusk::Texture &) {
        EXPECT_TRUE(m_renderer.drawSpriteOpacity(target, sprite, state,
                                                 {1, 0, 1, 1}, .5f));
        dusk::SpriteState invalid;
        EXPECT_FALSE(m_renderer.drawSpriteOpacity(target, sprite, invalid,
                                                  {0, 0, 1, 1}, .5f));
        EXPECT_FALSE(m_renderer.drawSpriteOpacity(
            target, sprite, state, {0, 0, 1, 1},
            std::numeric_limits<float>::quiet_NaN()));
        EXPECT_TRUE(m_renderer.drawSprite(target, sprite, state, {2, 0, 1, 1}));
      },
      {Color(0, 0, 0, 0), Color(0, .25f, 0, .25f), Color(0, .5f, 0, .5f)});
}

using RendererAdditiveTest = RendererHSVTest;

TEST_F(RendererAdditiveTest,
       PositionedEffectsPreserveBlackBackgroundAndScissor) {
  const Color background(.1f, .2f, .3f);
  ASSERT_TRUE(m_renderer.changeSamplerMode(dusk::SamplerMode::Linear));
  expectRender(Color(.2f, .1f, .05f, .5f), background,
               [&](dusk::Target &target, const dusk::Texture &texture) {
                 target.scissor({1, 0, 1, 1});
                 EXPECT_TRUE(m_renderer.drawTextureAdditive(
                     target, texture, {0, 0, 1, 1}, {0, 0, 3, 1}, 1.5f));
                 EXPECT_EQ(m_renderer.getSamplerMode(),
                           dusk::SamplerMode::Linear);
               },
               {background, Color(.4f, .35f, .375f), background});
  expectRender(Color(0, 0, 0, .7f), background,
               [&](dusk::Target &target, const dusk::Texture &texture) {
                 EXPECT_TRUE(m_renderer.drawTextureAdditive(
                     target, texture, {0, 0, 1, 1}, {0, 0, 3, 1}));
               },
               {background, background, background});
  expectRender(Color::white(), background,
               [&](dusk::Target &target, const dusk::Texture &texture) {
                 for (const float invalid :
                      {-1.f, std::numeric_limits<float>::infinity(),
                       std::numeric_limits<float>::quiet_NaN()})
                   EXPECT_FALSE(m_renderer.drawTextureAdditive(
                       target, texture, {0, 0, 1, 1}, {0, 0, 3, 1}, invalid));
               },
               {background, background, background});
}

TEST(SpriteManagerTest, ReusesPreloadedTexturesWithoutDuplicateLoadErrors) {
  dusk::GraphicsContext gpu;
  const auto root = std::filesystem::path(DUSKGPU_SOURCE_DIR);
  if (!gpu.init(32, 32, root / "shaders"))
    GTEST_SKIP() << "SDL GPU unavailable: " << SDL_GetError();

  struct DefinitionFile {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
                                 ("duskgpu-shared-texture-" +
                                  std::to_string(SDL_GetTicksNS()) + ".json");
    ~DefinitionFile() {
      std::error_code error;
      std::filesystem::remove(path, error);
    }
  } definition;
  {
    // The preloaded absolute path must take precedence over this unavailable
    // relative file, including when several sprites share the texture.
    std::ofstream file(definition.path);
    file << R"({"texture":{"name":"shared","file":"missing-sheet.png"},
      "frames":{"pixel":{"x":0,"y":0,"width":1,"height":1}},
      "states":{"idle":{"frames":["pixel"],"frame_duration_ms":100,"loop":true}}})";
    ASSERT_TRUE(file.good());
  }
  auto &textures = gpu.renderer().textures();
  textures.load("shared", (root / "assets/image.png").string());
  ASSERT_TRUE(textures.execute());
  const auto textureId = textures.findId("shared");
  ASSERT_TRUE(textureId.has_value());
  auto *texture = textures.access(*textureId).getTexture();

  struct LogCapture {
    SDL_LogOutputFunction previous;
    void *userdata;
    std::vector<std::string> messages;
    LogCapture() {
      SDL_GetLogOutputFunction(&previous, &userdata);
      SDL_SetLogOutputFunction(
          [](void *data, int, SDL_LogPriority, const char *message) {
            static_cast<LogCapture *>(data)->messages.emplace_back(message);
          },
          this);
    }
    ~LogCapture() { SDL_SetLogOutputFunction(previous, userdata); }
  } logs;
  auto &sprites = gpu.renderer().sprites();
  for (const auto *name : {"first", "second"}) {
    const auto id = sprites.load(name, definition.path.string(), textures);
    ASSERT_NE(id, dusk::INVALID_SPRITE_ID);
    EXPECT_EQ(sprites.access(id).textureId(), *textureId);
    EXPECT_EQ(textures.access(*textureId).getTexture(), texture);
  }
  EXPECT_TRUE(logs.messages.empty());
}
} // namespace
