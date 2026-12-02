#pragma once

#include <SDL3/SDL.h>
#include <SDL3/SDL_gpu.h>
#include <SDL3_ttf/SDL_ttf.h>

#include <array>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "color.hpp"
#include "positional.hpp"

namespace dusk {

class SDLInitializer {
public:
  bool static updateShaders(const std::filesystem::path &shaderDirectory = {});
  bool static init(const std::filesystem::path &shaderDirectory = {}) {
    SDL_SetAppMetadata("DuskUI", "0.0.1", "br.com.duskuidev");

    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
      SDL_Log("Couldn't initialize SDL: %s", SDL_GetError());
      return false;
    }

    if (!updateShaders(shaderDirectory)) {
      SDL_QuitSubSystem(SDL_INIT_VIDEO);
      return false;
    }

    return true;
  }
};

struct SpriteData {
  float destRect[4];
  float sourceRect[4];
  float screenSize[2];
  float textureSize[2];
  float rotationDegrees = 0.0f;
  float padding[3]{};
};

static_assert(sizeof(SpriteData) == 64);

struct RectData {
  float rect[4];
  float screenSize[2];
  float padding[2]{};
};

static_assert(sizeof(RectData) == 32);

struct BlurData {
  float texelSize[2];
  float padding[2]{}; // Alinhamento std140
};

static_assert(sizeof(BlurData) == 16);

struct ColorData {
  float r, g, b, a;
};

static_assert(sizeof(ColorData) == 16);

// Owns the SDL_Window. A Device that claims it must release the claim first.
class Window {
public:
  Window() = default;
  Window(const Window &) = delete;
  Window &operator=(const Window &) = delete;
  Window(Window &&other) noexcept;
  Window &operator=(Window &&other) noexcept;
  ~Window() { destroy(); }
  bool init(int width, int height);
  void destroy();
  SDL_Window *pointer();
  void setWindowTitle(std::string_view);

private:
  SDL_Window *m_window = nullptr;
  std::string m_title;
};

using WindowId = int8_t;
const WindowId INVALID_WINDOW_ID = -1;

// Owns the GPU device and claimed windows; outlives all GPU resource owners.
class Device {
public:
  Device() = default;
  Device(const Device &) = delete;
  Device &operator=(const Device &) = delete;
  ~Device() { destroy(); }
  bool init();
  WindowId createWindow(int width, int height);
  void destroy();
  SDL_GPUDevice *pointer();
  SDL_GPUTextureFormat getSwapchainTextureFormat();
  // Window &getLastWindow();
  Window &getWindow(WindowId id);

private:
  std::vector<Window> m_windows;
  SDL_GPUDevice *m_SDLdevice = nullptr;
};

using ShaderId = int32_t;
const ShaderId INVALID_SHADER_ID = -1;

class ShaderManager {
public:
  ShaderManager() = default;
  ShaderManager(const ShaderManager &) = delete;
  ShaderManager &operator=(const ShaderManager &) = delete;
  ~ShaderManager() { release(); }
  ShaderManager &init(Device &device,
                      const std::filesystem::path &shaderDirectory = {});
  ShaderManager &loadVertex(const std::string &name, const std::string path,
                            int samplers, int storageTextures,
                            int storageBuffers, int uniformBuffers);
  ShaderManager &loadFragment(const std::string &name, const std::string path,
                              int samplers, int storageTextures,
                              int storageBuffers, int uniformBuffers);
  SDL_GPUShader *getVertex(ShaderId id);
  SDL_GPUShader *getVertex(const std::string &name);
  SDL_GPUShader *getFragment(ShaderId id);
  SDL_GPUShader *getFragment(const std::string &name);
  ShaderId getVertexId(const std::string &name);
  ShaderId getFragmentId(const std::string &name);
  bool ready() const { return !m_error; }
  void release();

private:
  void load(const std::string &name, const std::string path,
            SDL_GPUShaderStage shaderType, int samplers, int storageTextures,
            int storageBuffers, int uniformBuffers);
  SDL_GPUDevice *m_sdlGPUDevice = nullptr;
  std::filesystem::path m_shaderDirectory;
  bool m_error = false;

  std::vector<SDL_GPUShader *> m_vertexShaders;
  std::vector<SDL_GPUShader *> m_fragmentShaders;

  std::unordered_map<std::string, ShaderId> m_vertexShaderMap;
  std::unordered_map<std::string, ShaderId> m_fragmentShaderMap;
};

class GraphicsPipeline {
public:
  GraphicsPipeline() = default;
  GraphicsPipeline(const GraphicsPipeline &) = delete;
  GraphicsPipeline &operator=(const GraphicsPipeline &) = delete;
  ~GraphicsPipeline() { destroy(); }
  void destroy();
  SDL_GPUGraphicsPipeline *getPipeline();
  bool init(Device &device, ShaderManager &shaderManager,
            const std::string &vertexShaderName,
            const std::string &fragmentShaderName);
  bool init(Device &device, ShaderManager &shaderManager,
            const std::string &vertexShaderName,
            const std::string &fragmentShaderName,
            SDL_GPUBlendFactor sourceColorFactor,
            SDL_GPUBlendFactor destinationColorFactor);
  bool init(Device &device, ShaderManager &shaderManager,
            const std::string &vertexShaderName,
            const std::string &fragmentShaderName,
            SDL_GPUBlendFactor srcColorBlendingFactor);

private:
  SDL_GPUGraphicsPipeline *pipeline = nullptr;
  SDL_GPUDevice *m_sdlGPUDevice = nullptr;
};

enum class SamplerMode { Linear, Nearest };

class Sampler {
public:
  Sampler() = default;
  Sampler(const Sampler &) = delete;
  Sampler &operator=(const Sampler &) = delete;
  ~Sampler() { destroy(); }
  bool init(Device &device);
  void destroy();
  SDL_GPUSampler *getSampler();
  SDL_GPUSampler *getSampler(SamplerMode mode);
  bool setMode(SamplerMode mode);
  SamplerMode getMode() const;

private:
  SDL_GPUSampler *m_linearSampler = nullptr;
  SDL_GPUSampler *m_nearestSampler = nullptr;
  SamplerMode m_mode = SamplerMode::Linear;
  SDL_GPUDevice *m_sdlGPUDevice = nullptr;
};

// Borrowed texture view. TextureManager, TextManager or Renderer owns the GPU texture.
class Texture {
public:
  Texture() = default;
  Texture(SDL_GPUTexture *texture, int width, int height,
          const std::string &path)
      : m_texture(texture), m_width(width), m_height(height), m_path(path) {}
  Texture(SDL_GPUTexture *texture, int width, int height)
      : m_texture(texture), m_width(width), m_height(height) {}

  SDL_GPUTexture *getTexture() const;
  int getWidth() const;
  int getHeight() const;
  bool isSample() const;
  bool isTarget() const;

private:
  SDL_GPUTexture *m_texture = nullptr;
  int m_width = 0, m_height = 0;
  std::string m_path = "";
  bool m_sample = false, m_target = false;
};

// Borrowed frame target; valid only until its Frame is submitted.
class Target {
public:
  Target() = default;
  Target(SDL_GPUCommandBuffer *commandBuffer, SDL_GPUTexture *texture,
         int width, int height)
      : m_commandBuffer(commandBuffer), targetTexture(texture), m_width(width),
        m_height(height) {}
  Target &clear();
  Target &color(const Color &color);
  Target &beginPass();
  Target &scissor(Rect area);
  Target &disableScissor();
  Target &endPass();
  Texture toTexture();
  SDL_GPUTexture *getTexture();

  SDL_GPURenderPass *getRenderPass();
  SDL_GPUCommandBuffer *getCommandBuffer();
  int width() { return m_width; }
  int height() { return m_height; }

private:
  friend class Frame;
  void invalidate();
  SDL_GPUColorTargetInfo m_colorTarget{};
  int m_width = 0, m_height = 0;
  SDL_GPUTexture *targetTexture = nullptr;
  SDL_GPURenderPass *renderPass = nullptr;
  SDL_GPUCommandBuffer *m_commandBuffer = nullptr;
};

using PostProcessingTargetID = int32_t;
const PostProcessingTargetID INVALID_TARGET_ID = -1;

// Owns one acquired command buffer and submits it at most once.
class Frame {
public:
  Frame() = default;
  Frame(const Frame &) = delete;
  Frame &operator=(const Frame &) = delete;
  Frame(Frame &&other) noexcept;
  Frame &operator=(Frame &&other) noexcept;
  ~Frame();
  Frame(SDL_GPUCommandBuffer *commandBuffer, SDL_GPUTexture *swapchainTexture,
        int width, int height)
      : m_commandBuffer(commandBuffer),
        swapchainTarget(commandBuffer, swapchainTexture, width, height) {
  } /*  */
  SDL_GPUCommandBuffer *getCommandBuffer();
  bool submit();
  Target &getSwapchainTarget();
  Target &getPostProcessingTarget(PostProcessingTargetID id);
  PostProcessingTargetID createPostProcesingTarget(SDL_GPUTexture *texture,
                                                   int width, int height);

private:
  Target swapchainTarget = {}; // Criar o target a partir da swapchain texture
  static constexpr std::size_t MAX_POST_PROCESSING_TARGETS = 16;
  std::array<Target, MAX_POST_PROCESSING_TARGETS> m_postProcessingTargets{};
  std::size_t m_postProcessingTargetCount = 0;
  SDL_GPUCommandBuffer *m_commandBuffer = nullptr;
};

using TextureId = int32_t;
const TextureId INVALID_TEXTURE_ID = -1;

class TextureManager {
public:
  TextureManager() = default;
  TextureManager(const TextureManager &) = delete;
  TextureManager &operator=(const TextureManager &) = delete;
  ~TextureManager() { destroy(); }
  bool init(Device &device);
  TextureManager &load(const std::string &name, const std::string &path);
  Texture &access(TextureId id);
  Texture &access(const std::string &name);
  TextureId getId(const std::string &name) const;
  std::optional<TextureId> findId(std::string_view name) const;
  void release(TextureId id);
  void destroy();
  bool execute();

private:
  bool beginUploadPass();

  std::vector<Texture> m_textures;
  std::vector<TextureId> m_freeSlots;
  SDL_GPUCommandBuffer *m_uploadCommandBuffer = nullptr;
  SDL_GPUCopyPass *m_copyPass = nullptr;
  SDL_GPUDevice *p_sdlDevice = nullptr;

  std::unordered_map<std::string, TextureId> m_textureMap;
  bool m_error = false;
};

class TargetCreateResult {
public:
  TargetCreateResult(PostProcessingTargetID target, bool error)
      : m_target(target), m_error(error) {}
  PostProcessingTargetID id() const { return m_target; }
  bool error() const { return m_error; }

private:
  PostProcessingTargetID m_target;
  bool m_error;
};

using FontId = int8_t;
const FontId INVALID_FONT = -1;
using FontAtlasId = int32_t;
inline constexpr FontAtlasId INVALID_FONT_ATLAS = -1;

struct Glyph {
  SDL_FRect sourceRect; // Posição no atlas
  float width;
  float height;
  float advance;
};

enum class TextSpacingMode { Kerning, Tracking };

struct TextSpacing {
  TextSpacingMode mode = TextSpacingMode::Kerning;
  float tracking = 0.0f;
};

struct RasterizedGlyph {
  // Superfície com os pixels rasterizados.
  // Pode ser nullptr para glifos sem pixels visíveis.
  SDL_Surface *surface = nullptr;

  // Métricas do glifo, em pixels.
  int minX = 0;
  int maxX = 0;
  int minY = 0;
  int maxY = 0;
  int advance = 0;
};

struct AtlasGlyph {
  SDL_Rect sourceRect; // Posição do glifo no atlas
  int width = 0;
  int height = 0;
  int advance = 0;
};

struct CpuFontAtlas {
  SDL_Surface *surface = nullptr;
  std::unordered_map<Uint32, AtlasGlyph> glyphs;
};

struct FontAtlas {
  SDL_GPUTexture *texture = nullptr;
  TTF_Font *font = nullptr;

  int textureWidth = 0;
  int textureHeight = 0;

  float ascent = 0.0f;
  float lineSkip = 0.0f;

  std::unordered_map<Uint32, Glyph> glyphs;
};

struct alignas(16) SpriteUniforms {
  float destRect[4];
  float sourceRect[4];
  float screenSize[2];
  float textureSize[2];
};

struct alignas(16) TintUniforms {
  float color[4];
};

static_assert(sizeof(SpriteUniforms) == 48);
static_assert(sizeof(TintUniforms) == 16);

using TextId = int32_t;
const TextId INVALID_TEXT = -1;

class TextManager {
public:
  TextManager() = default;
  TextManager(const TextManager &) = delete;
  TextManager &operator=(const TextManager &) = delete;
  ~TextManager() { destroy(); }
  bool init(Device &device);
  FontId loadFont(const std::string &name, const std::string &path,
                  float ptsize);
  void destroy();
  TTF_Font *accessFont(FontId id);
  TTF_Font *accessFont(const std::string &name);
  Texture &accessText(TextId id);
  Texture &accessText(const std::string &name);
  FontId getFontId(const std::string &name);
  TextId getTextId(const std::string &name);

  TextId createText(Window &window, const std::string &text, const Color color);
  TextId createText(Window &window, const std::string &text, const Color color,
                    FontId font);
  TextId createTextWrapped(Window &window, const std::string &text,
                           const Color color, int wrapWidth);
  TextId createTextWrapped(Window &window, const std::string &text,
                           const Color color, int wrapWidth, FontId font);
  bool createAtlas(FontId font, std::string_view extraCharacters = {});
  // Named atlases coexist with the default atlas used by the original APIs.
  FontAtlasId createAtlas(const std::string &name, FontId font,
                          std::string_view extraCharacters = {});
  FontAtlasId getAtlasId(const std::string &name) const;

  Size measureGlyphText(std::string_view text,
                        TextSpacing spacing = {}) const;
  Size measureGlyphTextFromAtlas(FontAtlasId atlas, std::string_view text,
                                 TextSpacing spacing = {}) const;

  void drawText(Frame &frame, GraphicsPipeline &pipeline, Target &target,
                SDL_GPUSampler *fontSampler, std::string_view text, float x,
                float y, SDL_FColor color, const Rect *clip = nullptr,
                TextSpacing spacing = {}, float scaleX = 1, float scaleY = 1);
  void drawTextFromAtlas(Frame &frame, GraphicsPipeline &pipeline, Target &target,
                         SDL_GPUSampler *fontSampler, FontAtlasId atlas,
                         std::string_view text, float x, float y, SDL_FColor color,
                         const Rect *clip = nullptr, TextSpacing spacing = {},
                         float scaleX = 1, float scaleY = 1);

  Texture &getLastText();

private:
  TextId createTextImpl(Window &window, const std::string &text,
                        const Color color, FontId fontId, bool wrapped,
                        int wrapWidth);

  // Codigos para criação do atlas
  void destroyGlyphs(std::unordered_map<Uint32, RasterizedGlyph> &glyphs);
  bool rasterizeGlyphs(TTF_Font *font, std::string_view extraCharacters,
                       std::unordered_map<Uint32, RasterizedGlyph> &glyphs);

  bool
  buildCpuAtlas(const std::unordered_map<Uint32, RasterizedGlyph> &rasterized,
                CpuFontAtlas &atlas, int atlasWidth = 512, int padding = 1);

  SDL_GPUTexture *uploadAtlas(SDL_GPUDevice *device, const CpuFontAtlas &atlas);
  void buildGlyphCache(const CpuFontAtlas &cpuAtlas, TTF_Font *font,
                        FontAtlas &atlas);
  bool buildAtlas(FontId font, std::string_view extraCharacters, FontAtlas &atlas);
  const FontAtlas *findAtlas(FontAtlasId id) const;
  Size measureGlyphTextImpl(const FontAtlas &atlas, std::string_view text,
                            TextSpacing spacing) const;
  void drawTextImpl(Frame &frame, GraphicsPipeline &pipeline, Target &target,
                    SDL_GPUSampler *fontSampler, const FontAtlas &atlas,
                    std::string_view text, float x, float y, SDL_FColor color,
                    const Rect *clip, TextSpacing spacing, float scaleX, float scaleY);

  std::vector<TTF_Font *> m_fonts;
  std::unordered_map<std::string, FontId> m_fontMap;

  std::vector<Texture> m_textTextures;
  std::unordered_map<std::string, TextId> m_textTextureMap;

  std::unordered_map<Uint32, Glyph> glyphs;

  FontAtlas m_fontAtlas;
  std::vector<FontAtlas> m_fontAtlases;
  std::unordered_map<std::string, FontAtlasId> m_atlasMap;

  SDL_GPUDevice *m_sdlGPUDevice = nullptr;
  bool m_ttfInitialized = false;
};

using SpriteId = int32_t;
inline constexpr SpriteId INVALID_SPRITE_ID = -1;

struct SpriteFrame {
  std::string name;
  Rect source;
};

struct SpriteAnimation {
  std::vector<std::size_t> frames;
  Uint32 frameDurationMs = 100;
  bool loop = true;
};

class Sprite {
public:
  SpriteId id() const { return m_id; }
  TextureId textureId() const { return m_textureId; }
  const std::string &name() const { return m_name; }
  const SpriteFrame *frame(std::size_t index) const;
  const SpriteAnimation *animation(std::string_view name) const;
  const SpriteFrame *frame(std::string_view name) const;

private:
  friend class SpriteManager;
  SpriteId m_id = INVALID_SPRITE_ID;
  TextureId m_textureId = INVALID_TEXTURE_ID;
  std::string m_name;
  std::vector<SpriteFrame> m_frames;
  std::unordered_map<std::string, std::size_t> m_frameIndices;
  std::unordered_map<std::string, SpriteAnimation> m_animations;
};

// Runtime playback cursor. It borrows the stable Sprite held by SpriteManager.
class SpriteState {
public:
  bool play(const Sprite &sprite, std::string_view animation);
  void update(Uint64 elapsedMs);
  const SpriteFrame *currentFrame() const;
  SpriteId spriteId() const { return m_sprite ? m_sprite->id() : INVALID_SPRITE_ID; }
  std::string_view animationName() const { return m_animationName; }

private:
  const Sprite *m_sprite = nullptr;
  const SpriteAnimation *m_animation = nullptr;
  std::string m_animationName;
  Uint64 m_elapsedMs = 0;
};

class SpriteManager {
public:
  SpriteManager() = default;
  SpriteManager(const SpriteManager &) = delete;
  SpriteManager &operator=(const SpriteManager &) = delete;

  SpriteId load(const std::string &name, const std::string &definitionPath,
                TextureManager &textures);
  const Sprite &access(SpriteId id) const;
  const Sprite &access(std::string_view name) const;
  SpriteId getId(std::string_view name) const;
  void clear();

private:
  std::vector<std::unique_ptr<Sprite>> m_sprites;
  std::unordered_map<std::string, SpriteId> m_spriteMap;
};

class Renderer {
public:
  Renderer() = default;
  Renderer(const Renderer &) = delete;
  Renderer &operator=(const Renderer &) = delete;
  ~Renderer() { destroy(); }
  bool init(Device &device, WindowId windowId,
            const std::filesystem::path &shaderDirectory = {});
  void destroy();

  void changeWindowTitle(const std::string &title);
  TextureManager &textures();
  SpriteManager &sprites();
  TextManager &texts();
  bool changeSamplerMode(SamplerMode mode);
  SamplerMode getSamplerMode() const;

  std::optional<Frame> begin();
  bool render(Frame &frame);

  TargetCreateResult createPostProcessingTarget(Frame &frame, int width,
                                                int height);

  bool drawRect(Target &target, Rect rect, Color color);
  bool drawRects(Target &target, const std::vector<Rect> &rects, Color color);
  // Vertices are a triangle strip: two endpoints of one edge, then the
  // corresponding endpoints of the opposite edge.
  bool drawQuad(Target &target, const std::array<Pos, 4> &vertices,
                Color color);
  bool drawRadialLight(Target &target, Rect bounds, Color color);
  bool drawRectOutline(Target &target, Rect rect, Color color,
                       float thickness = 1.0f);
  bool drawRectOutlines(Target &target, const std::vector<Rect> &rects,
                        Color color, float thickness = 1.0f);
  void drawTexture(Target &target, const Texture &texture, Rect src, Rect dst);
  void drawTexture(Target &target, const Texture &texture, Rect src, Rect dst,
                   SamplerMode samplerMode);
  // Preserves RGB and multiplies the sampled alpha by opacity, clamped to
  // [0, 1]. Nonfinite opacity draws nothing. Uses the current sampler unless
  // an explicit sampler is supplied; does not change the current sampler.
  void drawTextureOpacity(Target &target, const Texture &texture, Rect src,
                          Rect dst, float opacity);
  void drawTextureOpacity(Target &target, const Texture &texture, Rect src,
                          Rect dst, float opacity, SamplerMode samplerMode);
  // Positive angles rotate clockwise around the center of dst.
  void drawTextureRotated(Target &target, const Texture &texture, Rect src,
                          Rect dst, float angleDegrees);
  void drawTextureRotated(Target &target, const Texture &texture, Rect src,
                          Rect dst, float angleDegrees,
                          SamplerMode samplerMode);
  void drawTextureCircle(Target &target, const Texture &texture, Rect src,
                         Rect dst);
  void drawTextureCircle(Target &target, const Texture &texture, Rect src,
                         Rect dst, SamplerMode samplerMode);
  void drawTextureFullscreen(Target &target, const Texture &source);
  // Adds a premultiplied texture's color to the target, scaled by intensity.
  bool drawTextureAdditive(Target &target, const Texture &source,
                           float intensity = 1.0f);
  // Positioned source rectangle, using the current sampler and target scissor.
  // Black contributes no color; useful for effects authored on black sheets.
  bool drawTextureAdditive(Target &target, const Texture &source, Rect src,
                           Rect dst, float intensity = 1.0f);
  void drawGrayscale(Target &target, const Texture &source);
  void drawGrayscale(Target &target, const Texture &source, Rect src, Rect dst);
  // Hue is an offset in degrees (wrapped at 360). Saturation and value are
  // nonnegative multipliers: (0, 1, 1) preserves color; saturation 0 is grayscale.
  // Resulting saturation/value are clamped to [0, 1]; alpha is preserved.
  void drawHSV(Target &target, const Texture &source, float hueDegrees = 0.0f,
               float saturation = 1.0f, float value = 1.0f);
  void drawHSV(Target &target, const Texture &source, Rect src, Rect dst,
               float hueDegrees = 0.0f, float saturation = 1.0f,
               float value = 1.0f);
  void drawText(Target &target, Texture &texture, Rect src, Rect dst);
  // Multiplies the cached texture's RGBA without rasterizing it again.
  void drawText(Target &target, Texture &texture, Rect src, Rect dst, Color tint);
  bool drawSprite(Target &target, const Sprite &sprite,
                  const SpriteState &state, Rect dst);
  // Draws the state's current frame with the same opacity rules as textures.
  bool drawSpriteOpacity(Target &target, const Sprite &sprite,
                         const SpriteState &state, Rect dst, float opacity);
  void drawTextGlyphs(Frame &frame, Target &target, std::string_view text,
                      int x, int y, Color color = Color::white(),
                      TextSpacing spacing = {});
  Size measureTextGlyphs(std::string_view text,
                         TextSpacing spacing = {}) const;
  // Draws the default atlas into destination, allowing target-pixel scaling.
  void drawTextGlyphs(Frame &frame, Target &target, std::string_view text,
                      Rect destination, Color color = Color::white(),
                      TextSpacing spacing = {});
  void drawTextGlyphs(Frame &frame, Target &target, std::string_view text,
                      int x, int y, Rect clip,
                      Color color = Color::white(),
                      TextSpacing spacing = {});
  Size measureTextGlyphsFromAtlas(FontAtlasId atlas, std::string_view text,
                                  TextSpacing spacing = {}) const;
  void drawTextGlyphsFromAtlas(Frame &frame, Target &target, FontAtlasId atlas,
                               std::string_view text, float x, float y,
                               Color color = Color::white(), TextSpacing spacing = {});
  void drawTextGlyphsFromAtlas(Frame &frame, Target &target, FontAtlasId atlas,
                               std::string_view text, float x, float y, Rect clip,
                               Color color = Color::white(), TextSpacing spacing = {});
  // Fits the measured text into destination, allowing target-pixel scaling.
  void drawTextGlyphsFromAtlas(Frame &frame, Target &target, FontAtlasId atlas,
                               std::string_view text, Rect destination,
                               Color color = Color::white(), TextSpacing spacing = {});

  void test(Frame &frame) {
    drawRect(frame.getSwapchainTarget(), Rect(0, 0, 100, 100),
             Color::error());
  }

  PostProcessingTargetID applyBloom(Frame &frame, const Texture &input);
  // Target applyBlur(Frame &frame, Target &input);
  // Target combine(Frame &frame, Target &bottom, const Texture &source);

private:
  struct CachedTarget {
    SDL_GPUTexture *texture = nullptr;
    int width = 0;
    int height = 0;
    bool usedThisFrame = false;
  };

  SDL_GPUTexture *createPostProcessing(SDL_GPUDevice *device, int width,
                                       int height);
  void drawTexture(Target &target, const Texture &texture, Rect src, Rect dst,
                   SDL_GPUSampler *sampler);
  void drawTextureWithPipeline(Target &target, const Texture &texture, Rect src,
                               Rect dst, SDL_GPUSampler *sampler,
                               GraphicsPipeline &pipeline,
                               float angleDegrees = 0.0f);
  SDL_GPUTexture *acquirePostProcessingTexture(int width, int height);

  GraphicsPipeline m_pipeline;
  GraphicsPipeline m_pipelineAdditive;
  GraphicsPipeline m_pipelinePositionAdditive;
  GraphicsPipeline m_pipelineHSV;
  GraphicsPipeline m_pipelinePositionHSV;
  GraphicsPipeline m_pipelineOpacity;
  GraphicsPipeline m_pipelinePosition;
  GraphicsPipeline m_pipelineRect;
  GraphicsPipeline m_pipelineQuad;
  GraphicsPipeline m_pipelineRadialLight;
  GraphicsPipeline m_pipelineThreshold;
  GraphicsPipeline m_pipelineBlurX;
  GraphicsPipeline m_pipelineBlurY;
  GraphicsPipeline m_pipelineComposition;
  GraphicsPipeline m_pipelineCircle;
  GraphicsPipeline m_pipelineText;
  GraphicsPipeline m_pipelineGlyph;

  Device *m_device = nullptr;
  WindowId m_windowId = INVALID_WINDOW_ID;
  Sampler m_sampler;

  ShaderManager m_shaderManager;
  TextureManager m_manager;
  SpriteManager m_spriteManager;
  TextManager m_textManager;
  std::vector<CachedTarget> m_postProcessingTextures;
};

class GraphicsContext {
public:
  GraphicsContext() = default;
  GraphicsContext(const GraphicsContext &) = delete;
  GraphicsContext &operator=(const GraphicsContext &) = delete;
  ~GraphicsContext() { destroy(); }
  Device &getDevice() { return m_device; }
  Renderer &renderer() { return m_renderer; }
  WindowId windowId();
  // shaderDirectory must contain frag/src and vert/src. If omitted, the
  // context searches the current and parent directories for a shaders folder.
  bool init(int width = 800, int height = 600,
            const std::filesystem::path &shaderDirectory = {});
  void destroy();

private:
  Device m_device;
  Renderer m_renderer;
  WindowId m_window = INVALID_WINDOW_ID;
  bool m_sdlInitialized = false;
};

} // namespace dusk
