#include "showcase.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>

namespace dusk::demo {
namespace {
constexpr Color kBackground{0.035f, 0.047f, 0.067f};
constexpr Color kHeader{0.055f, 0.071f, 0.101f};
constexpr Color kPanel{0.078f, 0.096f, 0.132f};
constexpr Color kPanelHighlight{0.105f, 0.132f, 0.176f};
constexpr Color kMuted{0.57f, 0.64f, 0.73f};
constexpr Color kCyan{0.20f, 0.82f, 0.91f};

void fill(Renderer &renderer, Target &target, int x, int y, int width,
          int height, Color color) {
  renderer.drawRect(target,
                    Rect(static_cast<float>(x), static_cast<float>(y),
                         static_cast<float>(width), static_cast<float>(height)),
                    color);
}

void drawPanel(Renderer &renderer, Target &target, int x, int y, int width,
               int height) {
  fill(renderer, target, x, y, width, height, kPanel);
}
} // namespace

bool Showcase::init(GraphicsContext &context, const std::string &videoPath) {
  m_renderer = &context.renderer();
  m_video = std::make_unique<VideoPlayer>(context.getDevice());
  std::filesystem::path resolved = videoPath;
  if (!std::filesystem::exists(resolved) &&
      std::filesystem::exists(std::filesystem::path("..") / resolved)) {
    resolved = std::filesystem::path("..") / resolved;
  }
  if (!m_video->open(resolved.string())) {
    SDL_Log("Showcase video unavailable: %s", resolved.string().c_str());
    m_video.reset();
  }
  m_renderer->changeWindowTitle("DuskGPU | Renderer Showcase | 1600 x 720");

  auto &textures = m_renderer->textures();
  textures.load("showcase-photo", "image.png")
      .load("showcase-alpha", "test.webp")
      .load("showcase-tree", "tree.jpg");
  m_playerSprite = m_renderer->sprites().load(
      "player", "sprites/player.json", textures);
  if (m_playerSprite == INVALID_SPRITE_ID) {
    SDL_Log("Player sprite definition or texture failed to load");
    return false;
  }
  if (!textures.execute()) {
    SDL_Log("Showcase image upload failed");
    return false;
  }
  m_photo = textures.getId("showcase-photo");
  m_alphaImage = textures.getId("showcase-alpha");
  m_tree = textures.getId("showcase-tree");
  if (m_photo == INVALID_TEXTURE_ID || m_alphaImage == INVALID_TEXTURE_ID ||
      m_tree == INVALID_TEXTURE_ID) {
    SDL_Log("Showcase image texture failed to load");
    return false;
  }
  const Sprite &player = m_renderer->sprites().access(m_playerSprite);
  if (!m_playerState.play(player, "walk")) {
    SDL_Log("Player sprite has no usable walk animation");
    return false;
  }
  m_lastAnimationTick = SDL_GetTicks();

  m_font = m_renderer->texts().loadFont("showcase", "AvQest.ttf", 18.0f);
  if (m_font == INVALID_FONT || !m_renderer->texts().createAtlas(m_font)) {
    SDL_Log("Showcase glyph atlas creation failed");
    return false;
  }

  Window &window = context.getDevice().getWindow(context.windowId());
  if (m_renderer->texts().createText(
          window, "Rasterized TTF texture / alpha edges", Color::white(),
          m_font) == INVALID_TEXT) {
    SDL_Log("Showcase TTF text texture creation failed");
    return false;
  }
  m_rasterizedText = m_renderer->texts().getLastText();

  return true;
}

bool Showcase::render(Frame &frame) {
  if (!m_renderer || m_photo == INVALID_TEXTURE_ID ||
      m_alphaImage == INVALID_TEXTURE_ID || m_tree == INVALID_TEXTURE_ID ||
      m_font == INVALID_FONT) {
    return false;
  }
  updateFps();
  if (m_video && !m_video->update(frame)) {
    SDL_Log("Video frame upload failed: %s", SDL_GetError());
  }
  const Uint64 animationTick = SDL_GetTicks();
  m_playerState.update(animationTick - m_lastAnimationTick);
  m_lastAnimationTick = animationTick;

  const auto failFrame = [&]() {
    SDL_Log("Failed to prepare a renderer showcase frame");
    Target &swapchain = frame.getSwapchainTarget();
    swapchain.clear().color(kBackground).beginPass();
    if (swapchain.getRenderPass()) {
      swapchain.endPass();
    }
    m_renderer->render(frame);
    return false;
  };

  Texture &photo = m_renderer->textures().access(m_photo);
  Texture &alphaImage = m_renderer->textures().access(m_alphaImage);

  const TargetCreateResult grayResult = m_renderer->createPostProcessingTarget(
      frame, photo.getWidth(), photo.getHeight());
  const TargetCreateResult bloomInputResult =
      m_renderer->createPostProcessingTarget(frame, 160, 96);
  if (grayResult.error() || bloomInputResult.error()) {
    return failFrame();
  }

  Target &grayTarget = frame.getPostProcessingTarget(grayResult.id());
  grayTarget.clear().color(Color::black()).beginPass();
  if (!grayTarget.getRenderPass()) {
    return failFrame();
  }
  m_renderer->drawGrayscale(grayTarget, photo);
  grayTarget.endPass();

  Target &bloomInput = frame.getPostProcessingTarget(bloomInputResult.id());
  bloomInput.clear().color(Color(0.015f, 0.02f, 0.03f, 1.0f)).beginPass();
  if (!bloomInput.getRenderPass()) {
    return failFrame();
  }
  fill(*m_renderer, bloomInput, 20, 35, 25, 25,
       Color(1.0f, 1.0f, 1.0f, 1.0f));
  fill(*m_renderer, bloomInput, 58, 23, 32, 48,
       Color(1.0f, 0.83f, 0.20f, 1.0f));
  fill(*m_renderer, bloomInput, 105, 39, 36, 18,
       Color(0.32f, 0.92f, 1.0f, 1.0f));
  bloomInput.endPass();

  const PostProcessingTargetID bloomId =
      m_renderer->applyBloom(frame, bloomInput.toTexture());
  if (bloomId == INVALID_TARGET_ID) {
    return failFrame();
  }

  const TargetCreateResult sceneResult = m_renderer->createPostProcessingTarget(
      frame, kShowcaseWidth, kShowcaseHeight);
  if (sceneResult.error()) {
    return failFrame();
  }
  Target &scene = frame.getPostProcessingTarget(sceneResult.id());

  scene.clear().color(kBackground).beginPass();
  if (!scene.getRenderPass()) {
    return failFrame();
  }
  drawHeader(frame, scene);
  drawGeometry(frame, scene);
  drawTextureExamples(frame, scene, photo, grayTarget.toTexture());
  drawEffects(frame, scene, bloomInput.toTexture(),
              frame.getPostProcessingTarget(bloomId).toTexture());
  Texture &tree = m_renderer->textures().access(m_tree);
  drawCircleExample(frame, scene, tree, alphaImage);
  drawSpriteAnimation(frame, scene);
  drawRotatedTexture(frame, scene, photo);
  drawText(frame, scene);
  drawComposition(frame, scene, alphaImage);
  drawPipeline(frame, scene);
  if (m_videoVisible && m_video) drawVideoOverlay(frame, scene);

  fill(*m_renderer, scene, 0, 676, kShowcaseWidth, 44, kHeader);
  fill(*m_renderer, scene, 16, 682, 176, 32, m_video ? kPanelHighlight : kPanel);
  m_renderer->drawRectOutline(scene, Rect(16, 682, 176, 32), kCyan, 1.0f);
  label(frame, scene, m_videoVisible ? "STOP VIDEO" : "PLAY VIDEO", 32, 688,
        m_video ? kCyan : kMuted);
  label(frame, scene, "ESC  CLOSE  /  1600 X 720", 680, 690, kCyan);
  label(frame, scene, "SDL_GPU  /  SPIR-V", 1390, 690, kMuted);
  scene.endPass();

  Target &swapchain = frame.getSwapchainTarget();
  swapchain.clear().color(Color::black()).beginPass();
  if (!swapchain.getRenderPass()) {
    return failFrame();
  }
  m_renderer->drawTextureFullscreen(swapchain, scene.toTexture());
  swapchain.endPass();
  return m_renderer->render(frame);
}

void Showcase::drawHeader(Frame &frame, Target &target) {
  char fpsLabel[32];
  std::snprintf(fpsLabel, sizeof(fpsLabel), "FPS  %.0f", m_fps);
  fill(*m_renderer, target, 0, 0, kShowcaseWidth, 58, kHeader);
  label(frame, target, "DUSKGPU  /  RENDERER SHOWCASE", 18, 11, kCyan);
  label(frame, target, "SDL3 GPU  |  LIVE FEATURE DIAGNOSTIC", 18, 34,
        kMuted);
  label(frame, target, fpsLabel, 1436, 11, kCyan);
  label(frame, target, "VULKAN BACKEND  /  1600 X 720", 845, 24, kMuted);
}

void Showcase::updateFps() {
  const Uint64 now = SDL_GetPerformanceCounter();
  ++m_fpsFrameCount;
  if (m_fpsSampleStart == 0) {
    m_fpsSampleStart = now;
    return;
  }

  const Uint64 frequency = SDL_GetPerformanceFrequency();
  if (frequency == 0) {
    return;
  }
  const double elapsed = static_cast<double>(now - m_fpsSampleStart) /
                         static_cast<double>(frequency);
  if (elapsed >= 1.0) {
    m_fps = static_cast<float>(m_fpsFrameCount / elapsed);
    m_fpsFrameCount = 0;
    m_fpsSampleStart = now;
  }
}

void Showcase::drawGeometry(Frame &frame, Target &target) {
  drawPanel(*m_renderer, target, 16, 72, 310, 212);
  label(frame, target, "A  /  RECTANGLES", 32, 88, kCyan);
  label(frame, target, "ADJACENT FILLS", 32, 119, kMuted);

  fill(*m_renderer, target, 32, 141, 66, 34,
       Color(0.98f, 0.31f, 0.31f));
  fill(*m_renderer, target, 98, 141, 66, 34,
       Color(0.98f, 0.70f, 0.25f));
  fill(*m_renderer, target, 164, 141, 66, 34,
       Color(0.22f, 0.79f, 0.55f));
  fill(*m_renderer, target, 230, 141, 78, 34,
       Color(0.29f, 0.58f, 0.97f));

  label(frame, target, "OVERLAP / 3PX OUTLINE", 32, 185, kMuted);
  fill(*m_renderer, target, 32, 208, 138, 42,
       Color(0.15f, 0.72f, 0.88f, 0.78f));
  fill(*m_renderer, target, 101, 222, 142, 38,
       Color(0.97f, 0.35f, 0.64f, 0.68f));
  m_renderer->drawRectOutline(target, Rect(243, 208, 65, 52),
                              Color(0.73f, 0.45f, 0.98f, 0.92f), 3.0f);
}

void Showcase::drawTextureExamples(Frame &frame, Target &target,
                                   const Texture &photo,
                                   const Texture &grayscale) {
  drawPanel(*m_renderer, target, 338, 72, 310, 212);
  label(frame, target, "B  /  TEXTURES + UV CROPS", 354, 88, kCyan);

  const Rect source(0.0f, 0.0f, static_cast<float>(photo.getWidth()),
                    static_cast<float>(photo.getHeight()));
  label(frame, target, "RGB", 354, 116, kMuted);
  label(frame, target, "GRAY", 410, 116, kMuted);
  label(frame, target, "L/2", 466, 116, kMuted);
  label(frame, target, "R/2", 522, 116, kMuted);
  label(frame, target, "HSV", 578, 116, kMuted);

  m_renderer->drawTexture(target, photo, source, Rect(354, 140, 44, 84));
  m_renderer->drawTexture(target, grayscale, source,
                          Rect(410, 140, 44, 84));
  const float halfWidth = static_cast<float>(photo.getWidth()) * 0.5f;
  m_renderer->drawTexture(target, photo,
                          Rect(0.0f, 0.0f, halfWidth,
                               static_cast<float>(photo.getHeight())),
                          Rect(466, 140, 44, 84));
  m_renderer->drawTexture(target, photo,
                          Rect(halfWidth, 0.0f,
                               static_cast<float>(photo.getWidth()) - halfWidth,
                               static_cast<float>(photo.getHeight())),
                          Rect(522, 140, 44, 84));

  const float hueDegrees =
      static_cast<float>(SDL_GetTicks() % 10000) * 360.0f / 10000.0f;
  m_renderer->drawHSV(target, photo, source, Rect(578, 140, 44, 84),
                      hueDegrees, 1.0f, 1.0f);
  char hueLabel[32];
  std::snprintf(hueLabel, sizeof(hueLabel), "HSV  /  HUE +%03.0f DEG",
                hueDegrees);
  label(frame, target, hueLabel, 354, 234, kCyan);
  label(frame, target, "ONE SOURCE  /  TWO CROPS", 354, 258, kMuted);
}

void Showcase::drawSpriteAnimation(Frame &frame, Target &target) {
  drawPanel(*m_renderer, target, 1024, 530, 240, 128);
  label(frame, target, "I  /  SPRITE ANIM", 1040, 544, kCyan);
  const Sprite &player = m_renderer->sprites().access(m_playerSprite);
  m_renderer->drawSprite(target, player, m_playerState, Rect(1040, 574, 68, 68));
  label(frame, target, "WALK", 1124, 580, kCyan);
  label(frame, target, "6 FRAMES", 1124, 606, kMuted);
}

void Showcase::drawEffects(Frame &frame, Target &target,
                           const Texture &original, const Texture &bloomed) {
  drawPanel(*m_renderer, target, 660, 72, 348, 212);
  label(frame, target, "E  /  POST-PROCESSING", 676, 88, kCyan);
  label(frame, target, "INPUT", 680, 116, kMuted);
  label(frame, target, "BLOOM", 850, 116, kMuted);

  const Rect source(0.0f, 0.0f, static_cast<float>(original.getWidth()),
                    static_cast<float>(original.getHeight()));
  m_renderer->drawTexture(target, original, source, Rect(680, 140, 150, 78));
  m_renderer->drawTexture(target, bloomed, source, Rect(850, 140, 150, 78));
  label(frame, target, "THRESHOLD  >  H/V BLUR  >  MIX", 676, 237, kMuted);
}

void Showcase::drawText(Frame &frame, Target &target) {
  drawPanel(*m_renderer, target, 16, 296, 492, 218);
  label(frame, target, "C  /  FONT ATLAS + GLYPH ADVANCE", 32, 309, kCyan);
  label(frame, target, "RASTERIZED TTF TEXTURE", 32, 334,
        kMuted);

  const Rect textSource(0.0f, 0.0f,
                       static_cast<float>(m_rasterizedText.getWidth()),
                       static_cast<float>(m_rasterizedText.getHeight()));
  m_renderer->drawText(
      target, m_rasterizedText, textSource,
      Rect(32, 350, static_cast<float>(m_rasterizedText.getWidth()),
           static_cast<float>(m_rasterizedText.getHeight())));

  label(frame, target, "GLYPH ATLAS  /  LATIN  /  18 PT", 32, 377,
        kMuted);

  label(frame, target, "ABCDEFGHIJKLMNOPQRSTUVWXYZ", 32, 399);
  label(frame, target, "abcdefghijklmnopqrstuvwxyz", 32, 423);
  label(frame, target, "0123456789   ! ? # $ % & * + =", 32, 447);
  label(frame, target, "Descenders: g j p q   |   Line breaks", 32, 471);
  label(frame, target, "UTF-8: ação, café  /  Kerning + Tracking API", 32, 493,
        kMuted);
}

void Showcase::drawComposition(Frame &frame, Target &target,
                               const Texture &alphaImage) {
  drawPanel(*m_renderer, target, 520, 296, 488, 218);
  label(frame, target, "D  /  ALPHA + COMPOSITION", 536, 309, kCyan);
  label(frame, target, "TRANSPARENT WEBP OVER SOLID COLOR", 536, 334,
        kMuted);

  fill(*m_renderer, target, 536, 354, 220, 84,
       Color(0.10f, 0.35f, 0.64f));
  fill(*m_renderer, target, 536, 354, 220, 21,
       Color(0.97f, 0.47f, 0.20f));
  fill(*m_renderer, target, 536, 396, 220, 21,
       Color(0.12f, 0.70f, 0.58f));
  fill(*m_renderer, target, 758, 354, 234, 84,
       Color(0.69f, 0.19f, 0.40f));
  fill(*m_renderer, target, 758, 375, 234, 21,
       Color(0.98f, 0.76f, 0.22f));
  fill(*m_renderer, target, 758, 417, 234, 21,
       Color(0.20f, 0.66f, 0.92f));

  const Rect imageSource(0.0f, 0.0f,
                         static_cast<float>(alphaImage.getWidth()),
                         static_cast<float>(alphaImage.getHeight()));
  m_renderer->drawTexture(target, alphaImage, imageSource,
                          Rect(602, 360, 82, 72));
  m_renderer->drawTexture(target, alphaImage, imageSource,
                          Rect(831, 360, 82, 72));
  label(frame, target, "gypq", 540, 421);
  label(frame, target, "!?", 946, 421);

  fill(*m_renderer, target, 536, 454, 220, 1, kPanelHighlight);
  label(frame, target, "ALPHA SPRITE", 536, 468, kMuted);
  label(frame, target, "TEXT ON TWO BACKGROUNDS: gypq 123 !?", 536, 491);
  label(frame, target, "SRC_ALPHA OVER", 758, 468, kMuted);
}

void Showcase::drawPipeline(Frame &frame, Target &target) {
  drawPanel(*m_renderer, target, 16, 530, 992, 128);
  label(frame, target, "F  /  FRAME COMPOSITION", 32, 544, kCyan);

  fill(*m_renderer, target, 32, 578, 226, 1, kPanelHighlight);
  fill(*m_renderer, target, 274, 578, 226, 1, kPanelHighlight);
  fill(*m_renderer, target, 516, 578, 226, 1, kPanelHighlight);
  fill(*m_renderer, target, 758, 578, 226, 1, kPanelHighlight);

  label(frame, target, "1  SCENE TARGET", 32, 592);
  label(frame, target, "2  GRAY + BLOOM", 274, 592);
  label(frame, target, "3  FULLSCREEN COPY", 516, 592);
  label(frame, target, "4  SWAPCHAIN", 758, 592);
  label(frame, target, "FPS is the averaged CPU frame submission rate.",
        32, 626, kMuted);
}

void Showcase::drawCircleExample(Frame &frame, Target &target,
                                const Texture &tree,
                                const Texture &alphaImage) {
  drawPanel(*m_renderer, target, 1024, 72, 240, 442);
  label(frame, target, "G  /  CIRCLE MASK", 1040, 88, kCyan);
  label(frame, target, "ANTIALIASED ALPHA\nEDGE", 1040, 112, kMuted);

  const auto drawCircle = [&](const Texture &texture, int y, Color backdrop) {
    const float side = static_cast<float>(
        std::min(texture.getWidth(), texture.getHeight()));
    const Rect source(
        (static_cast<float>(texture.getWidth()) - side) * 0.5f,
        (static_cast<float>(texture.getHeight()) - side) * 0.5f, side, side);
    const Rect destination(1084, static_cast<float>(y), 120, 120);
    fill(*m_renderer, target, 1084, y, 120, 120, backdrop);
    m_renderer->drawTextureCircle(target, texture, source, destination);
  };

  drawCircle(tree, 136, Color(0.12f, 0.35f, 0.66f, 0.0f));
  label(frame, target, "TREE TEXTURE", 1040, 264, kMuted);
  drawCircle(alphaImage, 288, Color(0.67f, 0.22f, 0.40f));
  label(frame, target, "TRANSPARENT SOURCE", 1040, 416, kMuted);
  label(frame, target, "MASKED OUTSIDE\nTHE CIRCLE", 1040, 466, kMuted);
}

void Showcase::drawRotatedTexture(Frame &frame, Target &target,
                                  const Texture &photo) {
  drawPanel(*m_renderer, target, 1280, 72, 304, 586);
  label(frame, target, "H  /  ROTATED TEXTURE", 1296, 88, kCyan);
  label(frame, target, "CENTER PIVOT  /  +25 DEG", 1296, 116, kMuted);

  const Rect source(0.0f, 0.0f, static_cast<float>(photo.getWidth()),
                    static_cast<float>(photo.getHeight()));
  const Rect destination(1372.0f, 196.0f, 120.0f, 230.0f);
  m_renderer->drawRectOutline(target, destination, kPanelHighlight, 1.0f);
  m_renderer->drawTextureRotated(target, photo, source, destination, 25.0f);

  fill(*m_renderer, target, 1296, 476, 272, 1, kPanelHighlight);
  label(frame, target, "FULL SOURCE  /  25 DEG CW", 1296, 495, kCyan);
  label(frame, target, "UVS STAY ALIGNED", 1296, 527, kMuted);
}

void Showcase::drawVideoOverlay(Frame &frame, Target &target) {
  fill(*m_renderer, target, 273, 64, 734, 590, kHeader);
  m_renderer->drawRectOutline(target, Rect(273, 64, 734, 590), kCyan, 2.0f);
  label(frame, target, "VIDEO PLAYBACK  /  SDL_GPU + FFMPEG", 293, 78, kCyan);
  fill(*m_renderer, target, 293, 107, 694, 440, Color::black());
  m_video->draw(*m_renderer, target, Rect(293, 107, 694, 440), VideoScale::Contain);

  fill(*m_renderer, target, 293, 560, 128, 34, kPanelHighlight);
  label(frame, target, m_video->isPaused() ? "RESUME" : "PAUSE", 308, 565, kCyan);
  fill(*m_renderer, target, 432, 560, 110, 34, kPanelHighlight);
  label(frame, target, "RESTART", 444, 565, kCyan);
  fill(*m_renderer, target, 553, 560, 110, 34, kPanelHighlight);
  label(frame, target, "CLOSE", 571, 565, kCyan);

  char info[96];
  std::snprintf(info, sizeof(info), "%02d:%02d / %02d:%02d    %d X %d",
                static_cast<int>(m_video->getPosition()) / 60,
                static_cast<int>(m_video->getPosition()) % 60,
                static_cast<int>(m_video->getDuration()) / 60,
                static_cast<int>(m_video->getDuration()) % 60,
                m_video->getWidth(), m_video->getHeight());
  label(frame, target, info, 293, 610, kMuted);
  fill(*m_renderer, target, 293, 641, 694, 7, kPanelHighlight);
  if (m_video->getDuration() > 0) {
    const float fraction = static_cast<float>(m_video->getPosition() /
                                              m_video->getDuration());
    fill(*m_renderer, target, 293, 641, static_cast<int>(694 * fraction), 7, kCyan);
  }
}

void Showcase::handleEvent(const SDL_Event &event) {
  if (!m_video) return;
  if (event.type == SDL_EVENT_KEY_DOWN && m_videoVisible) {
    if (event.key.key == SDLK_SPACE) {
      m_video->isPaused() ? m_video->resume() : m_video->pause();
    } else if (event.key.key == SDLK_LEFT) {
      m_video->seek(std::max(0.0, m_video->getPosition() - 5.0));
    } else if (event.key.key == SDLK_RIGHT) {
      m_video->seek(std::min(m_video->getDuration(), m_video->getPosition() + 5.0));
    }
  }
  if (event.type != SDL_EVENT_MOUSE_BUTTON_DOWN || event.button.button != SDL_BUTTON_LEFT) return;
  const float x = event.button.x, y = event.button.y;
  if (x >= 16 && x < 192 && y >= 682 && y < 714) {
    if (m_videoVisible) {
      m_video->stop();
      m_videoVisible = false;
    } else {
      m_video->play();
      m_videoVisible = true;
    }
    return;
  }
  if (!m_videoVisible) return;
  if (y >= 560 && y < 594) {
    if (x >= 293 && x < 421) {
      m_video->isPaused() ? m_video->resume() : m_video->pause();
    } else if (x >= 432 && x < 542) {
      m_video->seek(0);
      if (m_video->isPaused()) m_video->resume();
    } else if (x >= 553 && x < 663) {
      m_video->stop();
      m_videoVisible = false;
    }
  } else if (y >= 632 && y < 655 && x >= 293 && x <= 987) {
    m_video->seek(m_video->getDuration() * (x - 293) / 694.0);
  }
}

void Showcase::label(Frame &frame, Target &target, std::string_view value,
                     int x, int y, Color color) {
  m_renderer->drawTextGlyphs(frame, target, value, x, y, color);
}

} // namespace dusk::demo
