#pragma once

#include <SDL3/SDL_pixels.h>
#include <algorithm>
#include <cmath>

class Color {
public:
  constexpr Color(float red, float green, float blue, float alpha)
      : m_red(red), m_green(green), m_blue(blue), m_alpha(alpha) {}
  constexpr Color(float red, float green, float blue)
      : m_red(red), m_green(green), m_blue(blue), m_alpha(1) {}
  float red() const { return m_red; }
  float green() const { return m_green; }
  float blue() const { return m_blue; }
  float alpha() const { return m_alpha; }
  SDL_FColor toSDLFColor() const {
    return SDL_FColor{m_red, m_green, m_blue, m_alpha};
  }
  SDL_Color toSDLColor() const {
    const auto toByte = [](float value) {
      return static_cast<Uint8>(
          std::clamp(std::isfinite(value) ? value : 0.0f, 0.0f, 1.0f) * 255.0f);
    };
    return SDL_Color{.r = toByte(m_red), .g = toByte(m_green),
                     .b = toByte(m_blue), .a = toByte(m_alpha)};
  }

  static constexpr Color black() { return Color(0.0F, 0.0F, 0.0F); }
  static constexpr Color white() { return Color(1.0F, 1.0F, 1.0F); }
  static constexpr Color error() { return Color(1.0F, 0.0F, 0.0F); }
  static constexpr Color confirm() { return Color(0.0F, 1.0F, 0.0F); }
  static constexpr Color warn() { return Color(0.0F, 0.0F, 1.0F); }
  static constexpr Color hover() { return Color(0.1F, 0.36F, 0.2F); }

private:
  float m_red;
  float m_green;
  float m_blue;
  float m_alpha;
};
