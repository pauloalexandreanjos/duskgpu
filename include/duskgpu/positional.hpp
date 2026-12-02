#pragma once

namespace dusk {
struct Pos {
  float x, y;
};

struct Size {
  float w, h;
};

using Vel = Pos; 

struct Rect {
  Rect() = default;
  Rect(float x, float y, float w, float h): x(x), y(y), w(w), h(h) {}
  Rect(Pos pos, Size size): x(pos.x), y(pos.y), w(size.w), h(size.h) {}
  float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
  Rect& operator+=(const Rect& other) {
    x += other.x;
    y += other.y;
    w += other.w;
    h += other.h;

    return *this;
  }

  Pos pos() const {
    return { x, y };
  }

  Size size() const {
    return { w, h };
  }
};

} // namespace dusk
