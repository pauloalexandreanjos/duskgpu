#include "graphics.hpp"
#include "third_party/xxhash64.h"
#include <SDL3/SDL_process.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <limits>
#include <utility>
#include <unordered_map>

namespace dusk {
namespace {
struct QuadUniforms {
  float vertices[4][4]{};
  float screenSize[2]{};
  float padding[2]{};
};
static_assert(sizeof(QuadUniforms) == 80);

struct alignas(16) AdditiveUniforms {
  float intensity = 1.0f;
};
static_assert(sizeof(AdditiveUniforms) == 16);

struct alignas(16) HSVUniforms {
  float hue;
  float saturation;
  float value;
};
static_assert(sizeof(HSVUniforms) == 16);

struct alignas(16) OpacityUniforms {
  float opacity;
};
static_assert(sizeof(OpacityUniforms) == 16);

bool validHSV(float hueDegrees, float saturation, float value) {
  return std::isfinite(hueDegrees) && std::isfinite(saturation) &&
         std::isfinite(value) && saturation >= 0.0f && value >= 0.0f;
}
} // namespace

bool SDLInitializer::updateShaders(
    const std::filesystem::path &requestedShaderDirectory) {
  namespace fs = std::filesystem;

  fs::path shaderDirectory = requestedShaderDirectory;
  if (shaderDirectory.empty()) {
    // Keep the existing convenience behavior when callers omit the path.
    for (const fs::path &candidate :
         {fs::path("shaders"), fs::path("../../shaders")}) {
      if (fs::is_directory(candidate / "frag" / "src") &&
          fs::is_directory(candidate / "vert" / "src")) {
        shaderDirectory = candidate;
        break;
      }
    }
  }
  if (!fs::is_directory(shaderDirectory / "frag" / "src") ||
      !fs::is_directory(shaderDirectory / "vert" / "src")) {
    SDL_Log("Shader directory '%s' must contain frag/src and vert/src",
            shaderDirectory.string().c_str());
    return false;
  }

  const fs::path signaturesPath = shaderDirectory / "signatures";
  std::unordered_map<std::string, uint64_t> signatures;
  {
    std::ifstream signaturesFile(signaturesPath);
    std::string line;
    while (std::getline(signaturesFile, line)) {
      const auto separator = line.find('=');
      if (separator == std::string::npos || separator == 0 ||
          separator + 1 == line.size())
        continue;
      try {
        signatures[line.substr(0, separator)] =
            std::stoull(line.substr(separator + 1), nullptr, 16);
      } catch (const std::exception &) {
        // An invalid entry is treated as a changed shader and repaired below.
      }
    }
  }

  std::unordered_map<std::string, uint64_t> updatedSignatures;
  for (const char *stage : {"frag", "vert"}) {
    const fs::path sourceDirectory = shaderDirectory / stage / "src";
    for (const fs::directory_entry &entry :
         fs::directory_iterator(sourceDirectory)) {
      if (!entry.is_regular_file())
        continue;

      const fs::path sourcePath = entry.path();
      const std::string filename = sourcePath.filename().string();
      const std::string signatureKey = std::string(stage) + '/' + filename;
      std::ifstream sourceFile(sourcePath, std::ios::binary);
      if (!sourceFile) {
        SDL_Log("Failed to read shader source: %s",
                sourcePath.string().c_str());
        return false;
      }
      const std::string source((std::istreambuf_iterator<char>(sourceFile)),
                               std::istreambuf_iterator<char>());
      const uint64_t hash = XXHash64::hash(source.data(), source.size(), 0);
      const fs::path outputPath = shaderDirectory / stage / (filename + ".spv");

      const auto previous = signatures.find(signatureKey);
      if (previous == signatures.end() || previous->second != hash ||
          !fs::exists(outputPath)) {
        const std::string sourceName = sourcePath.string();
        const std::string outputName = outputPath.string();
        const char *arguments[] = {"glslc", sourceName.c_str(), "-o",
                                   outputName.c_str(), nullptr};
        std::cout << "Compiling " << stage << " shader " << filename << " ... ";
        SDL_Process *process = SDL_CreateProcess(arguments, false);
        int exitCode = -1;
        const bool succeeded = process &&
                               SDL_WaitProcess(process, true, &exitCode) &&
                               exitCode == 0;
        if (process) {
          SDL_DestroyProcess(process);
        }
        if (!succeeded) {
          SDL_Log("Shader compiler failed for %s (exit code %d): %s",
                  sourceName.c_str(), exitCode, SDL_GetError());
          std::cout << "FAILED!\n";
          return false;
        }
        std::cout << "OK!\n";
      }
      updatedSignatures[signatureKey] = hash;
    }
  }

  std::ofstream signaturesFile(signaturesPath, std::ios::trunc);
  if (!signaturesFile) {
    SDL_Log("Failed to write shader signatures: %s",
            signaturesPath.string().c_str());
    return false;
  }
  for (const auto &[filename, hash] : updatedSignatures) {
    signaturesFile << filename << '=' << std::hex << std::setw(16)
                   << std::setfill('0') << hash << '\n';
  }
  if (!signaturesFile) {
    SDL_Log("Failed while writing shader signatures: %s",
            signaturesPath.string().c_str());
    return false;
  }
  return true;
}

static std::vector<Uint8> LoadFile(const std::string &filename) {
  std::ifstream file(filename, std::ios::binary | std::ios::ate);

  if (!file) {
    SDL_Log("Failed to open file: %s", filename.c_str());
    return {};
  }

  const std::streamsize size = file.tellg();

  if (size <= 0)
    return {};

  std::vector<Uint8> data(static_cast<size_t>(size));

  file.seekg(0);
  if (!file.read(reinterpret_cast<char *>(data.data()), size)) {
    SDL_Log("Failed to read file: %s", filename.c_str());
    return {};
  }

  return data;
}

Window::Window(Window &&other) noexcept
    : m_window(std::exchange(other.m_window, nullptr)),
      m_title(std::move(other.m_title)) {}

Window &Window::operator=(Window &&other) noexcept {
  if (this != &other) {
    destroy();
    m_window = std::exchange(other.m_window, nullptr);
    m_title = std::move(other.m_title);
  }
  return *this;
}

bool Window::init(int width, int height) {
  if (m_window) {
    SDL_Log("Window is already initialized");
    return false;
  }
  if (width <= 0 || height <= 0) {
    SDL_Log("Window dimensions must be positive (received %d x %d)", width,
            height);
    return false;
  }

  m_window = SDL_CreateWindow("DuskUI Test Application", width, height, 0);
  if (m_window == nullptr) {
    SDL_Log("Couldn't create window/renderer: %s", SDL_GetError());
    return false;
  }

  if (!SDL_SetWindowResizable(m_window, true)) {
    SDL_Log("Couldn't set resizable: %s", SDL_GetError());
    destroy();
    return false;
  }

  return true;
}

void Window::destroy() {
  if (m_window) {
    SDL_DestroyWindow(m_window);
    m_window = nullptr;
  }
}

SDL_Window *Window::pointer() { return m_window; }

void Window::setWindowTitle(std::string_view title) {
  m_title = title;
  if (m_window) {
    SDL_SetWindowTitle(m_window, m_title.c_str());
  }
}

bool Device::init() {
  if (m_SDLdevice) {
    SDL_Log("GPU device is already initialized");
    return false;
  }

#ifndef NDEBUG
  constexpr bool gpuDebugMode = true;
#else
  constexpr bool gpuDebugMode = false;
#endif
  m_SDLdevice =
      SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, gpuDebugMode, "vulkan");
  if (m_SDLdevice == nullptr) {
    SDL_Log("Couldn't create GPU device: %s", SDL_GetError());
    return false;
  }

  SDL_Log("GPU backend: %s", SDL_GetGPUDeviceDriver(m_SDLdevice));
  return true;
}

WindowId Device::createWindow(int width, int height) {
  if (!m_SDLdevice || width <= 0 || height <= 0) {
    SDL_Log("Cannot create window without a GPU device and positive size");
    return INVALID_WINDOW_ID;
  }
  if (m_windows.size() > static_cast<std::size_t>(std::numeric_limits<WindowId>::max())) {
    SDL_Log("Too many GPU windows");
    return INVALID_WINDOW_ID;
  }

  WindowId windowIndex = static_cast<WindowId>(m_windows.size());
  m_windows.emplace_back();

  Window &window = m_windows.at(windowIndex);
  if (!window.init(width, height)) {
    m_windows.pop_back();
    return INVALID_WINDOW_ID;
  }

  if (!SDL_ClaimWindowForGPUDevice(m_SDLdevice, window.pointer())) {
    SDL_Log("SDL_ClaimWindowForGPUDevice failed: %s", SDL_GetError());
    window.destroy();
    m_windows.pop_back();
    return INVALID_WINDOW_ID;
  }

  if (!SDL_SetGPUSwapchainParameters(m_SDLdevice, window.pointer(),
                                     SDL_GPU_SWAPCHAINCOMPOSITION_SDR,
                                     SDL_GPU_PRESENTMODE_IMMEDIATE)) {
    SDL_Log("SDL_SetGPUSwapchainParameters failed: %s", SDL_GetError());
    SDL_ReleaseWindowFromGPUDevice(m_SDLdevice, window.pointer());
    window.destroy();
    m_windows.pop_back();
    return INVALID_WINDOW_ID;
  }

  return windowIndex;
}

void Device::destroy() {
  if (m_SDLdevice) {
    std::for_each(m_windows.begin(), m_windows.end(), [this](Window &window) {
      if (window.pointer()) {
        SDL_ReleaseWindowFromGPUDevice(m_SDLdevice, window.pointer());
      }
      window.destroy();
    });
    m_windows.clear();

    SDL_DestroyGPUDevice(m_SDLdevice);
    m_SDLdevice = nullptr;
  }
}

SDL_GPUDevice *Device::pointer() { return m_SDLdevice; }

SDL_GPUTextureFormat Device::getSwapchainTextureFormat() {
  return SDL_GetGPUSwapchainTextureFormat(m_SDLdevice,
                                          m_windows.at(0).pointer());
}

Window &Device::getWindow(WindowId id) { return m_windows.at(id); }

bool Renderer::init(Device &device, WindowId windowId,
                    const std::filesystem::path &shaderDirectory) {
  m_device = &device;
  m_windowId = windowId;

  m_shaderManager.init(device, shaderDirectory)
      .loadVertex("position", "vert/position.vert.spv", 0, 0, 0, 1)
      .loadVertex("fullscreen", "vert/texture.vert.spv", 0, 0, 0, 0)
      .loadVertex("rect", "vert/rect.vert.spv", 0, 0, 0, 1)
      .loadVertex("quad", "vert/quad.vert.spv", 0, 0, 0, 1)
      .loadVertex("text", "vert/position.vert.spv", 0, 0, 0, 1)
      .loadVertex("glyph", "vert/glyph.vert.spv", 0, 0, 0, 1)
      .loadFragment("default", "frag/texture.frag.spv", 1, 0, 0, 0)
      .loadFragment("hsv", "frag/hsv.frag.spv", 1, 0, 0, 1)
      .loadFragment("opacity", "frag/opacity.frag.spv", 1, 0, 0, 1)
      .loadFragment("threshold", "frag/threshold.frag.spv", 1, 0, 0, 0)
      .loadFragment("blurX", "frag/blurX.frag.spv", 1, 0, 0, 1)
      .loadFragment("blurY", "frag/blurY.frag.spv", 1, 0, 0, 1)
      .loadFragment("composition", "frag/composition.frag.spv", 2, 0, 0, 0)
      .loadFragment("circle", "frag/circle.frag.spv", 1, 0, 0, 0)
      .loadFragment("glyph", "frag/glyph.frag.spv", 1, 0, 0, 1)
      .loadFragment("solid", "frag/solid.frag.spv", 0, 0, 0, 1)
      .loadFragment("radial-light", "frag/radial_light.frag.spv", 0, 0, 0, 1)
      .loadFragment("light-composite", "frag/light_composite.frag.spv", 1, 0,
                    0, 1);

  if (!m_shaderManager.ready()) {
    return false;
  }

  if (!m_pipeline.init(device, m_shaderManager, "fullscreen", "default")) {
    return false;
  }

  if (!m_pipelineAdditive.init(device, m_shaderManager, "fullscreen",
                               "light-composite",
                               SDL_GPU_BLENDFACTOR_ONE,
                               SDL_GPU_BLENDFACTOR_ONE)) {
    return false;
  }

  if (!m_pipelinePositionAdditive.init(device, m_shaderManager, "position",
                                       "light-composite",
                                       SDL_GPU_BLENDFACTOR_ONE,
                                       SDL_GPU_BLENDFACTOR_ONE)) {
    return false;
  }

  if (!m_pipelineHSV.init(device, m_shaderManager, "fullscreen", "hsv")) {
    return false;
  }

  if (!m_pipelinePositionHSV.init(device, m_shaderManager, "position", "hsv")) {
    return false;
  }

  if (!m_pipelineOpacity.init(device, m_shaderManager, "position", "opacity")) {
    return false;
  }

  if (!m_pipelinePosition.init(device, m_shaderManager, "position",
                               "default")) {
    return false;
  }

  if (!m_pipelineCircle.init(device, m_shaderManager, "position", "circle")) {
    return false;
  }

  if (!m_pipelineRect.init(device, m_shaderManager, "rect", "solid")) {
    return false;
  }

  if (!m_pipelineQuad.init(device, m_shaderManager, "quad", "solid") ||
      !m_pipelineRadialLight.init(device, m_shaderManager, "position",
                                  "radial-light")) {
    return false;
  }

  if (!m_pipelineText.init(device, m_shaderManager, "position", "default")) {
    return false;
  }

  if (!m_pipelineGlyph.init(device, m_shaderManager, "glyph", "glyph")) {
    return false;
  }

  // Bloom pipelines
  if (!m_pipelineThreshold.init(device, m_shaderManager, "fullscreen",
                                "threshold") ||
      !m_pipelineBlurX.init(device, m_shaderManager, "fullscreen", "blurX") ||
      !m_pipelineBlurY.init(device, m_shaderManager, "fullscreen", "blurY") ||
      !m_pipelineComposition.init(device, m_shaderManager, "fullscreen",
                                  "composition")) {
    return false;
  }

  if (!m_sampler.init(device)) {
    return false;
  }

  if (!m_manager.init(device) || !m_textManager.init(device)) {
    return false;
  }

  return true;
}

void Renderer::destroy() {
  if (!m_device) {
    return;
  }

  m_textManager.destroy();
  m_spriteManager.clear();
  m_manager.destroy();

  m_sampler.destroy();
  m_pipeline.destroy();
  m_pipelineAdditive.destroy();
  m_pipelinePositionAdditive.destroy();
  m_pipelineHSV.destroy();
  m_pipelinePositionHSV.destroy();
  m_pipelineOpacity.destroy();
  m_pipelinePosition.destroy();
  m_pipelineRect.destroy();
  m_pipelineQuad.destroy();
  m_pipelineRadialLight.destroy();
  m_pipelineText.destroy();
  m_pipelineGlyph.destroy();
  m_pipelineThreshold.destroy();
  m_pipelineBlurX.destroy();
  m_pipelineBlurY.destroy();
  m_pipelineComposition.destroy();
  m_pipelineCircle.destroy();
  m_shaderManager.release();

  if (m_device && m_device->pointer()) {
    for (const CachedTarget &target : m_postProcessingTextures) {
      if (target.texture) {
        SDL_ReleaseGPUTexture(m_device->pointer(), target.texture);
      }
    }
  }
  m_postProcessingTextures.clear();
  m_device = nullptr;
  m_windowId = INVALID_WINDOW_ID;
}

std::optional<Frame> Renderer::begin() {
  if (!m_device || !m_device->pointer()) {
    SDL_Log("Renderer is not initialized");
    return std::nullopt;
  }
  for (CachedTarget &target : m_postProcessingTextures) {
    target.usedThisFrame = false;
  }

  SDL_GPUCommandBuffer *cmdBuffer =
      SDL_AcquireGPUCommandBuffer(m_device->pointer());

  if (!cmdBuffer) {
    SDL_Log("SDL_AcquireGPUCommandBuffer failed: %s", SDL_GetError());
    return std::nullopt; /* end the program, reporting failure to the OS. */
  }

  // --------------------------------------------------------
  // Get swapchain texture
  // --------------------------------------------------------

  SDL_GPUTexture *swapchainTexture = nullptr;

  Uint32 width = 0;
  Uint32 height = 0;

  if (!SDL_AcquireGPUSwapchainTexture(
          cmdBuffer, m_device->getWindow(m_windowId).pointer(),
          &swapchainTexture, &width, &height)) {
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                 "SDL_AcquireGPUSwapchainTexture failed: %s",
                 SDL_GetError());

    SDL_CancelGPUCommandBuffer(cmdBuffer);

    return std::nullopt; /* end the program, reporting failure to the OS. */
  }

  // No image is available while the window is minimized or frames are in flight.
  if (!swapchainTexture) {
    SDL_CancelGPUCommandBuffer(cmdBuffer);
    return std::nullopt;
  }

  return std::make_optional<Frame>(cmdBuffer, swapchainTexture, width, height);
}

void Renderer::changeWindowTitle(const std::string &title) {
  m_device->getWindow(m_windowId).setWindowTitle(title);
}

bool Renderer::render(Frame &frame) {
  if (!frame.submit()) {
    SDL_Log("SDL_SubmitGPUCommandBuffer failed: %s", SDL_GetError());
    return false;
  }
  return true;
}

TargetCreateResult Renderer::createPostProcessingTarget(Frame &frame, int width,
                                                        int height) {
  if (!m_device || !m_device->pointer() || width <= 0 || height <= 0) {
    SDL_Log("Post-processing targets require a GPU device and positive size");
    return TargetCreateResult(INVALID_TARGET_ID, true);
  }

  auto texture = acquirePostProcessingTexture(width, height);
  if (!texture) {
    SDL_Log("Failed to create empty post-processing texture: %s",
            SDL_GetError());
    return TargetCreateResult(INVALID_TARGET_ID, true);
  }

  const PostProcessingTargetID id =
      frame.createPostProcesingTarget(texture, width, height);
  if (id == INVALID_TARGET_ID) {
    return TargetCreateResult(INVALID_TARGET_ID, true);
  }
  return TargetCreateResult(id, false);
}

SDL_GPUTexture *Renderer::acquirePostProcessingTexture(int width, int height) {
  for (CachedTarget &target : m_postProcessingTextures) {
    if (!target.usedThisFrame && target.width == width &&
        target.height == height) {
      target.usedThisFrame = true;
      return target.texture;
    }
  }

  SDL_GPUTexture *texture =
      createPostProcessing(m_device->pointer(), width, height);
  if (!texture) {
    return nullptr;
  }

  m_postProcessingTextures.push_back(
      CachedTarget{texture, width, height, true});
  return texture;
}

void Renderer::drawTextureFullscreen(Target &target, const Texture &source) {

  SDL_GPURenderPass *renderPass = target.getRenderPass();

  SDL_BindGPUGraphicsPipeline(renderPass, m_pipeline.getPipeline());

  SDL_GPUTextureSamplerBinding textureBinding{};

  textureBinding.texture = source.getTexture();
  textureBinding.sampler = m_sampler.getSampler();

  SDL_BindGPUFragmentSamplers(renderPass, 0, &textureBinding, 1);
  SDL_DrawGPUPrimitives(renderPass, 4, 1, 0, 0);
}

bool Renderer::drawTextureAdditive(Target &target, const Texture &source,
                                   float intensity) {
  SDL_GPURenderPass *renderPass = target.getRenderPass();
  if (!renderPass || !source.getTexture() || !std::isfinite(intensity) ||
      intensity < 0.0f) {
    SDL_Log("drawTextureAdditive requires an active pass, source texture, and "
            "nonnegative finite intensity");
    return false;
  }

  const AdditiveUniforms uniforms{intensity};
  SDL_PushGPUFragmentUniformData(target.getCommandBuffer(), 0, &uniforms,
                                 sizeof(uniforms));
  SDL_BindGPUGraphicsPipeline(renderPass, m_pipelineAdditive.getPipeline());
  SDL_GPUTextureSamplerBinding binding{};
  binding.texture = source.getTexture();
  binding.sampler = m_sampler.getSampler();
  SDL_BindGPUFragmentSamplers(renderPass, 0, &binding, 1);
  SDL_DrawGPUPrimitives(renderPass, 4, 1, 0, 0);
  return true;
}

bool Renderer::drawTextureAdditive(Target &target, const Texture &source,
                                   Rect src, Rect dst, float intensity) {
  if (!target.getRenderPass() || !target.getCommandBuffer() ||
      !source.getTexture() || !std::isfinite(intensity) || intensity < 0.0f ||
      dst.w <= 0.0f || dst.h <= 0.0f) {
    return false;
  }
  const AdditiveUniforms uniforms{intensity};
  SDL_PushGPUFragmentUniformData(target.getCommandBuffer(), 0, &uniforms,
                                sizeof(uniforms));
  drawTextureWithPipeline(target, source, src, dst, m_sampler.getSampler(),
                          m_pipelinePositionAdditive);
  return true;
}

void Renderer::drawGrayscale(Target &target, const Texture &source) {
  drawHSV(target, source, 0.0f, 0.0f, 1.0f);
}

void Renderer::drawGrayscale(Target &target, const Texture &source, Rect src,
                             Rect dst) {
  drawHSV(target, source, src, dst, 0.0f, 0.0f, 1.0f);
}

void Renderer::drawHSV(Target &target, const Texture &source, float hueDegrees,
                       float saturation, float value) {
  SDL_GPURenderPass *renderPass = target.getRenderPass();
  if (!renderPass || !target.getCommandBuffer() || !source.getTexture() ||
      !validHSV(hueDegrees, saturation, value)) {
    return;
  }

  const HSVUniforms uniforms{std::remainder(hueDegrees, 360.0f) / 360.0f,
                             saturation, value};
  SDL_PushGPUFragmentUniformData(target.getCommandBuffer(), 0, &uniforms,
                                 sizeof(uniforms));
  SDL_BindGPUGraphicsPipeline(renderPass, m_pipelineHSV.getPipeline());

  SDL_GPUTextureSamplerBinding textureBinding{};

  textureBinding.texture = source.getTexture();
  textureBinding.sampler = m_sampler.getSampler();

  SDL_BindGPUFragmentSamplers(renderPass, 0, &textureBinding, 1);
  SDL_DrawGPUPrimitives(renderPass, 4, 1, 0, 0);
}

void Renderer::drawHSV(Target &target, const Texture &source, Rect src, Rect dst,
                       float hueDegrees, float saturation, float value) {
  if (!target.getRenderPass() || !target.getCommandBuffer() ||
      !source.getTexture() || !validHSV(hueDegrees, saturation, value)) {
    return;
  }

  const HSVUniforms uniforms{std::remainder(hueDegrees, 360.0f) / 360.0f,
                             saturation, value};
  SDL_PushGPUFragmentUniformData(target.getCommandBuffer(), 0, &uniforms,
                                 sizeof(uniforms));
  drawTextureWithPipeline(target, source, src, dst, m_sampler.getSampler(),
                          m_pipelinePositionHSV);
}

void Renderer::drawTexture(Target &target, const Texture &texture, Rect src,
                           Rect dst) {
  drawTexture(target, texture, src, dst, m_sampler.getSampler());
}

void Renderer::drawTexture(Target &target, const Texture &texture, Rect src,
                           Rect dst, SamplerMode samplerMode) {
  drawTexture(target, texture, src, dst, m_sampler.getSampler(samplerMode));
}

void Renderer::drawTextureOpacity(Target &target, const Texture &texture,
                                  Rect src, Rect dst, float opacity) {
  drawTextureOpacity(target, texture, src, dst, opacity, m_sampler.getMode());
}

void Renderer::drawTextureOpacity(Target &target, const Texture &texture,
                                  Rect src, Rect dst, float opacity,
                                  SamplerMode samplerMode) {
  if (!target.getRenderPass() || !target.getCommandBuffer() ||
      !texture.getTexture() || !std::isfinite(opacity) || opacity <= 0.0f) {
    return;
  }
  const OpacityUniforms uniforms{std::clamp(opacity, 0.0f, 1.0f)};
  SDL_PushGPUFragmentUniformData(target.getCommandBuffer(), 0, &uniforms,
                                 sizeof(uniforms));
  drawTextureWithPipeline(target, texture, src, dst,
                          m_sampler.getSampler(samplerMode), m_pipelineOpacity);
}

void Renderer::drawTextureRotated(Target &target, const Texture &texture,
                                  Rect src, Rect dst, float angleDegrees) {
  drawTextureWithPipeline(target, texture, src, dst, m_sampler.getSampler(),
                          m_pipelinePosition, angleDegrees);
}

void Renderer::drawTextureRotated(Target &target, const Texture &texture,
                                  Rect src, Rect dst, float angleDegrees,
                                  SamplerMode samplerMode) {
  drawTextureWithPipeline(target, texture, src, dst,
                          m_sampler.getSampler(samplerMode),
                          m_pipelinePosition, angleDegrees);
}

void Renderer::drawTextureCircle(Target &target, const Texture &texture,
                                 Rect src, Rect dst) {
  drawTextureCircle(target, texture, src, dst, m_sampler.getMode());
}

void Renderer::drawTextureCircle(Target &target, const Texture &texture,
                                 Rect src, Rect dst,
                                 SamplerMode samplerMode) {
  drawTextureWithPipeline(target, texture, src, dst,
                          m_sampler.getSampler(samplerMode), m_pipelineCircle);
}

void Renderer::drawTexture(Target &target, const Texture &texture, Rect src,
                           Rect dst, SDL_GPUSampler *sampler) {

  drawTextureWithPipeline(target, texture, src, dst, sampler,
                          m_pipelinePosition);
}

void Renderer::drawTextureWithPipeline(Target &target, const Texture &texture,
                                       Rect src, Rect dst,
                                       SDL_GPUSampler *sampler,
                                       GraphicsPipeline &pipeline,
                                       float angleDegrees) {
  if (!target.getRenderPass() || !target.getCommandBuffer() ||
      !texture.getTexture() || dst.w <= 0.0f || dst.h <= 0.0f ||
      !std::isfinite(angleDegrees)) {
    return;
  }

  SpriteData spriteData{};

  spriteData.destRect[0] = dst.x;
  spriteData.destRect[1] = dst.y;
  spriteData.destRect[2] = dst.w;
  spriteData.destRect[3] = dst.h;
  spriteData.sourceRect[0] = src.x;
  spriteData.sourceRect[1] = src.y;
  spriteData.sourceRect[2] = src.w;
  spriteData.sourceRect[3] = src.h;
  spriteData.textureSize[0] = texture.getWidth();
  spriteData.textureSize[1] = texture.getHeight();

  spriteData.screenSize[0] = static_cast<float>(target.width());
  spriteData.screenSize[1] = static_cast<float>(target.height());
  spriteData.rotationDegrees = std::remainder(angleDegrees, 360.0f);

  SDL_PushGPUVertexUniformData(target.getCommandBuffer(), 0, &spriteData,
                               sizeof(spriteData));

  SDL_GPURenderPass *renderPass = target.getRenderPass();

  SDL_BindGPUGraphicsPipeline(renderPass, pipeline.getPipeline());

  SDL_GPUTextureSamplerBinding textureBinding{};

  textureBinding.texture = texture.getTexture();
  textureBinding.sampler = sampler;

  SDL_BindGPUFragmentSamplers(renderPass, 0, &textureBinding, 1);
  SDL_DrawGPUPrimitives(renderPass, 4, 1, 0, 0);
}

void Renderer::drawText(Target &target, Texture &texture, Rect src, Rect dst) {
  drawText(target, texture, src, dst, Color::white());
}

void Renderer::drawText(Target &target, Texture &texture, Rect src, Rect dst,
                         Color tint) {
  if (!target.getRenderPass() || !target.getCommandBuffer() ||
      !texture.getTexture() || dst.w <= 0.0f || dst.h <= 0.0f) {
    return;
  }

  SpriteData spriteData{};

  spriteData.destRect[0] = dst.x;
  spriteData.destRect[1] = dst.y;
  spriteData.destRect[2] = dst.w;
  spriteData.destRect[3] = dst.h;
  spriteData.sourceRect[0] = src.x;
  spriteData.sourceRect[1] = src.y;
  spriteData.sourceRect[2] = src.w;
  spriteData.sourceRect[3] = src.h;
  spriteData.textureSize[0] = texture.getWidth();
  spriteData.textureSize[1] = texture.getHeight();

  spriteData.screenSize[0] = static_cast<float>(target.width());
  spriteData.screenSize[1] = static_cast<float>(target.height());

  SDL_PushGPUVertexUniformData(target.getCommandBuffer(), 0, &spriteData,
                               sizeof(spriteData));

  SDL_GPURenderPass *renderPass = target.getRenderPass();

  const bool tinted = tint.red() != 1 || tint.green() != 1 ||
                      tint.blue() != 1 || tint.alpha() != 1;
  SDL_BindGPUGraphicsPipeline(renderPass, tinted ? m_pipelineGlyph.getPipeline()
                                                : m_pipelineText.getPipeline());
  if (tinted) {
    const ColorData color{tint.red(), tint.green(), tint.blue(), tint.alpha()};
    SDL_PushGPUFragmentUniformData(target.getCommandBuffer(), 0, &color,
                                   sizeof(color));
  }

  SDL_GPUTextureSamplerBinding textureBinding{};

  textureBinding.texture = texture.getTexture();
  textureBinding.sampler = m_sampler.getSampler();

  SDL_BindGPUFragmentSamplers(renderPass, 0, &textureBinding, 1);
  SDL_DrawGPUPrimitives(renderPass, 4, 1, 0, 0);
}

void Renderer::drawTextGlyphs(Frame &frame, Target &target,
                              std::string_view text, int x, int y,
                              Color color, TextSpacing spacing) {
  m_textManager.drawText(frame, m_pipelineGlyph, target, m_sampler.getSampler(),
                         text, x, y, color.toSDLFColor(), nullptr, spacing);
}

Size Renderer::measureTextGlyphs(std::string_view text,
                                 TextSpacing spacing) const {
  return m_textManager.measureGlyphText(text, spacing);
}

void Renderer::drawTextGlyphs(Frame &frame, Target &target,
                              std::string_view text, Rect destination,
                              Color color, TextSpacing spacing) {
  const auto size = measureTextGlyphs(text, spacing);
  if (size.w <= 0 || size.h <= 0) return;
  m_textManager.drawText(frame, m_pipelineGlyph, target, m_sampler.getSampler(),
                         text, destination.x, destination.y, color.toSDLFColor(),
                         nullptr, spacing, destination.w / size.w,
                         destination.h / size.h);
}

void Renderer::drawTextGlyphs(Frame &frame, Target &target,
                              std::string_view text, int x, int y, Rect clip,
                              Color color, TextSpacing spacing) {
  m_textManager.drawText(frame, m_pipelineGlyph, target, m_sampler.getSampler(),
                         text, x, y, color.toSDLFColor(), &clip, spacing);
}

Size Renderer::measureTextGlyphsFromAtlas(FontAtlasId atlas, std::string_view text,
                                          TextSpacing spacing) const {
  return m_textManager.measureGlyphTextFromAtlas(atlas, text, spacing);
}

void Renderer::drawTextGlyphsFromAtlas(Frame &frame, Target &target, FontAtlasId atlas,
                                       std::string_view text, float x, float y,
                                       Color color, TextSpacing spacing) {
  m_textManager.drawTextFromAtlas(frame, m_pipelineGlyph, target, m_sampler.getSampler(),
                                  atlas, text, x, y, color.toSDLFColor(), nullptr, spacing);
}

void Renderer::drawTextGlyphsFromAtlas(Frame &frame, Target &target, FontAtlasId atlas,
                                       std::string_view text, float x, float y, Rect clip,
                                       Color color, TextSpacing spacing) {
  m_textManager.drawTextFromAtlas(frame, m_pipelineGlyph, target, m_sampler.getSampler(),
                                  atlas, text, x, y, color.toSDLFColor(), &clip, spacing);
}

void Renderer::drawTextGlyphsFromAtlas(Frame &frame, Target &target, FontAtlasId atlas,
                                       std::string_view text, Rect destination,
                                       Color color, TextSpacing spacing) {
  const auto size = measureTextGlyphsFromAtlas(atlas, text, spacing);
  if (size.w <= 0 || size.h <= 0) return;
  m_textManager.drawTextFromAtlas(frame, m_pipelineGlyph, target, m_sampler.getSampler(),
                                  atlas, text, destination.x, destination.y,
                                  color.toSDLFColor(), nullptr, spacing,
                                  destination.w / size.w, destination.h / size.h);
}

bool Renderer::drawRect(Target &target, Rect rect, Color color) {
  if (rect.w <= 0.0f || rect.h <= 0.0f) {
    return true;
  }

  SDL_GPURenderPass *renderPass = target.getRenderPass();
  SDL_GPUCommandBuffer *commandBuffer = target.getCommandBuffer();
  if (!renderPass || !commandBuffer) {
    SDL_Log("drawRect requires an active render pass and a non-empty target");
    return false;
  }

  SDL_BindGPUGraphicsPipeline(renderPass, m_pipelineRect.getPipeline());
  const SDL_FColor colorData = color.toSDLFColor();
  SDL_PushGPUFragmentUniformData(commandBuffer, 0, &colorData,
                                 sizeof(colorData));

  RectData rectData{};
  rectData.rect[0] = rect.x;
  rectData.rect[1] = rect.y;
  rectData.rect[2] = rect.w;
  rectData.rect[3] = rect.h;
  rectData.screenSize[0] = static_cast<float>(target.width());
  rectData.screenSize[1] = static_cast<float>(target.height());
  SDL_PushGPUVertexUniformData(commandBuffer, 0, &rectData, sizeof(rectData));
  SDL_DrawGPUPrimitives(renderPass, 4, 1, 0, 0);
  return true;
}

bool Renderer::drawRects(Target &target, const std::vector<Rect> &rects,
                         Color color) {
  if (rects.empty()) {
    return true;
  }

  SDL_GPURenderPass *renderPass = target.getRenderPass();
  SDL_GPUCommandBuffer *commandBuffer = target.getCommandBuffer();
  if (renderPass == nullptr || commandBuffer == nullptr) {
    //  || target.width() <= 0 || target.height() <= 0
    SDL_Log("drawRects requires an active render pass and a non-empty target");
    return false;
  }

  SDL_BindGPUGraphicsPipeline(renderPass, m_pipelineRect.getPipeline());
  const SDL_FColor colorData = color.toSDLFColor();

  SDL_PushGPUFragmentUniformData(commandBuffer, 0, &colorData,
                                 sizeof(colorData));

  for (const Rect &rect : rects) {
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
      continue;
    }

    RectData rectData{};
    rectData.rect[0] = rect.x;
    rectData.rect[1] = rect.y;
    rectData.rect[2] = rect.w;
    rectData.rect[3] = rect.h;
    rectData.screenSize[0] = static_cast<float>(target.width());
    rectData.screenSize[1] = static_cast<float>(target.height());
    SDL_PushGPUVertexUniformData(commandBuffer, 0, &rectData, sizeof(rectData));
    SDL_DrawGPUPrimitives(renderPass, 4, 1, 0, 0);
  }
  return true;
}

bool Renderer::drawQuad(Target &target, const std::array<Pos, 4> &vertices,
                        Color color) {
  SDL_GPURenderPass *renderPass = target.getRenderPass();
  SDL_GPUCommandBuffer *commandBuffer = target.getCommandBuffer();
  if (!renderPass || !commandBuffer || target.width() <= 0 ||
      target.height() <= 0) {
    SDL_Log("drawQuad requires an active render pass and a non-empty target");
    return false;
  }

  QuadUniforms uniforms{};
  for (std::size_t i = 0; i < vertices.size(); ++i) {
    if (!std::isfinite(vertices[i].x) || !std::isfinite(vertices[i].y)) {
      SDL_Log("drawQuad requires finite vertex coordinates");
      return false;
    }
    uniforms.vertices[i][0] = vertices[i].x;
    uniforms.vertices[i][1] = vertices[i].y;
  }
  uniforms.screenSize[0] = static_cast<float>(target.width());
  uniforms.screenSize[1] = static_cast<float>(target.height());

  SDL_BindGPUGraphicsPipeline(renderPass, m_pipelineQuad.getPipeline());
  const SDL_FColor tint = color.toSDLFColor();
  SDL_PushGPUVertexUniformData(commandBuffer, 0, &uniforms, sizeof(uniforms));
  SDL_PushGPUFragmentUniformData(commandBuffer, 0, &tint, sizeof(tint));
  SDL_DrawGPUPrimitives(renderPass, 4, 1, 0, 0);
  return true;
}

bool Renderer::drawRadialLight(Target &target, Rect bounds, Color color) {
  SDL_GPURenderPass *renderPass = target.getRenderPass();
  SDL_GPUCommandBuffer *commandBuffer = target.getCommandBuffer();
  if (!renderPass || !commandBuffer || target.width() <= 0 ||
      target.height() <= 0 || !std::isfinite(bounds.x) ||
      !std::isfinite(bounds.y) || !std::isfinite(bounds.w) ||
      !std::isfinite(bounds.h) || bounds.w <= 0.0f || bounds.h <= 0.0f) {
    SDL_Log("drawRadialLight requires a valid target and positive bounds");
    return false;
  }

  SpriteData uniforms{};
  uniforms.destRect[0] = bounds.x;
  uniforms.destRect[1] = bounds.y;
  uniforms.destRect[2] = bounds.w;
  uniforms.destRect[3] = bounds.h;
  uniforms.sourceRect[2] = 1.0f;
  uniforms.sourceRect[3] = 1.0f;
  uniforms.textureSize[0] = 1.0f;
  uniforms.textureSize[1] = 1.0f;
  uniforms.screenSize[0] = static_cast<float>(target.width());
  uniforms.screenSize[1] = static_cast<float>(target.height());

  SDL_BindGPUGraphicsPipeline(renderPass, m_pipelineRadialLight.getPipeline());
  const SDL_FColor tint = color.toSDLFColor();
  SDL_PushGPUVertexUniformData(commandBuffer, 0, &uniforms, sizeof(uniforms));
  SDL_PushGPUFragmentUniformData(commandBuffer, 0, &tint, sizeof(tint));
  SDL_DrawGPUPrimitives(renderPass, 4, 1, 0, 0);
  return true;
}

bool Renderer::drawRectOutline(Target &target, Rect rect, Color color,
                               float thickness) {
  if (rect.w <= 0.0f || rect.h <= 0.0f || thickness <= 0.0f) {
    return true;
  }

  SDL_GPURenderPass *renderPass = target.getRenderPass();
  SDL_GPUCommandBuffer *commandBuffer = target.getCommandBuffer();
  if (!renderPass || !commandBuffer) {
    SDL_Log("drawRectOutline requires an active render pass and a non-empty target");
    return false;
  }

  const float edge = std::min(thickness, std::min(rect.w, rect.h) * 0.5f);
  const Rect edges[] = {
      Rect(rect.x, rect.y, rect.w, edge),
      Rect(rect.x, rect.y + rect.h - edge, rect.w, edge),
      Rect(rect.x, rect.y + edge, edge, rect.h - 2.0f * edge),
      Rect(rect.x + rect.w - edge, rect.y + edge, edge,
           rect.h - 2.0f * edge),
  };

  SDL_BindGPUGraphicsPipeline(renderPass, m_pipelineRect.getPipeline());
  const SDL_FColor colorData = color.toSDLFColor();
  SDL_PushGPUFragmentUniformData(commandBuffer, 0, &colorData,
                                 sizeof(colorData));

  for (const Rect &part : edges) {
    if (part.w <= 0.0f || part.h <= 0.0f) {
      continue;
    }
    RectData rectData{};
    rectData.rect[0] = part.x;
    rectData.rect[1] = part.y;
    rectData.rect[2] = part.w;
    rectData.rect[3] = part.h;
    rectData.screenSize[0] = static_cast<float>(target.width());
    rectData.screenSize[1] = static_cast<float>(target.height());
    SDL_PushGPUVertexUniformData(commandBuffer, 0, &rectData, sizeof(rectData));
    SDL_DrawGPUPrimitives(renderPass, 4, 1, 0, 0);
  }
  return true;
}

bool Renderer::drawRectOutlines(Target &target,
                                const std::vector<Rect> &rects, Color color,
                                float thickness) {
  for (const Rect &rect : rects) {
    if (!drawRectOutline(target, rect, color, thickness)) {
      return false;
    }
  }
  return true;
}

PostProcessingTargetID Renderer::applyBloom(Frame &frame, const Texture &input) {
  const int width = input.getWidth();
  const int height = input.getHeight();
  if (!input.getTexture() || width <= 0 || height <= 0) {
    SDL_Log("applyBloom requires a valid input texture with non-zero size");
    return INVALID_TARGET_ID;
  }

  // Resolve every target slot before keeping references to the frame wrappers.
  const TargetCreateResult thresholdResult =
      createPostProcessingTarget(frame, width, height);
  if (thresholdResult.error())
    return INVALID_TARGET_ID;

  const TargetCreateResult blurXResult =
      createPostProcessingTarget(frame, width, height);
  if (blurXResult.error())
    return INVALID_TARGET_ID;

  const TargetCreateResult blurYResult =
      createPostProcessingTarget(frame, width, height);
  if (blurYResult.error())
    return INVALID_TARGET_ID;

  const TargetCreateResult compositionResult =
      createPostProcessingTarget(frame, width, height);
  if (compositionResult.error())
    return INVALID_TARGET_ID;

  Target &thresholdTarget =
      frame.getPostProcessingTarget(thresholdResult.id());
  Target &blurXTarget = frame.getPostProcessingTarget(blurXResult.id());
  Target &blurYTarget = frame.getPostProcessingTarget(blurYResult.id());
  Target &compositionTarget =
      frame.getPostProcessingTarget(compositionResult.id());

  const auto runSingleInputPass = [&](Target &target,
                                      GraphicsPipeline &pipeline,
                                      SDL_GPUTexture *source,
                                      const BlurData *blurData) {
    target.clear().color(Color(0.0f, 0.0f, 0.0f, 0.0f)).beginPass();
    SDL_GPURenderPass *renderPass = target.getRenderPass();
    if (!renderPass) {
      SDL_Log("Failed to begin bloom render pass: %s", SDL_GetError());
      return false;
    }

    SDL_BindGPUGraphicsPipeline(renderPass, pipeline.getPipeline());
    if (blurData) {
      SDL_PushGPUFragmentUniformData(frame.getCommandBuffer(), 0, blurData,
                                     sizeof(*blurData));
    }

    SDL_GPUTextureSamplerBinding textureBinding{};
    textureBinding.texture = source;
    textureBinding.sampler = m_sampler.getSampler();
    SDL_BindGPUFragmentSamplers(renderPass, 0, &textureBinding, 1);
    SDL_DrawGPUPrimitives(renderPass, 4, 1, 0, 0);
    target.endPass();
    return true;
  };

  if (!runSingleInputPass(thresholdTarget, m_pipelineThreshold,
                          input.getTexture(), nullptr)) {
    return INVALID_TARGET_ID;
  }

  const BlurData blurData{{1.0f / static_cast<float>(width),
                           1.0f / static_cast<float>(height)},
                          {0.0f, 0.0f}};
  if (!runSingleInputPass(blurXTarget, m_pipelineBlurX,
                          thresholdTarget.getTexture(), &blurData) ||
      !runSingleInputPass(blurYTarget, m_pipelineBlurY,
                          blurXTarget.getTexture(), &blurData)) {
    return INVALID_TARGET_ID;
  }

  compositionTarget.clear()
      .color(Color(0.0f, 0.0f, 0.0f, 0.0f))
      .beginPass();
  SDL_GPURenderPass *renderPass = compositionTarget.getRenderPass();
  if (!renderPass) {
    SDL_Log("Failed to begin bloom composition pass: %s", SDL_GetError());
    return INVALID_TARGET_ID;
  }

  SDL_BindGPUGraphicsPipeline(renderPass,
                             m_pipelineComposition.getPipeline());
  SDL_GPUTextureSamplerBinding combineBindings[2]{};
  combineBindings[0].texture = input.getTexture();
  combineBindings[0].sampler = m_sampler.getSampler();
  combineBindings[1].texture = blurYTarget.getTexture();
  combineBindings[1].sampler = m_sampler.getSampler();
  SDL_BindGPUFragmentSamplers(renderPass, 0, combineBindings, 2);
  SDL_DrawGPUPrimitives(renderPass, 4, 1, 0, 0);
  compositionTarget.endPass();

  return compositionResult.id();
}

bool Renderer::drawSprite(Target &target, const Sprite &sprite,
                          const SpriteState &state, Rect dst) {
  const SpriteFrame *frame = state.currentFrame();
  if (!target.getRenderPass() || !frame || sprite.textureId() < 0 ||
      state.spriteId() != sprite.id()) {
    return false;
  }
  const Texture &texture = m_manager.access(sprite.textureId());
  if (!texture.getTexture()) {
    return false;
  }
  drawTexture(target, texture, frame->source, dst);
  return true;
}

bool Renderer::drawSpriteOpacity(Target &target, const Sprite &sprite,
                                 const SpriteState &state, Rect dst,
                                 float opacity) {
  const SpriteFrame *frame = state.currentFrame();
  if (!target.getRenderPass() || !target.getCommandBuffer() || !frame ||
      sprite.textureId() < 0 || state.spriteId() != sprite.id() ||
      !std::isfinite(opacity) || dst.w <= 0.0f || dst.h <= 0.0f) {
    return false;
  }
  const Texture &texture = m_manager.access(sprite.textureId());
  if (!texture.getTexture()) {
    return false;
  }
  drawTextureOpacity(target, texture, frame->source, dst, opacity);
  return true;
}

TextureManager &Renderer::textures() { return m_manager; }

SpriteManager &Renderer::sprites() { return m_spriteManager; }

TextManager &Renderer::texts() { return m_textManager; }

bool Renderer::changeSamplerMode(SamplerMode mode) {
  return m_sampler.setMode(mode);
}

SamplerMode Renderer::getSamplerMode() const { return m_sampler.getMode(); }

} // namespace dusk
