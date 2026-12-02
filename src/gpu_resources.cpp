#include "graphics.hpp"

#include <SDL3_image/SDL_image.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace dusk {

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

bool GraphicsPipeline::init(Device &device, ShaderManager &shaderManager,
                            const std::string &vertexShaderName,
                            const std::string &fragmentShaderName) {
  return init(device, shaderManager, vertexShaderName, fragmentShaderName,
              SDL_GPU_BLENDFACTOR_SRC_ALPHA,
              SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA);
}

bool GraphicsPipeline::init(Device &device, ShaderManager &shaderManager,
                            const std::string &vertexShaderName,
                            const std::string &fragmentShaderName,
                            SDL_GPUBlendFactor sourceColorFactor,
                            SDL_GPUBlendFactor destinationColorFactor) {
  if (pipeline) {
    SDL_Log("Graphics pipeline is already initialized");
    return false;
  }
  m_sdlGPUDevice = device.pointer();
  SDL_GPUGraphicsPipelineCreateInfo pipelineInfo{};

  pipelineInfo.vertex_shader = shaderManager.getVertex(vertexShaderName);
  pipelineInfo.fragment_shader = shaderManager.getFragment(fragmentShaderName);

  pipelineInfo.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP;

  // No vertex buffer.
  //
  // The vertex shader uses gl_VertexIndex.
  pipelineInfo.vertex_input_state = {};

  // Rasterizer
  pipelineInfo.rasterizer_state = SDL_GPURasterizerState{};

  // Multisampling
  pipelineInfo.multisample_state = SDL_GPUMultisampleState{};

  // Depth/stencil
  pipelineInfo.depth_stencil_state = SDL_GPUDepthStencilState{};

  // Render target
  pipelineInfo.target_info.num_color_targets = 1;

  SDL_GPUColorTargetDescription colorTargetDescription{};

  colorTargetDescription.format = device.getSwapchainTextureFormat();

  // Enable alpha blending.
  colorTargetDescription.blend_state.enable_blend = true;
  colorTargetDescription.blend_state.src_color_blendfactor =
      sourceColorFactor;
  colorTargetDescription.blend_state.dst_color_blendfactor =
      destinationColorFactor;
  colorTargetDescription.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
  colorTargetDescription.blend_state.src_alpha_blendfactor =
      SDL_GPU_BLENDFACTOR_ONE;
  colorTargetDescription.blend_state.dst_alpha_blendfactor =
      SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  colorTargetDescription.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
  colorTargetDescription.blend_state.color_write_mask =
      SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G |
      SDL_GPU_COLORCOMPONENT_B | SDL_GPU_COLORCOMPONENT_A;

  SDL_GPUGraphicsPipelineTargetInfo targetInfo{};

  targetInfo.num_color_targets = 1;
  targetInfo.color_target_descriptions = &colorTargetDescription;

  pipelineInfo.target_info = targetInfo;

  pipeline = SDL_CreateGPUGraphicsPipeline(m_sdlGPUDevice, &pipelineInfo);

  if (!pipeline) {
    SDL_Log("Failed to create graphics pipeline: %s", SDL_GetError());
    return false;
  }

  return true;
}

void GraphicsPipeline::destroy() {
  if (m_sdlGPUDevice && pipeline) {
    SDL_ReleaseGPUGraphicsPipeline(m_sdlGPUDevice, pipeline);
    pipeline = nullptr;
  }
}

SDL_GPUGraphicsPipeline *GraphicsPipeline::getPipeline() { return pipeline; }

bool Sampler::init(Device &device) {
  if (m_linearSampler || m_nearestSampler) {
    SDL_Log("Sampler is already initialized");
    return false;
  }
  m_sdlGPUDevice = device.pointer();
  const auto createSampler = [this](SDL_GPUFilter filter) {
    SDL_GPUSamplerCreateInfo info{};
    info.min_filter = filter;
    info.mag_filter = filter;
    info.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    info.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    info.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    return SDL_CreateGPUSampler(m_sdlGPUDevice, &info);
  };

  m_linearSampler = createSampler(SDL_GPU_FILTER_LINEAR);
  m_nearestSampler = createSampler(SDL_GPU_FILTER_NEAREST);
  if (!m_linearSampler || !m_nearestSampler) {
    SDL_Log("Failed to create linear/nearest samplers: %s", SDL_GetError());
    destroy();
    return false;
  }

  m_mode = SamplerMode::Linear;
  return true;
}

void Sampler::destroy() {
  if (m_sdlGPUDevice) {
    if (m_linearSampler) {
      SDL_ReleaseGPUSampler(m_sdlGPUDevice, m_linearSampler);
      m_linearSampler = nullptr;
    }
    if (m_nearestSampler) {
      SDL_ReleaseGPUSampler(m_sdlGPUDevice, m_nearestSampler);
      m_nearestSampler = nullptr;
    }
  }
  m_mode = SamplerMode::Linear;
}

SDL_GPUSampler *Sampler::getSampler() {
  return m_mode == SamplerMode::Nearest ? m_nearestSampler : m_linearSampler;
}

SDL_GPUSampler *Sampler::getSampler(SamplerMode mode) {
  return mode == SamplerMode::Nearest ? m_nearestSampler : m_linearSampler;
}

bool Sampler::setMode(SamplerMode mode) {
  if (mode == SamplerMode::Linear && m_linearSampler) {
    m_mode = mode;
    return true;
  }
  if (mode == SamplerMode::Nearest && m_nearestSampler) {
    m_mode = mode;
    return true;
  }
  return false;
}

SamplerMode Sampler::getMode() const { return m_mode; }

SDL_GPUTexture *Texture::getTexture() const { return m_texture; }

int Texture::getWidth() const { return m_width; }

int Texture::getHeight() const { return m_height; }

bool Texture::isSample() const { return m_sample; }

bool Texture::isTarget() const { return m_target; }

SDL_GPUCommandBuffer *Frame::getCommandBuffer() { return m_commandBuffer; }

Frame::Frame(Frame &&other) noexcept
    : swapchainTarget(std::move(other.swapchainTarget)),
      m_postProcessingTargets(std::move(other.m_postProcessingTargets)),
      m_postProcessingTargetCount(other.m_postProcessingTargetCount),
      m_commandBuffer(std::exchange(other.m_commandBuffer, nullptr)) {}

Frame &Frame::operator=(Frame &&other) noexcept {
  if (this != &other) {
    submit();
    swapchainTarget = std::move(other.swapchainTarget);
    m_postProcessingTargets = std::move(other.m_postProcessingTargets);
    m_postProcessingTargetCount = other.m_postProcessingTargetCount;
    m_commandBuffer = std::exchange(other.m_commandBuffer, nullptr);
  }
  return *this;
}

Frame::~Frame() {
  if (m_commandBuffer && !submit()) {
    SDL_Log("Failed to submit abandoned frame: %s", SDL_GetError());
  }
}

bool Frame::submit() {
  if (!m_commandBuffer) {
    return false;
  }
  swapchainTarget.endPass();
  for (std::size_t i = 0; i < m_postProcessingTargetCount; ++i) {
    m_postProcessingTargets[i].endPass();
  }
  SDL_GPUCommandBuffer *commandBuffer =
      std::exchange(m_commandBuffer, nullptr);
  const bool submitted = SDL_SubmitGPUCommandBuffer(commandBuffer);
  swapchainTarget.invalidate();
  for (std::size_t i = 0; i < m_postProcessingTargetCount; ++i) {
    m_postProcessingTargets[i].invalidate();
  }
  return submitted;
}

Target &Frame::getSwapchainTarget() { return swapchainTarget; }

Target &Frame::getPostProcessingTarget(PostProcessingTargetID id) {
  if (id < 0 || static_cast<std::size_t>(id) >= m_postProcessingTargetCount) {
    throw std::out_of_range("Invalid post-processing target id");
  }
  return m_postProcessingTargets[static_cast<std::size_t>(id)];
}

PostProcessingTargetID Frame::createPostProcesingTarget(SDL_GPUTexture *texture,
                                                        int width, int height) {
  if (!m_commandBuffer || !texture || width <= 0 || height <= 0 ||
      m_postProcessingTargetCount >= m_postProcessingTargets.size()) {
    SDL_Log("Frame has no available post-processing target slots");
    return INVALID_TARGET_ID;
  }

  const auto id = static_cast<PostProcessingTargetID>(m_postProcessingTargetCount++);
  m_postProcessingTargets[static_cast<std::size_t>(id)] =
      Target(m_commandBuffer, texture, width, height);

  return id;
}

Target &Target::beginPass() {
  if (renderPass || !m_commandBuffer || !targetTexture) {
    SDL_Log("Target requires an idle pass, command buffer and texture");
    return *this;
  }
  m_colorTarget.texture = targetTexture;
  renderPass =
      SDL_BeginGPURenderPass(m_commandBuffer, &m_colorTarget, 1, nullptr);

  return *this;
}

Target &Target::scissor(Rect area) {
  if (!renderPass || area.w <= 0.0f || area.h <= 0.0f) {
    SDL_Log("Target::scissor requires an active pass and positive area");
    return *this;
  }

  const int left = std::clamp(static_cast<int>(std::floor(area.x)), 0, m_width);
  const int top = std::clamp(static_cast<int>(std::floor(area.y)), 0, m_height);
  const int right = std::clamp(static_cast<int>(std::ceil(area.x + area.w)), 0,
                               m_width);
  const int bottom = std::clamp(static_cast<int>(std::ceil(area.y + area.h)), 0,
                                m_height);
  const SDL_Rect rect{left, top, std::max(0, right - left),
                      std::max(0, bottom - top)};
  SDL_SetGPUScissor(renderPass, &rect);
  return *this;
}

Target &Target::disableScissor() {
  if (renderPass) {
    SDL_SetGPUScissor(renderPass, nullptr);
  }
  return *this;
}

Target &Target::clear() {
  m_colorTarget.load_op = SDL_GPU_LOADOP_CLEAR;
  m_colorTarget.clear_color =
      SDL_FColor{.r = 0.0f, .g = 0.0f, .b = 0.0f, .a = 1.0f};
  return *this;
}

Target &Target::color(const Color &color) {
  m_colorTarget.clear_color = color.toSDLFColor();
  return *this;
}

Target &Target::endPass() {
  if (renderPass) {
    SDL_EndGPURenderPass(renderPass);
    renderPass = nullptr;
  }
  return *this;
}

void Target::invalidate() {
  m_commandBuffer = nullptr;
  targetTexture = nullptr;
  renderPass = nullptr;
}

Texture Target::toTexture() {
  return Texture(targetTexture, m_width, m_height, "");
}

SDL_GPUTexture *Target::getTexture() { return targetTexture; }

SDL_GPURenderPass *Target::getRenderPass() { return renderPass; }

SDL_GPUCommandBuffer *Target::getCommandBuffer() { return m_commandBuffer; }

bool TextureManager::init(Device &device) {
  if (p_sdlDevice) {
    SDL_Log("Texture manager is already initialized");
    return false;
  }
  if (!device.pointer()) {
    SDL_Log("Cannot initialize texture uploads without a GPU device");
    return false;
  }
  p_sdlDevice = device.pointer();

  m_error = false;
  return beginUploadPass();
}

bool TextureManager::beginUploadPass() {
  if (!p_sdlDevice || m_error)
    return false;
  m_uploadCommandBuffer = SDL_AcquireGPUCommandBuffer(p_sdlDevice);

  if (!m_uploadCommandBuffer) {
    SDL_Log("Failed to acquire command buffer: %s", SDL_GetError());
    return false;
  }

  m_copyPass = SDL_BeginGPUCopyPass(m_uploadCommandBuffer);
  if (!m_copyPass) {
    SDL_Log("Failed to begin gpu copy pass: %s", SDL_GetError());
    SDL_CancelGPUCommandBuffer(m_uploadCommandBuffer);
    m_uploadCommandBuffer = nullptr;
    return false;
  }

  return true;
}

TextureManager &TextureManager::load(const std::string &name,
                                     const std::string &path) {
  if (name.empty() || m_textureMap.find(name) != m_textureMap.end()) {
    SDL_Log("Cannot load texture '%s' (name is empty or already exists)",
            name.c_str());
    return *this;
  }
  if (!m_error && (!m_copyPass || !m_uploadCommandBuffer))
    beginUploadPass();
  if (m_error || !m_copyPass || !m_uploadCommandBuffer) {
    SDL_Log("Cannot load texture '%s' (manager unavailable or name exists)",
            name.c_str());
    return *this;
  }

  namespace fs = std::filesystem;
  fs::path texturePath = fs::path("assets") / path;
  if (!fs::exists(texturePath)) {
    texturePath = fs::path("../../assets") / path;
  }

  int width, height;
  SDL_GPUTexture *m_texture = IMG_LoadGPUTexture(
      p_sdlDevice, m_copyPass, texturePath.string().c_str(), &width, &height);

  if (!m_texture) {
    SDL_Log("IMG_LoadGPUTexture failed: %s", SDL_GetError());
    return *this;
  }

  SDL_Log("Loaded texture %s [%dx%d]", path.c_str(), width, height);

  TextureId id = INVALID_TEXTURE_ID;

  if (!m_freeSlots.empty()) {
    id = m_freeSlots.back();
    m_freeSlots.pop_back();

    m_textures[id] = Texture(m_texture, width, height, path);
  } else {
    id = m_textures.size();
    m_textures.emplace_back(m_texture, width, height, path);
  }

  m_textureMap.emplace(name, id);

  return *this;
}

Texture &TextureManager::access(TextureId id) { return m_textures.at(id); }

Texture &TextureManager::access(const std::string &name) {
  return m_textures.at(m_textureMap.at(name));
}

TextureId TextureManager::getId(const std::string &name) const {
  return m_textureMap.at(name);
}

std::optional<TextureId> TextureManager::findId(std::string_view name) const {
  const auto it = m_textureMap.find(std::string(name));
  if (it == m_textureMap.end()) {
    return std::nullopt;
  }
  return it->second;
}

void TextureManager::release(TextureId id) {
  Texture &texture = m_textures.at(id);
  if (!texture.getTexture()) {
    return;
  }
  if (p_sdlDevice) {
    SDL_ReleaseGPUTexture(p_sdlDevice, texture.getTexture());
  }
  texture = Texture{};
  m_freeSlots.push_back(id);
  for (auto it = m_textureMap.begin(); it != m_textureMap.end();) {
    if (it->second == id) {
      it = m_textureMap.erase(it);
    } else {
      ++it;
    }
  }
}

void TextureManager::destroy() {
  if (m_copyPass && m_uploadCommandBuffer) {
    SDL_EndGPUCopyPass(m_copyPass);
    SDL_CancelGPUCommandBuffer(m_uploadCommandBuffer);
  }
  m_copyPass = nullptr;
  m_uploadCommandBuffer = nullptr;

  if (p_sdlDevice) {
    std::for_each(m_textures.begin(), m_textures.end(), [this](Texture &tex) {
      if (tex.getTexture()) {
        SDL_ReleaseGPUTexture(p_sdlDevice, tex.getTexture());
      }
    });
  }

  m_textures.clear();
  m_freeSlots.clear();
  m_textureMap.clear();
  p_sdlDevice = nullptr;
}

bool TextureManager::execute() {
  if (m_error || !m_copyPass || !m_uploadCommandBuffer)
    return false;

  SDL_EndGPUCopyPass(m_copyPass);
  m_copyPass = nullptr;

  SDL_GPUCommandBuffer *commandBuffer = m_uploadCommandBuffer;
  m_uploadCommandBuffer = nullptr;
  if (!SDL_SubmitGPUCommandBuffer(commandBuffer)) {
    SDL_Log("Failed to submit texture upload: %s", SDL_GetError());

    m_error = true;
    return false;
  }

  return true;
}

SDL_GPUTexture *Renderer::createPostProcessing(SDL_GPUDevice *device, int width,
                                               int height) {
  SDL_GPUTextureCreateInfo targetCreateInfo{};
  targetCreateInfo.layer_count_or_depth = 1;
  targetCreateInfo.num_levels = 1;
  targetCreateInfo.width = width;
  targetCreateInfo.height = height;
  targetCreateInfo.format = SDL_GetGPUSwapchainTextureFormat(
      m_device->pointer(), m_device->getWindow(m_windowId).pointer());
  targetCreateInfo.type = SDL_GPU_TEXTURETYPE_2D;
  targetCreateInfo.usage =
      SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
  targetCreateInfo.sample_count = SDL_GPU_SAMPLECOUNT_1;

  return SDL_CreateGPUTexture(device, &targetCreateInfo);
}

void ShaderManager::load(const std::string &name, const std::string path,
                         SDL_GPUShaderStage shaderType, int samplers,
                         int storageTextures, int storageBuffers,
                         int uniformBuffers) {

  if (m_error || !m_sdlGPUDevice) {
    m_error = true;
    return;
  }

  namespace fs = std::filesystem;
  fs::path shaderDirectory = m_shaderDirectory;
  if (shaderDirectory.empty()) {
    shaderDirectory = fs::is_directory("shaders") ? fs::path("shaders")
                                                    : fs::path("../../shaders");
  }
  std::vector<Uint8> shaderData = LoadFile((shaderDirectory / path).string());
  if (shaderData.empty()) {
    m_error = true;
    return;
  }

  SDL_GPUShaderCreateInfo createInfo{};
  createInfo.stage = shaderType;
  createInfo.code = shaderData.data();
  createInfo.code_size = shaderData.size();
  createInfo.entrypoint = "main";
  createInfo.format = SDL_GPU_SHADERFORMAT_SPIRV;

  createInfo.num_samplers = samplers;
  createInfo.num_storage_textures = storageTextures;
  createInfo.num_storage_buffers = storageBuffers;
  createInfo.num_uniform_buffers = uniformBuffers;
  SDL_GPUShader *shader = SDL_CreateGPUShader(m_sdlGPUDevice, &createInfo);
  if (!shader) {
    SDL_Log("Failed to load shader '%s': %s", name.c_str(), SDL_GetError());
    m_error = true;

    return;
  }

  if (shaderType == SDL_GPU_SHADERSTAGE_VERTEX) {
    ShaderId id = m_vertexShaders.size();
    m_vertexShaders.emplace_back(shader);
    m_vertexShaderMap.emplace(name, id);
    return;
  }

  ShaderId id = m_fragmentShaders.size();
  m_fragmentShaders.emplace_back(shader);
  m_fragmentShaderMap.emplace(name, id);
  return;
}

ShaderManager &ShaderManager::init(
    Device &device, const std::filesystem::path &shaderDirectory) {
  if (m_sdlGPUDevice) {
    SDL_Log("Shader manager is already initialized");
    m_error = true;
    return *this;
  }
  m_sdlGPUDevice = device.pointer();
  m_shaderDirectory = shaderDirectory;
  return *this;
}

ShaderManager &ShaderManager::loadVertex(const std::string &name,
                                         const std::string path, int samplers,
                                         int storageTextures,
                                         int storageBuffers,
                                         int uniformBuffers) {
  load(name, path, SDL_GPU_SHADERSTAGE_VERTEX, samplers, storageTextures,
       storageBuffers, uniformBuffers);
  return *this;
}

ShaderManager &ShaderManager::loadFragment(const std::string &name,
                                           const std::string path, int samplers,
                                           int storageTextures,
                                           int storageBuffers,
                                           int uniformBuffers) {
  load(name, path, SDL_GPU_SHADERSTAGE_FRAGMENT, samplers, storageTextures,
       storageBuffers, uniformBuffers);
  return *this;
}
SDL_GPUShader *ShaderManager::getVertex(ShaderId id) {
  return m_vertexShaders.at(id);
}
SDL_GPUShader *ShaderManager::getVertex(const std::string &name) {
  return m_vertexShaders.at(m_vertexShaderMap.at(name));
}
SDL_GPUShader *ShaderManager::getFragment(ShaderId id) {
  return m_fragmentShaders.at(id);
}
SDL_GPUShader *ShaderManager::getFragment(const std::string &name) {
  return m_fragmentShaders.at(m_fragmentShaderMap.at(name));
}
ShaderId ShaderManager::getVertexId(const std::string &name) {
  return m_vertexShaderMap.at(name);
}
ShaderId ShaderManager::getFragmentId(const std::string &name) {
  return m_fragmentShaderMap.at(name);
}
void ShaderManager::release() {
  if (m_sdlGPUDevice) {
    std::for_each(m_fragmentShaders.begin(), m_fragmentShaders.end(),
                  [this](SDL_GPUShader *shader) {
                    if (shader) {
                      SDL_ReleaseGPUShader(m_sdlGPUDevice, shader);
                    }
                  });
    std::for_each(m_vertexShaders.begin(), m_vertexShaders.end(),
                  [this](SDL_GPUShader *shader) {
                    if (shader) {
                      SDL_ReleaseGPUShader(m_sdlGPUDevice, shader);
                    }
                  });
  }

  m_vertexShaders.clear();
  m_fragmentShaders.clear();
  m_vertexShaderMap.clear();
  m_fragmentShaderMap.clear();
  m_shaderDirectory.clear();
  m_sdlGPUDevice = nullptr;
  m_error = false;
}

WindowId GraphicsContext::windowId() { return m_window; }

bool GraphicsContext::init(
    int width, int height, const std::filesystem::path &shaderDirectory) {
  if (m_sdlInitialized) {
    SDL_Log("Graphics context is already initialized");
    return false;
  }
  if (width <= 0 || height <= 0) {
    SDL_Log("Graphics context window dimensions must be positive");
    return false;
  }

  if (!dusk::SDLInitializer::init(shaderDirectory)) {
    return false;
  }
  m_sdlInitialized = true;

  if (!m_device.init()) {
    destroy();
    return false;
  }

  m_window = m_device.createWindow(width, height);
  if (m_window == INVALID_WINDOW_ID) {
    destroy();
    return false;
  }

  if (!m_renderer.init(m_device, m_window, shaderDirectory)) {
    destroy();
    return false;
  }

  return true;
}

void GraphicsContext::destroy() {
  if (m_device.pointer()) {
    SDL_WaitForGPUIdle(m_device.pointer());
    m_renderer.destroy();
    m_device.destroy();
  }
  m_window = INVALID_WINDOW_ID;

  if (m_sdlInitialized) {
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    m_sdlInitialized = false;
  }
}

} // namespace dusk
