#pragma once

#include "graphics.hpp"

#include <memory>
#include <string>

namespace dusk {

enum class VideoScale { Stretch, Contain, Cover };

// Owns a decoder, audio stream and GPU texture. Destroy before GraphicsContext.
class VideoPlayer {
public:
  explicit VideoPlayer(Device &device);
  ~VideoPlayer();
  VideoPlayer(const VideoPlayer &) = delete;
  VideoPlayer &operator=(const VideoPlayer &) = delete;

  bool open(const std::string &path);
  void play();
  void pause();
  void resume();
  void stop();
  bool seek(double seconds);
  void setLooping(bool enabled);
  void setVolume(float volume);

  // Call before starting a render pass on frame; never waits for a decoded frame.
  bool update(Frame &frame);
  void draw(Renderer &renderer, Target &target, Rect dst,
            VideoScale scale = VideoScale::Contain) const;

  bool isPlaying() const;
  bool isPaused() const;
  bool isFinished() const;
  bool hasFrame() const;
  double getPosition() const;
  double getDuration() const;
  int getWidth() const;
  int getHeight() const;

private:
  struct Impl;
  std::unique_ptr<Impl> m;
};

} // namespace dusk
