#pragma once

#include "../graphics.hpp"
#include "../video.hpp"

namespace dusk::demo {

inline constexpr int kShowcaseWidth = 1600;
inline constexpr int kShowcaseHeight = 720;

class Showcase {
public:
  bool init(GraphicsContext &context, const std::string &videoPath = "assets/video.mp4");
  bool render(Frame &frame);
  void handleEvent(const SDL_Event &event);

private:
  void drawHeader(Frame &frame, Target &target);
  void drawGeometry(Frame &frame, Target &target);
  void drawTextureExamples(Frame &frame, Target &target, const Texture &photo,
                           const Texture &grayscale);
  void drawSpriteAnimation(Frame &frame, Target &target);
  void drawEffects(Frame &frame, Target &target, const Texture &original,
                   const Texture &bloomed);
  void drawText(Frame &frame, Target &target);
  void drawComposition(Frame &frame, Target &target, const Texture &alphaImage);
  void drawPipeline(Frame &frame, Target &target);
  void drawCircleExample(Frame &frame, Target &target,
                         const Texture &tree, const Texture &alphaImage);
  void drawRotatedTexture(Frame &frame, Target &target, const Texture &photo);
  void drawVideoOverlay(Frame &frame, Target &target);
  void updateFps();
  void label(Frame &frame, Target &target, std::string_view value, int x,
             int y, Color color = Color::white());

  Renderer *m_renderer = nullptr;
  std::unique_ptr<VideoPlayer> m_video;
  bool m_videoVisible = false;
  Texture m_rasterizedText;
  TextureId m_photo = INVALID_TEXTURE_ID;
  TextureId m_alphaImage = INVALID_TEXTURE_ID;
  TextureId m_tree = INVALID_TEXTURE_ID;
  FontId m_font = INVALID_FONT;
  SpriteId m_playerSprite = INVALID_SPRITE_ID;
  SpriteState m_playerState;
  Uint64 m_lastAnimationTick = 0;
  Uint64 m_fpsSampleStart = 0;
  Uint64 m_fpsFrameCount = 0;
  float m_fps = 0.0f;
};

} // namespace dusk::demo
