#include "video.hpp"
#include "demo/showcase.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <string>

namespace {
std::string sampleVideo() {
  return std::string(DUSKGPU_SOURCE_DIR) + "/assets/video.mp4";
}
}

TEST(VideoPlayerTest, OpensAndClosesRepeatedly) {
  if (!std::filesystem::exists(sampleVideo())) GTEST_SKIP() << "sample video absent";
  dusk::Device device;
  dusk::VideoPlayer player(device);
  for (int i = 0; i < 3; ++i) {
    ASSERT_TRUE(player.open(sampleVideo()));
    EXPECT_GT(player.getWidth(), 0);
    EXPECT_GT(player.getHeight(), 0);
    EXPECT_GT(player.getDuration(), 0);
  }
  EXPECT_FALSE(player.open(sampleVideo() + ".missing"));
}

TEST(VideoPlayerTest, HandlesRapidPlaybackControlsAndShutdown) {
  if (!std::filesystem::exists(sampleVideo())) GTEST_SKIP() << "sample video absent";
  dusk::Device device;
  {
    dusk::VideoPlayer first(device), second(device);
    ASSERT_TRUE(first.open(sampleVideo()));
    ASSERT_TRUE(second.open(sampleVideo()));
    first.play();
    second.play();
    first.pause();
    EXPECT_TRUE(first.isPaused());
    EXPECT_TRUE(first.seek(first.getDuration() * 0.5));
    EXPECT_FALSE(first.seek(first.getDuration() + 1.0));
    first.resume();
    EXPECT_TRUE(first.isPlaying());
    first.stop();
    EXPECT_FALSE(first.isPlaying());
    first.play();
    second.seek(0);
  } // Both decoder threads must join during destruction.
}

TEST(VideoPlayerTest, UploadsDecodedFrameThroughExistingGpuCommandBuffer) {
  if (!std::filesystem::exists(sampleVideo())) GTEST_SKIP() << "sample video absent";
  const auto previousPath = std::filesystem::current_path();
  std::filesystem::current_path(DUSKGPU_SOURCE_DIR);
  dusk::GraphicsContext graphics;
  if (!graphics.init(128, 128)) {
    std::filesystem::current_path(previousPath);
    GTEST_SKIP() << "SDL GPU unavailable";
  }
  {
    dusk::VideoPlayer player(graphics.getDevice());
    ASSERT_TRUE(player.open(sampleVideo()));
    player.play();
    const Uint64 deadline = SDL_GetTicks() + 3000;
    while (!player.hasFrame() && SDL_GetTicks() < deadline) {
      auto frame = graphics.renderer().begin();
      ASSERT_TRUE(frame.has_value());
      ASSERT_TRUE(player.update(*frame));
      auto &target = frame->getSwapchainTarget();
      target.clear().beginPass();
      ASSERT_NE(target.getRenderPass(), nullptr);
      player.draw(graphics.renderer(), target, dusk::Rect(0, 0, 128, 128));
      target.endPass();
      ASSERT_TRUE(graphics.renderer().render(*frame));
      SDL_Delay(1);
    }
    EXPECT_TRUE(player.hasFrame());
    ASSERT_TRUE(player.seek(player.getDuration() * 0.5));
    EXPECT_FALSE(player.hasFrame());
    const Uint64 seekDeadline = SDL_GetTicks() + 3000;
    while (!player.hasFrame() && SDL_GetTicks() < seekDeadline) {
      auto frame = graphics.renderer().begin();
      ASSERT_TRUE(frame.has_value());
      ASSERT_TRUE(player.update(*frame));
      auto &target = frame->getSwapchainTarget();
      target.clear().beginPass();
      ASSERT_NE(target.getRenderPass(), nullptr);
      player.draw(graphics.renderer(), target, dusk::Rect(0, 0, 128, 128));
      target.endPass();
      ASSERT_TRUE(graphics.renderer().render(*frame));
      SDL_Delay(1);
    }
    EXPECT_TRUE(player.hasFrame());
  }
  graphics.destroy();
  std::filesystem::current_path(previousPath);
}

TEST(ShowcaseVideoButtonTest, PlaysAndHandlesControlsInShowcase) {
  if (!std::filesystem::exists(sampleVideo())) GTEST_SKIP() << "sample video absent";
  const auto previousPath = std::filesystem::current_path();
  std::filesystem::current_path(DUSKGPU_SOURCE_DIR);
  dusk::GraphicsContext graphics;
  if (!graphics.init(1024, 768)) {
    std::filesystem::current_path(previousPath);
    GTEST_SKIP() << "SDL GPU unavailable";
  }
  {
    dusk::demo::Showcase showcase;
    ASSERT_TRUE(showcase.init(graphics, sampleVideo()));
    SDL_Event click{};
    click.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    click.button.button = SDL_BUTTON_LEFT;
    click.button.x = 50;
    click.button.y = 740;
    showcase.handleEvent(click);
    for (int i = 0; i < 20; ++i) {
      auto frame = graphics.renderer().begin();
      ASSERT_TRUE(frame.has_value());
      ASSERT_TRUE(showcase.render(*frame));
      SDL_Delay(1);
    }
    click.button.x = 200;
    click.button.y = 620;
    showcase.handleEvent(click); // Pause.
    click.button.x = 500;
    click.button.y = 680;
    showcase.handleEvent(click); // Seek.
    click.button.x = 450;
    click.button.y = 620;
    showcase.handleEvent(click); // Close.
    auto frame = graphics.renderer().begin();
    ASSERT_TRUE(frame.has_value());
    ASSERT_TRUE(showcase.render(*frame));
  }
  graphics.destroy();
  std::filesystem::current_path(previousPath);
}
