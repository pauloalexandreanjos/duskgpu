#include "light_demo.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace dusk::demo {
namespace {

// Obstacles are normalized so their shape and position follow window resizing.
const std::array<Rect, 5> kObstacles = {
    Rect{0.15f, 0.20f, 0.16f, 0.17f},
    Rect{0.62f, 0.17f, 0.17f, 0.14f},
    Rect{0.35f, 0.61f, 0.19f, 0.14f},
    Rect{0.76f, 0.55f, 0.10f, 0.24f},
    Rect{0.10f, 0.68f, 0.15f, 0.11f},
};

constexpr std::array<Color, 4> kLightPalette = {
    Color(1.0f, 0.74f, 0.36f),
    Color(0.48f, 0.76f, 1.0f),
    Color(0.86f, 0.55f, 1.0f),
    Color(0.56f, 1.0f, 0.68f),
};
constexpr float kLightHitRadius = 30.0f;
constexpr float kMinimumLightIntensity = 0.2f;
constexpr float kMaximumLightIntensity = 3.0f;
constexpr float kLightIntensityStep = 0.2f;

struct Edge {
  Pos a;
  Pos b;
  Pos outward;
};

Pos extrude(Pos vertex, Pos light, Pos fallback, float distance) {
  float dx = vertex.x - light.x;
  float dy = vertex.y - light.y;
  float length = std::hypot(dx, dy);
  if (length < 0.001f) {
    dx = fallback.x;
    dy = fallback.y;
    length = 1.0f;
  }
  return {vertex.x + dx / length * distance,
          vertex.y + dy / length * distance};
}

bool drawShadowVolume(Renderer &renderer, Target &target, Rect obstacle,
                      Pos light, float distance) {
  const Pos topLeft{obstacle.x, obstacle.y};
  const Pos topRight{obstacle.x + obstacle.w, obstacle.y};
  const Pos bottomRight{obstacle.x + obstacle.w, obstacle.y + obstacle.h};
  const Pos bottomLeft{obstacle.x, obstacle.y + obstacle.h};
  const std::array<Edge, 4> edges = {{
      {topLeft, topRight, {0.0f, -1.0f}},
      {topRight, bottomRight, {1.0f, 0.0f}},
      {bottomRight, bottomLeft, {0.0f, 1.0f}},
      {bottomLeft, topLeft, {-1.0f, 0.0f}},
  }};

  for (const Edge &edge : edges) {
    const Pos midpoint{(edge.a.x + edge.b.x) * 0.5f,
                       (edge.a.y + edge.b.y) * 0.5f};
    const float facingAway =
        (midpoint.x - light.x) * edge.outward.x +
        (midpoint.y - light.y) * edge.outward.y;
    if (facingAway <= 0.0f) {
      continue;
    }

    // A silhouette edge and its two rays form one 2D shadow volume. The rays
    // extend beyond the viewport so a shadow reaches the screen boundary.
    const std::array<Pos, 4> volume = {
        edge.a, edge.b,
        extrude(edge.a, light, edge.outward, distance),
        extrude(edge.b, light, edge.outward, distance),
    };
    if (!renderer.drawQuad(target, volume, Color::black())) {
      return false;
    }
  }
  return true;
}

} // namespace

bool LightDemo::init(GraphicsContext &context) {
  m_renderer = &context.renderer();
  m_window = context.getDevice().getWindow(context.windowId()).pointer();
  m_renderer->changeWindowTitle(
      "DuskGPU | Drag lights | Left click adds | Right click removes | "
      "Wheel over light changes intensity (max 8)");

  auto &textures = m_renderer->textures();
  textures.load("light-demo-floor", "floor.jpg");
  if (!textures.execute()) {
    SDL_Log("Could not upload floor.jpg for the light demo");
    return false;
  }
  const auto floorId = textures.findId("light-demo-floor");
  if (!floorId) {
    SDL_Log("Could not load floor.jpg for the light demo");
    return false;
  }
  m_floor = *floorId;
  return true;
}

std::optional<std::size_t> LightDemo::lightAt(float x, float y, int width,
                                              int height) const {
  std::optional<std::size_t> nearest;
  float nearestDistanceSquared = kLightHitRadius * kLightHitRadius;
  for (std::size_t i = 0; i < m_lights.size(); ++i) {
    const float dx = m_lights[i].position.x * width - x;
    const float dy = m_lights[i].position.y * height - y;
    const float distanceSquared = dx * dx + dy * dy;
    if (distanceSquared <= nearestDistanceSquared) {
      nearest = i;
      nearestDistanceSquared = distanceSquared;
    }
  }
  return nearest;
}

void LightDemo::handleEvent(const SDL_Event &event) {
  if (event.type == SDL_EVENT_MOUSE_BUTTON_UP &&
      event.button.button == SDL_BUTTON_LEFT) {
    m_dragging.reset();
    return;
  }
  if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
    m_dragging.reset();
    return;
  }
  if (!m_window || (event.type != SDL_EVENT_MOUSE_BUTTON_DOWN &&
                    event.type != SDL_EVENT_MOUSE_MOTION &&
                    event.type != SDL_EVENT_MOUSE_WHEEL)) {
    return;
  }

  int width = 0;
  int height = 0;
  if (!SDL_GetWindowSize(m_window, &width, &height) || width <= 0 ||
      height <= 0) {
    return;
  }

  if (event.type == SDL_EVENT_MOUSE_WHEEL) {
    const auto hit = lightAt(event.wheel.mouse_x, event.wheel.mouse_y, width,
                             height);
    if (hit && std::isfinite(event.wheel.y)) {
      const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED
                                  ? -1.0f
                                  : 1.0f;
      m_lights[*hit].intensity = std::clamp(
          m_lights[*hit].intensity +
              event.wheel.y * direction * kLightIntensityStep,
          kMinimumLightIntensity, kMaximumLightIntensity);
    }
    return;
  }

  if (event.type == SDL_EVENT_MOUSE_MOTION) {
    if (!m_dragging) {
      return;
    }
    if ((event.motion.state & SDL_BUTTON_LMASK) == 0) {
      m_dragging.reset();
      return;
    }
    m_lights[*m_dragging].position = {
        std::clamp(event.motion.x / width + m_dragOffset.x, 0.0f, 1.0f),
        std::clamp(event.motion.y / height + m_dragOffset.y, 0.0f, 1.0f),
    };
    return;
  }

  const auto hit = lightAt(event.button.x, event.button.y, width, height);
  if (event.button.button == SDL_BUTTON_RIGHT) {
    if (hit) {
      m_lights.erase(m_lights.begin() + static_cast<std::ptrdiff_t>(*hit));
      if (m_dragging) {
        if (*m_dragging == *hit) {
          m_dragging.reset();
        } else if (*m_dragging > *hit) {
          --*m_dragging;
        }
      }
    }
    return;
  }
  if (event.button.button != SDL_BUTTON_LEFT) {
    return;
  }

  m_dragging.reset();
  const Pos cursor{std::clamp(event.button.x / width, 0.0f, 1.0f),
                   std::clamp(event.button.y / height, 0.0f, 1.0f)};
  if (hit) {
    m_dragging = *hit;
    m_dragOffset = {m_lights[*hit].position.x - cursor.x,
                    m_lights[*hit].position.y - cursor.y};
  } else if (m_lights.size() < kMaxLights) {
    m_lights.push_back(
        {cursor, kLightPalette[m_nextColor % kLightPalette.size()]});
    ++m_nextColor;
    m_dragging = m_lights.size() - 1;
    m_dragOffset = {0.0f, 0.0f};
  }
}

bool LightDemo::render(Frame &frame) {
  if (!m_renderer || m_floor == INVALID_TEXTURE_ID) {
    return false;
  }

  Target &target = frame.getSwapchainTarget();
  const float width = static_cast<float>(target.width());
  const float height = static_cast<float>(target.height());
  const float radius = std::min(width, height) * 0.62f;
  const float extrusion = std::hypot(width, height) * 2.0f;

  // Keep each light's shadow mask separate. A volume blocks only the light
  // that cast it; other lights can still illuminate that part of the floor.
  std::array<PostProcessingTargetID, kMaxLights> lightTargetIds{};
  std::size_t lightTargetCount = 0;
  for (const LightSource &source : m_lights) {
    const auto result = m_renderer->createPostProcessingTarget(
        frame, target.width(), target.height());
    if (result.error()) {
      return false;
    }
    Target &lightTarget = frame.getPostProcessingTarget(result.id());
    lightTarget.clear().color(Color(0.0f, 0.0f, 0.0f, 0.0f)).beginPass();
    if (!lightTarget.getRenderPass()) {
      return false;
    }

    const Pos light{source.position.x * width, source.position.y * height};
    const Color outer(source.color.red(), source.color.green(),
                      source.color.blue(), 0.86f);
    const Color inner(std::min(1.0f, source.color.red() * 0.6f + 0.4f),
                      std::min(1.0f, source.color.green() * 0.6f + 0.4f),
                      std::min(1.0f, source.color.blue() * 0.6f + 0.4f),
                      0.50f);
    bool success = m_renderer->drawRadialLight(
        lightTarget,
        Rect{light.x - radius, light.y - radius, radius * 2.0f,
             radius * 2.0f},
        outer);
    success &= m_renderer->drawRadialLight(
        lightTarget,
        Rect{light.x - radius * 0.38f, light.y - radius * 0.38f,
             radius * 0.76f, radius * 0.76f},
        inner);
    for (const Rect &normalized : kObstacles) {
      const Rect obstacle{normalized.x * width, normalized.y * height,
                          normalized.w * width, normalized.h * height};
      success &= drawShadowVolume(*m_renderer, lightTarget, obstacle, light,
                                  extrusion);
    }
    lightTarget.endPass();
    if (!success) {
      return false;
    }
    lightTargetIds[lightTargetCount++] = result.id();
  }

  target.clear().color(Color::black()).beginPass();
  if (!target.getRenderPass()) {
    return false;
  }

  const Texture &floor = m_renderer->textures().access(m_floor);
  m_renderer->drawTexture(
      target, floor,
      Rect{0.0f, 0.0f, static_cast<float>(floor.getWidth()),
           static_cast<float>(floor.getHeight())},
      Rect{0.0f, 0.0f, width, height});

  bool success = m_renderer->drawRect(
      target, Rect{0.0f, 0.0f, width, height},
      Color(0.018f, 0.025f, 0.041f, 0.58f));

  for (std::size_t i = 0; i < lightTargetCount; ++i) {
    success &= m_renderer->drawTextureAdditive(
        target, frame.getPostProcessingTarget(lightTargetIds[i]).toTexture(),
        m_lights[i].intensity);
  }

  for (const Rect &normalized : kObstacles) {
    const Rect obstacle{normalized.x * width, normalized.y * height,
                        normalized.w * width, normalized.h * height};
    success &= m_renderer->drawRect(
        target, obstacle, Color(0.10f, 0.13f, 0.16f, 0.96f));
    success &= m_renderer->drawRectOutline(
        target, obstacle, Color(0.92f, 0.78f, 0.52f), 3.0f);
  }

  for (const LightSource &source : m_lights) {
    const Pos light{source.position.x * width, source.position.y * height};
    success &= m_renderer->drawRadialLight(
        target, Rect{light.x - 34.0f, light.y - 34.0f, 68.0f, 68.0f},
        Color(source.color.red(), source.color.green(), source.color.blue()));
    success &= m_renderer->drawRect(
        target, Rect{light.x - 3.0f, light.y - 3.0f, 6.0f, 6.0f},
        Color::white());
  }

  target.endPass();
  return success && m_renderer->render(frame);
}

} // namespace dusk::demo
