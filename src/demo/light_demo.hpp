#pragma once

#include <duskgpu/duskgpu.hpp>

#include <optional>
#include <vector>

namespace dusk::demo {

class LightDemo {
public:
  bool init(GraphicsContext &context);
  void handleEvent(const SDL_Event &event);
  bool render(Frame &frame);

private:
  struct LightSource {
    Pos position;
    Color color;
    float intensity = 1.0f;
  };

  static constexpr std::size_t kMaxLights = 8;
  std::optional<std::size_t> lightAt(float x, float y, int width,
                                      int height) const;

  Renderer *m_renderer = nullptr;
  SDL_Window *m_window = nullptr; // Borrowed from GraphicsContext.
  TextureId m_floor = INVALID_TEXTURE_ID;
  std::vector<LightSource> m_lights{{{0.5f, 0.5f},
                                     Color(1.0f, 0.74f, 0.36f)}};
  std::optional<std::size_t> m_dragging;
  Pos m_dragOffset{0.0f, 0.0f};
  std::size_t m_nextColor = 1;
};

} // namespace dusk::demo
