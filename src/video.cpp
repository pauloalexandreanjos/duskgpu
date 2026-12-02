#include "video.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <vector>

namespace dusk {
namespace {
using Clock = std::chrono::steady_clock;
struct VideoFrame {
  double pts = 0;
  int width = 0, height = 0;
  std::vector<uint8_t> rgba;
};

AVCodecContext *openDecoder(AVFormatContext *format, int index) {
  const AVCodec *codec = avcodec_find_decoder(format->streams[index]->codecpar->codec_id);
  if (!codec) return nullptr;
  AVCodecContext *ctx = avcodec_alloc_context3(codec);
  if (!ctx) return nullptr;
  if (avcodec_parameters_to_context(ctx, format->streams[index]->codecpar) < 0 ||
      avcodec_open2(ctx, codec, nullptr) < 0) {
    avcodec_free_context(&ctx);
  }
  return ctx;
}
} // namespace

struct VideoPlayer::Impl {
  explicit Impl(Device &d) : device(d) {}
  ~Impl() { close(); }

  Device &device;
  AVFormatContext *format = nullptr;
  AVCodecContext *video = nullptr, *audio = nullptr;
  SwsContext *sws = nullptr;
  SwrContext *swr = nullptr;
  SDL_AudioStream *audioStream = nullptr;
  int videoIndex = -1, audioIndex = -1;
  int width = 0, height = 0;
  double duration = 0;
  SDL_GPUTexture *gpuTexture = nullptr;
  SDL_GPUTransferBuffer *transfer = nullptr;
  Texture texture;
  int textureWidth = 0, textureHeight = 0;
  std::thread worker;
  mutable std::mutex mutex;
  std::condition_variable cv;
  std::deque<VideoFrame> queue;
  static constexpr size_t capacity = 6;
  bool playing = false, paused = false, finished = false, eof = false;
  bool quit = false, pendingSeek = false, looping = false;
  double seekTo = 0, basePosition = 0;
  uint64_t generation = 0;
  Clock::time_point start = Clock::now();
  float volume = 1.0f;
  double decodeFrom = 0; // Worker-owned presentation cutoff after a seek.
  std::atomic<bool> displayed{false};
  bool audioInitialized = false;

  double positionLocked() const {
    if (!playing || paused) return basePosition;
    const double elapsed = std::chrono::duration<double>(Clock::now() - start).count();
    return duration > 0 ? std::min(duration, basePosition + elapsed) : basePosition + elapsed;
  }

  void stop() {
    {
      std::lock_guard lock(mutex);
      quit = true;
      playing = false;
      paused = false;
      cv.notify_all();
    }
    if (worker.joinable()) worker.join();
    {
      std::lock_guard lock(mutex);
      queue.clear();
      basePosition = 0;
      pendingSeek = false;
      eof = finished = false;
      ++generation;
      displayed = false;
    }
    if (audioStream) {
      SDL_PauseAudioStreamDevice(audioStream);
      SDL_ClearAudioStream(audioStream);
    }
  }

  void close() {
    stop();
    if (gpuTexture && device.pointer()) SDL_ReleaseGPUTexture(device.pointer(), gpuTexture);
    if (transfer && device.pointer()) SDL_ReleaseGPUTransferBuffer(device.pointer(), transfer);
    gpuTexture = nullptr;
    transfer = nullptr;
    texture = {};
    textureWidth = textureHeight = 0;
    if (audioStream) SDL_DestroyAudioStream(audioStream);
    audioStream = nullptr;
    if (audioInitialized) SDL_QuitSubSystem(SDL_INIT_AUDIO);
    audioInitialized = false;
    swr_free(&swr);
    sws_freeContext(sws);
    sws = nullptr;
    avcodec_free_context(&audio);
    avcodec_free_context(&video);
    avformat_close_input(&format);
    videoIndex = audioIndex = -1;
    width = height = 0;
    duration = 0;
  }

  bool open(const std::string &path) {
    close();
    if (avformat_open_input(&format, path.c_str(), nullptr, nullptr) < 0 ||
        avformat_find_stream_info(format, nullptr) < 0) {
      SDL_Log("Could not open video: %s", path.c_str());
      close();
      return false;
    }
    videoIndex = av_find_best_stream(format, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (videoIndex < 0 || !(video = openDecoder(format, videoIndex))) {
      SDL_Log("No supported video stream: %s", path.c_str());
      close();
      return false;
    }
    width = video->width;
    height = video->height;
    duration = format->duration != AV_NOPTS_VALUE
                   ? std::max(0.0, format->duration / static_cast<double>(AV_TIME_BASE)) : 0;
    audioIndex = av_find_best_stream(format, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    if (audioIndex >= 0) {
      audio = openDecoder(format, audioIndex);
      if (audio) {
        audioInitialized = SDL_InitSubSystem(SDL_INIT_AUDIO);
        SDL_AudioSpec spec{SDL_AUDIO_F32, 2, audio->sample_rate};
        if (audioInitialized) audioStream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (audioStream) {
          AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
          if (swr_alloc_set_opts2(&swr, &stereo, AV_SAMPLE_FMT_FLT, audio->sample_rate,
                                  &audio->ch_layout, audio->sample_fmt, audio->sample_rate, 0, nullptr) < 0 ||
              swr_init(swr) < 0) {
            swr_free(&swr);
            SDL_DestroyAudioStream(audioStream);
            audioStream = nullptr;
          } else {
            SDL_SetAudioStreamGain(audioStream, volume);
          }
        }
      }
    }
    if (width <= 0 || height <= 0) {
      close();
      return false;
    }
    return true;
  }

  void doSeek(double seconds) {
    int64_t timestamp = static_cast<int64_t>(seconds * AV_TIME_BASE);
    if (format->start_time != AV_NOPTS_VALUE) timestamp += format->start_time;
    if (av_seek_frame(format, -1, timestamp, AVSEEK_FLAG_BACKWARD) >= 0) {
      decodeFrom = seconds;
      avcodec_flush_buffers(video);
      if (audio) avcodec_flush_buffers(audio);
      if (swr) {
        swr_close(swr);
        swr_init(swr);
      }
      if (audioStream) SDL_ClearAudioStream(audioStream);
    } else {
      SDL_Log("Video seek failed at %.2f s", seconds);
    }
  }

  void run() {
    AVPacket *packet = av_packet_alloc();
    AVFrame *decoded = av_frame_alloc();
    if (!packet || !decoded) {
      av_packet_free(&packet);
      av_frame_free(&decoded);
      return;
    }
    bool flushing = false;
    while (true) {
      uint64_t epoch;
      {
        std::unique_lock lock(mutex);
        cv.wait(lock, [&] { return quit || pendingSeek || (!paused && queue.size() < capacity); });
        if (quit) break;
        if (pendingSeek) {
          const double target = seekTo;
          pendingSeek = false;
          lock.unlock();
          doSeek(target);
          flushing = false;
          continue;
        }
        epoch = generation;
      }
      int result = av_read_frame(format, packet);
      if (result < 0) {
        if (!flushing) {
          avcodec_send_packet(video, nullptr);
          if (audio && audioStream && swr) {
            avcodec_send_packet(audio, nullptr);
            drainAudio(decoded, epoch);
          }
          flushing = true;
        }
        drainVideo(decoded, epoch);
        std::unique_lock lock(mutex);
        eof = true;
        cv.wait(lock, [&] {
          return quit || pendingSeek ||
                 (looping && queue.empty() && positionLocked() >= duration);
        });
        if (looping && !quit && !pendingSeek) {
          ++generation;
          basePosition = 0;
          start = Clock::now();
          pendingSeek = true;
          seekTo = 0;
          eof = false;
          finished = false;
          displayed = false;
        }
        continue;
      }
      {
        std::lock_guard lock(mutex);
        if (pendingSeek || epoch != generation) {
          av_packet_unref(packet);
          continue;
        }
      }
      if (packet->stream_index == videoIndex) {
        int sent = avcodec_send_packet(video, packet);
        if (sent == AVERROR(EAGAIN)) {
          drainVideo(decoded, epoch);
          sent = avcodec_send_packet(video, packet);
        }
        if (sent >= 0) drainVideo(decoded, epoch);
      } else if (audio && audioStream && swr && packet->stream_index == audioIndex) {
        int sent = avcodec_send_packet(audio, packet);
        if (sent == AVERROR(EAGAIN)) {
          drainAudio(decoded, epoch);
          sent = avcodec_send_packet(audio, packet);
        }
        if (sent >= 0) drainAudio(decoded, epoch);
      }
      av_packet_unref(packet);
    }
    av_packet_free(&packet);
    av_frame_free(&decoded);
  }

  void drainVideo(AVFrame *decoded, uint64_t epoch) {
    while (avcodec_receive_frame(video, decoded) == 0) {
      if (decoded->width <= 0 || decoded->height <= 0) {
        av_frame_unref(decoded);
        continue;
      }
      VideoFrame frame;
      frame.width = decoded->width;
      frame.height = decoded->height;
      const int64_t pts = decoded->best_effort_timestamp;
      const double formatStart = format->start_time == AV_NOPTS_VALUE ? 0 :
          format->start_time / static_cast<double>(AV_TIME_BASE);
      frame.pts = pts == AV_NOPTS_VALUE ? 0 :
          std::max(0.0, pts * av_q2d(format->streams[videoIndex]->time_base) - formatStart);
      if (frame.pts + 0.001 < decodeFrom) {
        av_frame_unref(decoded);
        continue;
      }
      const int bytes = av_image_get_buffer_size(AV_PIX_FMT_RGBA, frame.width,
                                                 frame.height, 1);
      if (bytes <= 0) {
        av_frame_unref(decoded);
        continue;
      }
      frame.rgba.resize(static_cast<size_t>(bytes));
      sws = sws_getCachedContext(sws, frame.width, frame.height,
                                 static_cast<AVPixelFormat>(decoded->format), frame.width,
                                 frame.height, AV_PIX_FMT_RGBA, SWS_BILINEAR,
                                 nullptr, nullptr, nullptr);
      if (sws) {
        uint8_t *dst[] = {frame.rgba.data()};
        int stride[] = {frame.width * 4};
        if (sws_scale(sws, decoded->data, decoded->linesize, 0,
                      frame.height, dst, stride) > 0) {
          std::unique_lock lock(mutex);
          cv.wait(lock, [&] { return quit || pendingSeek || epoch != generation || queue.size() < capacity; });
          if (!quit && !pendingSeek && epoch == generation) queue.push_back(std::move(frame));
        }
      }
      av_frame_unref(decoded);
      {
        std::lock_guard lock(mutex);
        if (quit || pendingSeek || epoch != generation) break;
      }
    }
  }

  void drainAudio(AVFrame *decoded, uint64_t epoch) {
    while (avcodec_receive_frame(audio, decoded) == 0) {
      const int count = swr_get_out_samples(swr, decoded->nb_samples);
      if (count > 0) {
        std::vector<float> pcm(static_cast<size_t>(count) * 2);
        uint8_t *out[] = {reinterpret_cast<uint8_t *>(pcm.data())};
        int produced = swr_convert(swr, out, count,
                                   const_cast<const uint8_t **>(decoded->extended_data),
                                   decoded->nb_samples);
        if (produced > 0) {
          int skip = 0;
          if (decoded->best_effort_timestamp != AV_NOPTS_VALUE) {
            const double formatStart = format->start_time == AV_NOPTS_VALUE ? 0 :
                format->start_time / static_cast<double>(AV_TIME_BASE);
            const double pts = decoded->best_effort_timestamp *
                av_q2d(format->streams[audioIndex]->time_base) - formatStart;
            skip = static_cast<int>(std::clamp(
                std::ceil((decodeFrom - pts) * audio->sample_rate),
                0.0, static_cast<double>(produced)));
          }
          // Keep audio buffering bounded. Video frame queue backpressure also limits demuxing.
          std::lock_guard lock(mutex);
          if (!pendingSeek && epoch == generation &&
              SDL_GetAudioStreamQueued(audioStream) < audio->sample_rate * 2 * 4) {
            if (skip < produced) SDL_PutAudioStreamData(audioStream, pcm.data() + skip * 2,
                                                        (produced - skip) * 2 * sizeof(float));
          }
        }
      }
      av_frame_unref(decoded);
    }
  }

  bool upload(Frame &frame, const VideoFrame &decoded) {
    SDL_GPUDevice *gpu = device.pointer();
    if (!gpu) return false;
    if (!gpuTexture || textureWidth != decoded.width || textureHeight != decoded.height) {
      SDL_GPUTextureCreateInfo info{};
      info.type = SDL_GPU_TEXTURETYPE_2D;
      info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
      info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
      info.width = decoded.width;
      info.height = decoded.height;
      info.layer_count_or_depth = 1;
      info.num_levels = 1;
      SDL_GPUTexture *created = SDL_CreateGPUTexture(gpu, &info);
      if (!created) return false;
      if (gpuTexture) SDL_ReleaseGPUTexture(gpu, gpuTexture);
      if (transfer) SDL_ReleaseGPUTransferBuffer(gpu, transfer);
      gpuTexture = created;
      transfer = nullptr;
      textureWidth = decoded.width;
      textureHeight = decoded.height;
      texture = Texture(gpuTexture, textureWidth, textureHeight);
    }
    if (!transfer) {
      SDL_GPUTransferBufferCreateInfo info{};
      info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
      info.size = decoded.rgba.size();
      transfer = SDL_CreateGPUTransferBuffer(gpu, &info);
      if (!transfer) return false;
    }
    void *mapped = SDL_MapGPUTransferBuffer(gpu, transfer, true);
    if (!mapped) return false;
    std::memcpy(mapped, decoded.rgba.data(), decoded.rgba.size());
    SDL_UnmapGPUTransferBuffer(gpu, transfer);
    SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(frame.getCommandBuffer());
    if (!pass) return false;
    SDL_GPUTextureTransferInfo source{};
    source.transfer_buffer = transfer;
    SDL_GPUTextureRegion region{};
    region.texture = gpuTexture;
    region.w = decoded.width;
    region.h = decoded.height;
    region.d = 1;
    SDL_UploadToGPUTexture(pass, &source, &region, true);
    SDL_EndGPUCopyPass(pass);
    return true;
  }
};

VideoPlayer::VideoPlayer(Device &device) : m(std::make_unique<Impl>(device)) {}
VideoPlayer::~VideoPlayer() = default;
bool VideoPlayer::open(const std::string &path) { return m->open(path); }
void VideoPlayer::play() {
  if (!m->video) return;
  if (m->paused) { resume(); return; }
  if (m->worker.joinable()) return;
  {
    std::lock_guard lock(m->mutex);
    m->quit = false;
    m->playing = true;
    m->finished = false;
    m->basePosition = 0;
    m->start = Clock::now();
    m->pendingSeek = true;
    m->seekTo = 0;
    m->displayed = false;
  }
  if (m->audioStream) SDL_ResumeAudioStreamDevice(m->audioStream);
  m->worker = std::thread([this] { m->run(); });
}
void VideoPlayer::pause() {
  std::lock_guard lock(m->mutex);
  if (!m->playing || m->paused) return;
  m->basePosition = m->positionLocked();
  m->paused = true;
  if (m->audioStream) SDL_PauseAudioStreamDevice(m->audioStream);
}
void VideoPlayer::resume() {
  std::lock_guard lock(m->mutex);
  if (!m->playing || !m->paused) return;
  m->start = Clock::now();
  m->paused = false;
  m->cv.notify_all();
  if (m->audioStream) SDL_ResumeAudioStreamDevice(m->audioStream);
}
void VideoPlayer::stop() { m->stop(); }
bool VideoPlayer::seek(double seconds) {
  if (!m->video || seconds < 0 || (m->duration > 0 && seconds > m->duration)) return false;
  std::lock_guard lock(m->mutex);
  m->queue.clear();
  ++m->generation;
  m->basePosition = seconds;
  m->start = Clock::now();
  m->seekTo = seconds;
  m->pendingSeek = true;
  m->eof = m->finished = false;
  m->displayed = false;
  m->cv.notify_all();
  if (m->audioStream) SDL_ClearAudioStream(m->audioStream);
  return true;
}
void VideoPlayer::setLooping(bool value) {
  std::lock_guard lock(m->mutex);
  m->looping = value;
  m->cv.notify_all();
}
void VideoPlayer::setVolume(float value) {
  m->volume = std::clamp(value, 0.0f, 1.0f);
  if (m->audioStream) SDL_SetAudioStreamGain(m->audioStream, m->volume);
}
bool VideoPlayer::update(Frame &frame) {
  VideoFrame selected;
  bool hasFrame = false;
  {
    std::lock_guard lock(m->mutex);
    if (!m->playing || m->paused) return true;
    const double pos = m->positionLocked();
    while (!m->queue.empty() && m->queue.front().pts <= pos + 0.015) {
      selected = std::move(m->queue.front());
      m->queue.pop_front();
      hasFrame = true;
    }
    if (m->eof && m->queue.empty() && pos >= m->duration) m->finished = true;
    m->cv.notify_all();
  }
  if (!hasFrame) return true;
  if (!m->upload(frame, selected)) return false;
  m->displayed = true;
  return true;
}
void VideoPlayer::draw(Renderer &renderer, Target &target, Rect dst, VideoScale scale) const {
  if (!m->gpuTexture || !m->displayed || dst.w <= 0 || dst.h <= 0) return;
  Rect src(0, 0, static_cast<float>(m->textureWidth), static_cast<float>(m->textureHeight));
  const float sourceAspect = src.w / src.h;
  const float targetAspect = dst.w / dst.h;
  if (scale == VideoScale::Contain) {
    if (sourceAspect > targetAspect) {
      const float h = dst.w / sourceAspect;
      dst.y += (dst.h - h) * 0.5f;
      dst.h = h;
    } else {
      const float w = dst.h * sourceAspect;
      dst.x += (dst.w - w) * 0.5f;
      dst.w = w;
    }
  } else if (scale == VideoScale::Cover) {
    if (sourceAspect > targetAspect) {
      const float w = src.h * targetAspect;
      src.x = (src.w - w) * 0.5f;
      src.w = w;
    } else {
      const float h = src.w / targetAspect;
      src.y = (src.h - h) * 0.5f;
      src.h = h;
    }
  }
  renderer.drawTexture(target, m->texture, src, dst);
}
bool VideoPlayer::isPlaying() const { std::lock_guard lock(m->mutex); return m->playing && !m->paused && !m->finished; }
bool VideoPlayer::isPaused() const { std::lock_guard lock(m->mutex); return m->paused; }
bool VideoPlayer::isFinished() const { std::lock_guard lock(m->mutex); return m->finished; }
bool VideoPlayer::hasFrame() const { return m->displayed; }
double VideoPlayer::getPosition() const { std::lock_guard lock(m->mutex); return m->positionLocked(); }
double VideoPlayer::getDuration() const { return m->duration; }
int VideoPlayer::getWidth() const { return m->width; }
int VideoPlayer::getHeight() const { return m->height; }

} // namespace dusk
