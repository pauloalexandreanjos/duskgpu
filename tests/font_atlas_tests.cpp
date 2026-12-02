#include "graphics.hpp"
#include <gtest/gtest.h>
#include <algorithm>
#include <filesystem>
#include <functional>
#include <limits>

namespace {
class FontAtlasTest : public testing::Test {
protected:
  static constexpr unsigned Width = 320, Height = 192;
  dusk::GraphicsContext gpu;
  dusk::FontId small = dusk::INVALID_FONT, large = dusk::INVALID_FONT;
  SDL_GPUTexture *output = nullptr;
  SDL_GPUTransferBuffer *download = nullptr;

  void SetUp() override {
    const auto root = std::filesystem::path(DUSKGPU_SOURCE_DIR);
    if (!std::filesystem::exists(root / "assets/AvQest.ttf"))
      GTEST_SKIP() << "Development font absent; see assets/README-FONT.md";
    if (!gpu.init(32, 32, root / "shaders"))
      GTEST_SKIP() << "SDL GPU unavailable: " << SDL_GetError();
    auto &texts = gpu.renderer().texts();
    small = texts.loadFont("small", (root / "assets/AvQest.ttf").string(), 24);
    large = texts.loadFont("large", (root / "assets/AvQest.ttf").string(), 96);
    ASSERT_NE(small, dusk::INVALID_FONT);
    ASSERT_NE(large, dusk::INVALID_FONT);
    const auto format = gpu.getDevice().getSwapchainTextureFormat();
    if (format != SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM &&
        format != SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM)
      GTEST_SKIP() << "Pixel checks need an RGBA8 or BGRA8 target";
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = format;
    info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    info.width = Width;
    info.height = Height;
    info.layer_count_or_depth = info.num_levels = 1;
    output = SDL_CreateGPUTexture(gpu.getDevice().pointer(), &info);
    ASSERT_NE(output, nullptr);
    SDL_GPUTransferBufferCreateInfo transfer{};
    transfer.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    transfer.size = Width * Height * 4;
    download = SDL_CreateGPUTransferBuffer(gpu.getDevice().pointer(), &transfer);
    ASSERT_NE(download, nullptr);
  }

  void TearDown() override {
    if (auto *device = gpu.getDevice().pointer()) {
      SDL_WaitForGPUIdle(device);
      if (download) SDL_ReleaseGPUTransferBuffer(device, download);
      if (output) SDL_ReleaseGPUTexture(device, output);
    }
  }

  std::vector<Uint8> pixels(const std::function<void(dusk::Frame &, dusk::Target &)> &draw) {
    auto *device = gpu.getDevice().pointer();
    auto *commands = SDL_AcquireGPUCommandBuffer(device);
    if (!commands) { ADD_FAILURE() << SDL_GetError(); return {}; }
    dusk::Frame frame(commands, nullptr, Width, Height);
    dusk::Target target(commands, output, Width, Height);
    target.clear().color(Color(0, 0, 0, 0)).beginPass();
    draw(frame, target);
    target.endPass();
    auto *copy = SDL_BeginGPUCopyPass(commands);
    SDL_GPUTextureRegion region{};
    region.texture = output;
    region.w = Width;
    region.h = Height;
    region.d = 1;
    SDL_GPUTextureTransferInfo transfer{};
    transfer.transfer_buffer = download;
    SDL_DownloadFromGPUTexture(copy, &region, &transfer);
    SDL_EndGPUCopyPass(copy);
    if (!frame.submit() || !SDL_WaitForGPUIdle(device)) {
      ADD_FAILURE() << SDL_GetError(); return {};
    }
    const auto *data = static_cast<const Uint8 *>(SDL_MapGPUTransferBuffer(device, download, false));
    if (!data) { ADD_FAILURE() << SDL_GetError(); return {}; }
    std::vector<Uint8> result(data, data + Width * Height * 4);
    SDL_UnmapGPUTransferBuffer(device, download);
    return result;
  }

  size_t visible(const std::vector<Uint8> &data) {
    size_t count = 0;
    for (size_t i = 3; i < data.size(); i += 4) count += data[i] > 0;
    return count;
  }
};

TEST_F(FontAtlasTest, NamedAtlasesKeepIndependentMetricsAndSurviveDefaultReplacement) {
  auto &renderer = gpu.renderer();
  auto &texts = renderer.texts();
  ASSERT_TRUE(texts.createAtlas(small));
  const auto original = renderer.measureTextGlyphs("20");
  const auto big = texts.createAtlas("results", large);
  ASSERT_NE(big, dusk::INVALID_FONT_ATLAS);
  const auto little = texts.createAtlas("captions", small);
  ASSERT_NE(little, dusk::INVALID_FONT_ATLAS);
  EXPECT_NE(big, little);
  EXPECT_EQ(texts.getAtlasId("results"), big);
  EXPECT_EQ(texts.getAtlasId("missing"), dusk::INVALID_FONT_ATLAS);
  EXPECT_EQ(texts.createAtlas("results", small), dusk::INVALID_FONT_ATLAS);
  EXPECT_EQ(texts.createAtlas("", small), dusk::INVALID_FONT_ATLAS);
  EXPECT_EQ(texts.createAtlas("invalid", dusk::INVALID_FONT), dusk::INVALID_FONT_ATLAS);
  EXPECT_EQ(texts.createAtlas("invalid", dusk::FontId{127}), dusk::INVALID_FONT_ATLAS);
  EXPECT_EQ(texts.getAtlasId("invalid"), dusk::INVALID_FONT_ATLAS);
  const auto bigSize = renderer.measureTextGlyphsFromAtlas(big, "20");
  EXPECT_GT(bigSize.w, original.w * 3);
  EXPECT_GT(bigSize.h, original.h * 3);
  EXPECT_FLOAT_EQ(renderer.measureTextGlyphs("20").w, original.w);
  EXPECT_FLOAT_EQ(renderer.measureTextGlyphs("20").h, original.h);
  EXPECT_FLOAT_EQ(renderer.measureTextGlyphsFromAtlas(little, "20").w, original.w);
  EXPECT_FLOAT_EQ(renderer.measureTextGlyphsFromAtlas(little, "20").h, original.h);
  const dusk::TextSpacing tracking{dusk::TextSpacingMode::Tracking, 3};
  const auto one = renderer.measureTextGlyphsFromAtlas(big, "1");
  EXPECT_FLOAT_EQ(renderer.measureTextGlyphsFromAtlas(big, "11", tracking).w, one.w * 2 + 3);
  const auto lines = renderer.measureTextGlyphsFromAtlas(big, "20\n1");
  EXPECT_FLOAT_EQ(lines.w, bigSize.w);
  EXPECT_FLOAT_EQ(lines.h, bigSize.h * 2);
  EXPECT_FLOAT_EQ(renderer.measureTextGlyphsFromAtlas(big, "").h, 0);
  ASSERT_TRUE(texts.createAtlas(large));
  EXPECT_FLOAT_EQ(renderer.measureTextGlyphs("20").w, bigSize.w);
  EXPECT_FLOAT_EQ(renderer.measureTextGlyphsFromAtlas(little, "20").w, original.w);
  EXPECT_FALSE(texts.createAtlas(dusk::INVALID_FONT));
  EXPECT_FLOAT_EQ(renderer.measureTextGlyphs("20").w, bigSize.w);
  texts.destroy();
  texts.destroy();
  EXPECT_EQ(texts.getAtlasId("results"), dusk::INVALID_FONT_ATLAS);
  EXPECT_FLOAT_EQ(renderer.measureTextGlyphsFromAtlas(big, "20").w, 0);
  EXPECT_FLOAT_EQ(renderer.measureTextGlyphs("20").h, 0);
  EXPECT_EQ(texts.createAtlas("uninitialized", small), dusk::INVALID_FONT_ATLAS);
  ASSERT_TRUE(texts.init(gpu.getDevice()));
  const auto reloaded = texts.loadFont("small",
      (std::filesystem::path(DUSKGPU_SOURCE_DIR) / "assets/AvQest.ttf").string(), 24);
  ASSERT_NE(reloaded, dusk::INVALID_FONT);
  ASSERT_TRUE(texts.createAtlas(reloaded));
  EXPECT_FLOAT_EQ(renderer.measureTextGlyphs("20").w, original.w);
}

TEST_F(FontAtlasTest, DrawingSwitchesAtlasesWithoutChangingTheDefaultPixels) {
  auto &renderer = gpu.renderer();
  auto &texts = renderer.texts();
  ASSERT_TRUE(texts.createAtlas(small));
  auto drawDefault = [&](auto &frame, auto &target) {
    renderer.drawTextGlyphs(frame, target, "20", 0, 0);
  };
  const auto original = pixels(drawDefault);
  ASSERT_GT(visible(original), 0);
  const auto big = texts.createAtlas("large", large);
  const auto little = texts.createAtlas("small", small);
  ASSERT_NE(big, dusk::INVALID_FONT_ATLAS);
  ASSERT_NE(little, dusk::INVALID_FONT_ATLAS);
  const auto bigPixels = pixels([&](auto &frame, auto &target) {
    renderer.drawTextGlyphsFromAtlas(frame, target, big, "20", 0, 0);
  });
  EXPECT_GT(visible(bigPixels), visible(original) * 4);
  const auto smallPixels = pixels([&](auto &frame, auto &target) {
    renderer.drawTextGlyphsFromAtlas(frame, target, little, "20", 0, 0);
  });
  EXPECT_EQ(smallPixels, original);
  const auto combined = pixels([&](auto &frame, auto &target) {
    renderer.drawTextGlyphs(frame, target, "20", 0, 0);
    renderer.drawTextGlyphsFromAtlas(frame, target, big, "20", 100, 0);
    renderer.drawTextGlyphs(frame, target, "20", 0, 0);
  });
  EXPECT_GT(visible(combined), visible(bigPixels));
  EXPECT_EQ(pixels(drawDefault), original);
}

TEST_F(FontAtlasTest, ExplicitAtlasSupportsClippingScalingTintAndInvalidIds) {
  auto &renderer = gpu.renderer();
  const auto atlas = renderer.texts().createAtlas("results", large);
  ASSERT_NE(atlas, dusk::INVALID_FONT_ATLAS);
  EXPECT_FLOAT_EQ(renderer.measureTextGlyphs("20").h, 0); // No default needed.
  const dusk::Rect destination{16, 24, 96, 96};
  const auto scaled = pixels([&](auto &frame, auto &target) {
    renderer.drawTextGlyphsFromAtlas(frame, target, atlas, "20", destination,
                                     Color(1, .82f, .35f, .5f));
  });
  ASSERT_GT(visible(scaled), 100);
  const bool bgra = gpu.getDevice().getSwapchainTextureFormat() ==
                    SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
  Uint8 maxAlpha = 0;
  for (unsigned y = 0; y < Height; ++y)
    for (unsigned x = 0; x < Width; ++x) {
      const auto alpha = scaled[(y * Width + x) * 4 + 3];
      maxAlpha = std::max(maxAlpha, alpha);
      if (alpha > 120) {
        const auto *rgba = &scaled[(y * Width + x) * 4];
        EXPECT_NEAR(rgba[bgra ? 2 : 0], alpha, 2);
        EXPECT_NEAR(rgba[1], alpha * .82f, 2);
        EXPECT_NEAR(rgba[bgra ? 0 : 2], alpha * .35f, 2);
      }
      if (x < 16 || x >= 112 || y < 24 || y >= 120) EXPECT_EQ(alpha, 0);
    }
  EXPECT_GT(maxAlpha, 100);
  EXPECT_LE(maxAlpha, 129);
  const auto clipped = pixels([&](auto &frame, auto &target) {
    renderer.drawTextGlyphsFromAtlas(frame, target, atlas, "20", 0, 0,
                                     dusk::Rect{0, 0, 42, Height});
  });
  EXPECT_GT(visible(clipped), 0);
  for (unsigned y = 0; y < Height; ++y)
    for (unsigned x = 42; x < Width; ++x)
      EXPECT_EQ(clipped[(y * Width + x) * 4 + 3], 0);
  const auto invalid = pixels([&](auto &frame, auto &target) {
    renderer.drawTextGlyphsFromAtlas(frame, target, dusk::INVALID_FONT_ATLAS, "20", 0, 0);
    renderer.drawTextGlyphsFromAtlas(frame, target, 1000, "20", destination);
    renderer.drawTextGlyphsFromAtlas(frame, target, atlas, "", destination);
    renderer.drawTextGlyphsFromAtlas(frame, target, atlas, "20", dusk::Rect{0, 0, 0, 96});
    renderer.drawTextGlyphsFromAtlas(frame, target, atlas, "20",
        dusk::Rect{0, 0, std::numeric_limits<float>::infinity(), 96});
  });
  EXPECT_EQ(visible(invalid), 0);
  EXPECT_FLOAT_EQ(renderer.measureTextGlyphsFromAtlas(1000, "20").w, 0);
}
} // namespace
