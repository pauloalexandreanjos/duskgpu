#include "color.hpp"
#include "graphics.hpp"
#include "positional.hpp"
#include "third_party/xxhash64.h"

#include <gtest/gtest.h>
#include <SDL3_image/SDL_image.h>

#include <cstdint>
#include <string>
#include <type_traits>

static_assert(!std::is_copy_constructible_v<dusk::Window>);
static_assert(!std::is_copy_constructible_v<dusk::Device>);
static_assert(!std::is_copy_constructible_v<dusk::Frame>);
static_assert(std::is_nothrow_move_constructible_v<dusk::Window>);
static_assert(std::is_nothrow_move_constructible_v<dusk::Frame>);

TEST(ImageLoadingTest, DecodesWebPAssetWithPngExtension) {
  // SDL_image detects the content format; test.webp contains WebP data.
  const std::string path = std::string(DUSKGPU_SOURCE_DIR) + "/assets/test.webp";
  SDL_Surface *surface = IMG_Load(path.c_str());
  ASSERT_NE(surface, nullptr) << SDL_GetError();
  EXPECT_EQ(surface->w, 1280);
  EXPECT_EQ(surface->h, 1124);
  SDL_DestroySurface(surface);
}

TEST(RectTest, ConstructsFromPositionAndSize) {
  const dusk::Rect rect(dusk::Pos{2.0f, 3.0f}, dusk::Size{5.0f, 7.0f});

  EXPECT_FLOAT_EQ(rect.x, 2.0f);
  EXPECT_FLOAT_EQ(rect.y, 3.0f);
  EXPECT_FLOAT_EQ(rect.w, 5.0f);
  EXPECT_FLOAT_EQ(rect.h, 7.0f);
}

TEST(RectTest, AccumulatesComponentsAndReturnsPositionAndSize) {
  dusk::Rect rect(1.0f, 2.0f, 3.0f, 4.0f);
  rect += dusk::Rect(5.0f, 6.0f, 7.0f, 8.0f);

  const dusk::Pos position = rect.pos();
  const dusk::Size size = rect.size();
  EXPECT_FLOAT_EQ(position.x, 6.0f);
  EXPECT_FLOAT_EQ(position.y, 8.0f);
  EXPECT_FLOAT_EQ(size.w, 10.0f);
  EXPECT_FLOAT_EQ(size.h, 12.0f);
}

TEST(ColorTest, ConvertsNormalizedChannelsToSdlColor) {
  const SDL_Color converted = Color(1.0f, 0.5f, 0.0f, 1.0f).toSDLColor();

  EXPECT_EQ(converted.r, 255);
  EXPECT_EQ(converted.g, 127);
  EXPECT_EQ(converted.b, 0);
  EXPECT_EQ(converted.a, 255);
}

TEST(ColorTest, ClampsChannelsBeforeIntegerConversion) {
  const SDL_Color converted = Color(-0.5f, 1.5f, 0.0f, 1.0f).toSDLColor();
  EXPECT_EQ(converted.r, 0);
  EXPECT_EQ(converted.g, 255);
}

TEST(XXHash64Test, MatchesKnownHelloVector) {
  constexpr char input[] = "hello";

  EXPECT_EQ(XXHash64::hash(input, sizeof(input) - 1, 0),
            UINT64_C(0x26c7827d889f6da3));
}

TEST(XXHash64Test, IncrementalInputMatchesSingleChunk) {
  const std::string input =
      "The quick brown fox jumps over the lazy dog, streamed in chunks.";
  XXHash64 incremental(42);

  ASSERT_TRUE(incremental.add(input.data(), 16));
  ASSERT_TRUE(incremental.add(input.data() + 16, input.size() - 16));

  EXPECT_EQ(incremental.hash(),
            XXHash64::hash(input.data(), input.size(), 42));
}
