#include "graphics.hpp"

#include <algorithm>
#include <cstring>
#include <cmath>
#include <filesystem>
#include <limits>
#include <unordered_set>
#include <utility>

namespace dusk {
namespace {
template <typename Visitor>
void forEachCodepoint(std::string_view text, Visitor &&visit) {
  for (size_t i = 0; i < text.size();) {
    const auto first = static_cast<uint8_t>(text[i]);
    Uint32 codepoint = 0xFFFD;
    size_t length = 0;
    if (first < 0x80) {
      codepoint = first;
      length = 1;
    } else if (first >= 0xC2 && first <= 0xDF) {
      codepoint = first & 0x1F;
      length = 2;
    } else if (first >= 0xE0 && first <= 0xEF) {
      codepoint = first & 0x0F;
      length = 3;
    } else if (first >= 0xF0 && first <= 0xF4) {
      codepoint = first & 0x07;
      length = 4;
    }

    if (length == 0 || i + length > text.size()) {
      visit(0xFFFD);
      ++i;
      continue;
    }
    bool valid = true;
    for (size_t j = 1; j < length; ++j) {
      const auto byte = static_cast<uint8_t>(text[i + j]);
      if ((byte & 0xC0) != 0x80) {
        valid = false;
        break;
      }
      codepoint = (codepoint << 6) | (byte & 0x3F);
    }
    const Uint32 minimum = length == 2 ? 0x80 : length == 3 ? 0x800 : 0x10000;
    if (!valid || (length > 1 && codepoint < minimum) ||
        (codepoint >= 0xD800 && codepoint <= 0xDFFF) || codepoint > 0x10FFFF) {
      visit(0xFFFD);
      ++i;
      continue;
    }
    visit(codepoint);
    i += length;
  }
}

float glyphKerning(TTF_Font *font, Uint32 previous, Uint32 current) {
  int amount = 0;
  return font && TTF_GetGlyphKerning(font, previous, current, &amount)
             ? static_cast<float>(amount)
             : 0.0f;
}
} // namespace

bool TextManager::init(Device &device) {
  if (m_ttfInitialized || !device.pointer()) {
    SDL_Log("Text manager is already initialized or has no GPU device");
    return false;
  }
  if (!TTF_Init()) {
    SDL_Log("Error initializing TTF: %s", SDL_GetError());
    return false;
  }

  m_sdlGPUDevice = device.pointer();
  m_ttfInitialized = true;

  return true;
}

FontId TextManager::loadFont(const std::string &name, const std::string &path,
                             float ptSize) {
  if (!m_ttfInitialized || name.empty() || m_fontMap.contains(name) ||
      m_fonts.size() > static_cast<std::size_t>(std::numeric_limits<FontId>::max())) {
    SDL_Log("Cannot load font '%s' (manager unavailable, duplicate name or full)",
            name.c_str());
    return INVALID_FONT;
  }
  namespace fs = std::filesystem;
  const fs::path assetDirectory =
      fs::is_directory("assets") ? fs::path("assets") : fs::path("../../assets");
  const fs::path alternateDirectory = assetDirectory == fs::path("assets")
                                          ? fs::path("../../assets")
                                          : fs::path("assets");

  fs::path fontPath = assetDirectory / path;
  TTF_Font *font = TTF_OpenFont(fontPath.string().c_str(), ptSize);
  if (!font) {
    fontPath = alternateDirectory / path;
    font = TTF_OpenFont(fontPath.string().c_str(), ptSize);
  }
  if (!font) {
    SDL_Log("Error loading font %s: %s", fontPath.string().c_str(),
            SDL_GetError());
    return INVALID_FONT;
  }

  FontId id = static_cast<FontId>(m_fonts.size());
  m_fonts.emplace_back(font);
  m_fontMap.emplace(name, id);

  return id;
}

void TextManager::destroy() {
  std::for_each(m_fonts.begin(), m_fonts.end(),
                [](TTF_Font *font) { TTF_CloseFont(font); });
  m_fonts.clear();
  m_fontMap.clear();

  SDL_GPUDevice *gpuDevice = m_sdlGPUDevice;
  if (gpuDevice) {
    for (Texture &texture : m_textTextures) {
      if (texture.getTexture()) {
        SDL_ReleaseGPUTexture(gpuDevice, texture.getTexture());
      }
    }
    if (m_fontAtlas.texture) {
      SDL_ReleaseGPUTexture(gpuDevice, m_fontAtlas.texture);
    }
    for (const auto &atlas : m_fontAtlases)
      if (atlas.texture) SDL_ReleaseGPUTexture(gpuDevice, atlas.texture);
  }
  m_textTextures.clear();
  m_textTextureMap.clear();
  m_fontAtlas = FontAtlas{};
  m_fontAtlases.clear();
  m_atlasMap.clear();

  if (m_ttfInitialized) {
    TTF_Quit();
    m_ttfInitialized = false;
  }
  m_sdlGPUDevice = nullptr;
}

TTF_Font *TextManager::accessFont(FontId id) { return m_fonts.at(id); }

TTF_Font *TextManager::accessFont(const std::string &name) {
  return m_fonts.at(m_fontMap.at(name));
}

FontId TextManager::getFontId(const std::string &name) {
  return m_fontMap.at(name);
}

Texture &TextManager::accessText(TextId id) { return m_textTextures.at(id); }

Texture &TextManager::accessText(const std::string &name) {
  return m_textTextures.at(m_textTextureMap.at(name));
}

TextId TextManager::getTextId(const std::string &name) {
  return m_textTextureMap.at(name);
}

TextId TextManager::createText(Window &window, const std::string &text,
                               const Color color, FontId fontId) {
  return createTextImpl(window, text, color, fontId, false, 0);
}

TextId TextManager::createTextWrapped(Window &window, const std::string &text,
                                      const Color color, int wrapWidth) {
  if (m_fonts.empty()) {
    return INVALID_TEXT;
  }
  return createTextWrapped(window, text, color, wrapWidth, 0);
}

TextId TextManager::createTextWrapped(Window &window, const std::string &text,
                                      const Color color, int wrapWidth,
                                      FontId fontId) {
  return createTextImpl(window, text, color, fontId, true, wrapWidth);
}

TextId TextManager::createTextImpl(Window &window, const std::string &text,
                                   const Color color, FontId fontId,
                                   bool wrapped, int wrapWidth) {
  if (!m_sdlGPUDevice || !window.pointer() || fontId < 0 ||
      static_cast<std::size_t>(fontId) >= m_fonts.size() ||
      (wrapped && wrapWidth < 0) || m_textTextures.size() >
          static_cast<std::size_t>(std::numeric_limits<TextId>::max())) {
    return INVALID_TEXT;
  }

  TTF_Font *font = accessFont(fontId);
  SDL_Color sdlColor = color.toSDLColor();
  SDL_Surface *rendered = wrapped
                              ? TTF_RenderText_Blended_Wrapped(
                                    font, text.c_str(), 0, sdlColor, wrapWidth)
                              : TTF_RenderText_Blended(font, text.c_str(), 0,
                                                       sdlColor);

  if (!rendered) {
    SDL_Log("TTF text rendering failed: %s", SDL_GetError());
    return INVALID_TEXT;
  }

  SDL_Surface *surface = SDL_ConvertSurface(rendered, SDL_PIXELFORMAT_RGBA32);

  SDL_DestroySurface(rendered);

  if (!surface)
    return INVALID_TEXT;

  if (surface->w <= 0 || surface->h <= 0 ||
      static_cast<Uint64>(surface->w) * surface->h * 4 >
          std::numeric_limits<Uint32>::max()) {
    SDL_DestroySurface(surface);
    return INVALID_TEXT;
  }

  int textWidth = surface->w;
  int textHeight = surface->h;

  SDL_GPUTextureCreateInfo textureInfo{};
  textureInfo.type = SDL_GPU_TEXTURETYPE_2D;
  textureInfo.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
  textureInfo.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
  textureInfo.width = surface->w;
  textureInfo.height = surface->h;
  textureInfo.layer_count_or_depth = 1;
  textureInfo.num_levels = 1;
  textureInfo.sample_count = SDL_GPU_SAMPLECOUNT_1;

  SDL_GPUTexture *textTexture =
      SDL_CreateGPUTexture(m_sdlGPUDevice, &textureInfo);

  if (!textTexture) {
    SDL_DestroySurface(surface);
    return INVALID_TEXT;
  }

  const Uint32 dataSize =
      static_cast<Uint32>(static_cast<Uint64>(surface->w) * surface->h * 4);

  SDL_GPUTransferBufferCreateInfo transferInfo{};
  transferInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
  transferInfo.size = dataSize;

  SDL_GPUTransferBuffer *transfer =
      SDL_CreateGPUTransferBuffer(m_sdlGPUDevice, &transferInfo);

  if (!transfer) {
    SDL_DestroySurface(surface);
    SDL_ReleaseGPUTexture(m_sdlGPUDevice, textTexture);
    return INVALID_TEXT;
  }

  void *mapped = SDL_MapGPUTransferBuffer(m_sdlGPUDevice, transfer, false);

  if (!mapped) {
    SDL_ReleaseGPUTransferBuffer(m_sdlGPUDevice, transfer);
    SDL_DestroySurface(surface);
    SDL_ReleaseGPUTexture(m_sdlGPUDevice, textTexture);
    return INVALID_TEXT;
  }

  auto *dst = static_cast<Uint8 *>(mapped);
  auto *src = static_cast<const Uint8 *>(surface->pixels);

  for (int y = 0; y < surface->h; ++y) {
    std::memcpy(dst + y * surface->w * 4, src + y * surface->pitch,
                surface->w * 4);
  }

  SDL_UnmapGPUTransferBuffer(m_sdlGPUDevice, transfer);
  SDL_DestroySurface(surface);

  SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(m_sdlGPUDevice);

  if (!cmd) {
    SDL_ReleaseGPUTransferBuffer(m_sdlGPUDevice, transfer);
    SDL_ReleaseGPUTexture(m_sdlGPUDevice, textTexture);
    return INVALID_TEXT;
  }

  SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
  if (!copy) {
    SDL_CancelGPUCommandBuffer(cmd);
    SDL_ReleaseGPUTransferBuffer(m_sdlGPUDevice, transfer);
    SDL_ReleaseGPUTexture(m_sdlGPUDevice, textTexture);
    return INVALID_TEXT;
  }

  SDL_GPUTextureTransferInfo source{};
  source.transfer_buffer = transfer;
  source.offset = 0;
  source.pixels_per_row = textWidth;
  source.rows_per_layer = textHeight;

  SDL_GPUTextureRegion destination{};
  destination.texture = textTexture;
  destination.mip_level = 0;
  destination.layer = 0;
  destination.x = 0;
  destination.y = 0;
  destination.z = 0;
  destination.w = textWidth;
  destination.h = textHeight;
  destination.d = 1;

  SDL_UploadToGPUTexture(copy, &source, &destination, false);

  SDL_EndGPUCopyPass(copy);

  const bool submitted = SDL_SubmitGPUCommandBuffer(cmd);

  SDL_ReleaseGPUTransferBuffer(m_sdlGPUDevice, transfer);
  if (!submitted) {
    SDL_ReleaseGPUTexture(m_sdlGPUDevice, textTexture);
    return INVALID_TEXT;
  }

  TextId id = static_cast<TextId>(m_textTextures.size());
  m_textTextures.emplace_back(textTexture, textWidth, textHeight);
  m_textTextureMap.insert_or_assign(text, id);
  return id;
}

TextId TextManager::createText(Window &window, const std::string &text,
                               const Color color) {
  if (m_fonts.empty()) {
    return INVALID_TEXT;
  }
  return createText(window, text, color, 0);
}

Texture &TextManager::getLastText() { return m_textTextures.back(); }

bool TextManager::createAtlas(FontId font, std::string_view extraCharacters) {
  FontAtlas atlas;
  if (!buildAtlas(font, extraCharacters, atlas)) return false;
  if (m_fontAtlas.texture)
    SDL_ReleaseGPUTexture(m_sdlGPUDevice, m_fontAtlas.texture);
  m_fontAtlas = std::move(atlas);
  return true;
}

FontAtlasId TextManager::createAtlas(const std::string &name, FontId font,
                                    std::string_view extraCharacters) {
  if (name.empty() || m_atlasMap.contains(name) ||
      m_fontAtlases.size() > size_t(std::numeric_limits<FontAtlasId>::max()))
    return INVALID_FONT_ATLAS;
  FontAtlas atlas;
  if (!buildAtlas(font, extraCharacters, atlas)) return INVALID_FONT_ATLAS;
  const auto id = static_cast<FontAtlasId>(m_fontAtlases.size());
  m_fontAtlases.push_back(std::move(atlas));
  m_atlasMap.emplace(name, id);
  return id;
}

FontAtlasId TextManager::getAtlasId(const std::string &name) const {
  const auto it = m_atlasMap.find(name);
  return it == m_atlasMap.end() ? INVALID_FONT_ATLAS : it->second;
}

const FontAtlas *TextManager::findAtlas(FontAtlasId id) const {
  return id >= 0 && size_t(id) < m_fontAtlases.size() ? &m_fontAtlases[id] : nullptr;
}

bool TextManager::buildAtlas(FontId font, std::string_view extraCharacters,
                              FontAtlas &result) {
  if (!m_sdlGPUDevice || font < 0 ||
      static_cast<std::size_t>(font) >= m_fonts.size()) {
    return false;
  }

  std::unordered_map<Uint32, RasterizedGlyph> glyphs;

  if (!rasterizeGlyphs(accessFont(font), extraCharacters, glyphs))
    return false;

  CpuFontAtlas atlas;

  if (!buildCpuAtlas(glyphs, atlas)) {
    destroyGlyphs(glyphs);
    return false;
  }

  SDL_GPUTexture *texture = uploadAtlas(m_sdlGPUDevice, atlas);
  if (!texture) {
    SDL_DestroySurface(atlas.surface);
    destroyGlyphs(glyphs);
    return false;
  }

  buildGlyphCache(atlas, accessFont(font), result);
  result.font = accessFont(font);
  SDL_DestroySurface(atlas.surface);
  destroyGlyphs(glyphs);

  result.texture = texture;

  return true;
}

Size TextManager::measureGlyphText(std::string_view text, TextSpacing spacing) const {
  return measureGlyphTextImpl(m_fontAtlas, text, spacing);
}

Size TextManager::measureGlyphTextFromAtlas(FontAtlasId id, std::string_view text,
                                           TextSpacing spacing) const {
  const auto *atlas = findAtlas(id);
  return atlas ? measureGlyphTextImpl(*atlas, text, spacing) : Size{};
}

Size TextManager::measureGlyphTextImpl(const FontAtlas &atlas,
                                       std::string_view text, TextSpacing spacing) const {
  float lineWidth = 0.0f;
  float maxWidth = 0.0f;
  size_t lines = 1;
  Uint32 previous = 0;
  bool hasPrevious = false;
  forEachCodepoint(text, [&](Uint32 ch) {
    if (ch == '\n') {
      maxWidth = std::max(maxWidth, lineWidth);
      lineWidth = 0.0f;
      ++lines;
      hasPrevious = false;
      return;
    }
    const auto it = atlas.glyphs.find(ch);
    if (it == atlas.glyphs.end()) {
      hasPrevious = false;
      return;
    }
    if (hasPrevious) {
      lineWidth += spacing.mode == TextSpacingMode::Tracking
                       ? spacing.tracking
                       : glyphKerning(atlas.font, previous, ch);
    }
    lineWidth += it->second.advance;
    previous = ch;
    hasPrevious = true;
  });
  maxWidth = std::max(maxWidth, lineWidth);
  return {maxWidth, text.empty() ? 0.0f : atlas.lineSkip * lines};
}

void TextManager::drawText(Frame &frame, GraphicsPipeline &pipeline,
                           Target &target, SDL_GPUSampler *fontSampler,
                           std::string_view text, float x, float y,
                           SDL_FColor color, const Rect *clip,
                           TextSpacing spacing, float scaleX, float scaleY) {
  drawTextImpl(frame, pipeline, target, fontSampler, m_fontAtlas, text,
               x, y, color, clip, spacing, scaleX, scaleY);
}

void TextManager::drawTextFromAtlas(Frame &frame, GraphicsPipeline &pipeline,
                                    Target &target, SDL_GPUSampler *fontSampler,
                                    FontAtlasId id, std::string_view text,
                                    float x, float y, SDL_FColor color,
                                    const Rect *clip, TextSpacing spacing,
                                    float scaleX, float scaleY) {
  if (const auto *atlas = findAtlas(id))
    drawTextImpl(frame, pipeline, target, fontSampler, *atlas, text,
                 x, y, color, clip, spacing, scaleX, scaleY);
}

void TextManager::drawTextImpl(Frame &frame, GraphicsPipeline &pipeline,
                               Target &target, SDL_GPUSampler *fontSampler,
                               const FontAtlas &atlas, std::string_view text,
                               float x, float y, SDL_FColor color,
                               const Rect *clip, TextSpacing spacing,
                               float scaleX, float scaleY) {
  if (text.empty() || !atlas.texture || !target.getRenderPass() ||
      !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(scaleX) ||
      !std::isfinite(scaleY) || scaleX <= 0 || scaleY <= 0)
    return;

  SDL_GPURenderPass *renderPass = target.getRenderPass();

  SDL_BindGPUGraphicsPipeline(renderPass, pipeline.getPipeline());

  SDL_GPUTextureSamplerBinding m_fontBinding{atlas.texture, fontSampler};

  // O método pressupõe que o pipeline já foi vinculado.
  // Também pressupõe que o sampler da fonte está disponível.
  SDL_BindGPUFragmentSamplers(renderPass, 0, &m_fontBinding, 1);

  const TintUniforms tint{{color.r, color.g, color.b, color.a}};

  SDL_PushGPUFragmentUniformData(frame.getCommandBuffer(), 0, &tint,
                                 sizeof(tint));

  float cursorX = x;
  float cursorY = y;
  Uint32 previous = 0;
  bool hasPrevious = false;

  // // Neste exemplo, y representa o topo da linha de texto.
  // const float baselineY = y + atlas.ascent;

  forEachCodepoint(text, [&](Uint32 ch) {
    if (ch == '\n') {
      cursorY += atlas.lineSkip * scaleY;
      cursorX = x;
      hasPrevious = false;
      return;
    }

    auto it = atlas.glyphs.find(ch);

    if (it == atlas.glyphs.end()) {
      hasPrevious = false;
      return;
    }

    const Glyph &glyph = it->second;
    if (hasPrevious) {
      cursorX += (spacing.mode == TextSpacingMode::Tracking
                      ? spacing.tracking
                      : glyphKerning(atlas.font, previous, ch)) * scaleX;
    }
    previous = ch;
    hasPrevious = true;
    const float glyphX = cursorX;
    cursorX += glyph.advance * scaleX;

    if (glyph.width > 0.0f && glyph.height > 0.0f) {
      float drawX = glyphX;
      float drawY = cursorY;
      float drawW = glyph.width * scaleX;
      float drawH = glyph.height * scaleY;
      float sourceX = glyph.sourceRect.x;
      float sourceY = glyph.sourceRect.y;
      float sourceW = glyph.sourceRect.w;
      float sourceH = glyph.sourceRect.h;
      if (clip) {
        const float left = std::max(drawX, clip->x);
        const float top = std::max(drawY, clip->y);
        const float right = std::min(drawX + drawW, clip->x + clip->w);
        const float bottom = std::min(drawY + drawH, clip->y + clip->h);
        if (right <= left || bottom <= top) {
          return;
        }
        const float sourceScaleX = sourceW / drawW;
        const float sourceScaleY = sourceH / drawH;
        sourceX += (left - drawX) * sourceScaleX;
        sourceY += (top - drawY) * sourceScaleY;
        sourceW = (right - left) * sourceScaleX;
        sourceH = (bottom - top) * sourceScaleY;
        drawX = left;
        drawY = top;
        drawW = right - left;
        drawH = bottom - top;
      }
      const SpriteUniforms uniforms{
          {drawX, drawY, drawW, drawH},
          {sourceX, sourceY, sourceW, sourceH},
          {static_cast<float>(target.width()),
           static_cast<float>(target.height())},
          {static_cast<float>(atlas.textureWidth),
           static_cast<float>(atlas.textureHeight)}};

      SDL_PushGPUVertexUniformData(frame.getCommandBuffer(), 0, &uniforms,
                                   sizeof(uniforms));

      SDL_DrawGPUPrimitives(renderPass,
                            4, // Vértices
                            1, // Instâncias
                            0, 0);
    }

    // O cursor já avançou inclusive para espaços.
  });
}

void TextManager::destroyGlyphs(
    std::unordered_map<Uint32, RasterizedGlyph> &glyphs) {
  for (auto &[codepoint, glyph] : glyphs) {
    if (glyph.surface) {
      SDL_DestroySurface(glyph.surface);
      glyph.surface = nullptr;
    }
  }

  glyphs.clear();
}

bool TextManager::rasterizeGlyphs(
    TTF_Font *font, std::string_view extraCharacters,
    std::unordered_map<Uint32, RasterizedGlyph> &glyphs) {
  if (!font)
    return false;

  destroyGlyphs(glyphs);

  // Branco: o RGB pode ser usado como máscara de cobertura.
  const SDL_Color white{255, 255, 255, 255};

  std::unordered_set<Uint32> codepoints;
  for (Uint32 ch = 32; ch <= 126; ++ch) codepoints.insert(ch);
  for (Uint32 ch = 0xA0; ch <= 0x024F; ++ch) codepoints.insert(ch);
  for (Uint32 ch = 0x0300; ch <= 0x036F; ++ch) codepoints.insert(ch);
  forEachCodepoint(extraCharacters, [&](Uint32 ch) {
    if (ch >= 32 && ch <= 0x10FFFF) codepoints.insert(ch);
  });

  for (Uint32 ch : codepoints) {
    RasterizedGlyph glyph{};

    if (!TTF_GetGlyphMetrics(font, ch, &glyph.minX, &glyph.maxX, &glyph.minY,
                             &glyph.maxY, &glyph.advance)) {
      // A fonte não contém este codepoint; os demais glifos continuam válidos.
      continue;
    }

    // Alguns codepoints válidos, como marcas de largura zero, não têm área
    // rasterizável. Mantenha suas métricas, mas não tente criar uma superfície.
    if (glyph.maxX > glyph.minX && glyph.maxY > glyph.minY) {
      glyph.surface = TTF_RenderGlyph_Blended(font, ch, white);
      if (!glyph.surface) {
        const char *error = SDL_GetError();
        if (error && std::strstr(error, "zero width")) {
          SDL_ClearError();
        } else {
          SDL_Log("Falha ao rasterizar glifo %u: %s", ch,
                  error ? error : "erro desconhecido");
          destroyGlyphs(glyphs);
          return false;
        }
      }
    }

    glyphs.emplace(ch, glyph);
  }

  return true;
}

bool TextManager::buildCpuAtlas(
    const std::unordered_map<Uint32, RasterizedGlyph> &rasterized,
    CpuFontAtlas &atlas, int atlasWidth, int padding) {
  // Altura necessária para todos os glifos.
  int totalHeight = padding;
  int x = padding;
  int y = padding;
  int rowHeight = 0;

  for (const auto &[ch, g] : rasterized) {
    if (!g.surface)
      continue;

    if (x + g.surface->w + padding > atlasWidth) {
      x = padding;
      y += rowHeight + padding;
      rowHeight = 0;
    }

    x += g.surface->w + padding;
    rowHeight = std::max(rowHeight, g.surface->h);
  }

  totalHeight = y + rowHeight + padding;

  // Criar uma superfície RGBA32 transparente.
  atlas.surface =
      SDL_CreateSurface(atlasWidth, totalHeight, SDL_PIXELFORMAT_RGBA32);

  if (!atlas.surface)
    return false;

  // Inicializar com transparência.
  if (!SDL_FillSurfaceRect(atlas.surface, nullptr,
                           SDL_MapSurfaceRGBA(atlas.surface, 255, 255, 255, 0))) {
    SDL_DestroySurface(atlas.surface);
    atlas.surface = nullptr;
    return false;
  }

  // Segunda passagem: copiar cada glifo.
  x = padding;
  y = padding;
  rowHeight = 0;

  for (const auto &[ch, g] : rasterized) {
    AtlasGlyph entry{};
    entry.advance = g.advance;

    if (g.surface) {
      if (x + g.surface->w + padding > atlasWidth) {
        x = padding;
        y += rowHeight + padding;
        rowHeight = 0;
      }

      SDL_Rect dst{x, y, g.surface->w, g.surface->h};

      if (!SDL_BlitSurface(g.surface, nullptr, atlas.surface, &dst)) {
        SDL_DestroySurface(atlas.surface);
        atlas.surface = nullptr;
        return false;
      }

      entry.sourceRect = dst;
      entry.width = dst.w;
      entry.height = dst.h;

      x += g.surface->w + padding;
      rowHeight = std::max(rowHeight, g.surface->h);
    }

    // Espaços também precisam existir no mapa:
    // não têm retângulo visível, mas possuem advance.
    atlas.glyphs.emplace(ch, entry);
  }

  return true;
}

SDL_GPUTexture *TextManager::uploadAtlas(SDL_GPUDevice *device,
                                         const CpuFontAtlas &atlas) {
  if (!device || !atlas.surface)
    return nullptr;

  const int width = atlas.surface->w;
  const int height = atlas.surface->h;

  // O atlas foi criado como SDL_PIXELFORMAT_RGBA32.
  // Seu layout de bytes é compatível com RGBA8 UNORM.
  const Uint32 bytesPerPixel = 4;
  const Uint32 rowBytes = width * bytesPerPixel;
  const Uint32 totalBytes = rowBytes * height;

  SDL_GPUTextureCreateInfo textureInfo{};
  textureInfo.type = SDL_GPU_TEXTURETYPE_2D;
  textureInfo.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
  textureInfo.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
  textureInfo.width = width;
  textureInfo.height = height;
  textureInfo.layer_count_or_depth = 1;
  textureInfo.num_levels = 1;
  textureInfo.sample_count = SDL_GPU_SAMPLECOUNT_1;

  SDL_GPUTexture *texture = SDL_CreateGPUTexture(device, &textureInfo);

  if (!texture)
    return nullptr;

  SDL_GPUTransferBufferCreateInfo transferInfo{};
  transferInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
  transferInfo.size = totalBytes;

  SDL_GPUTransferBuffer *transfer =
      SDL_CreateGPUTransferBuffer(device, &transferInfo);

  if (!transfer) {
    SDL_ReleaseGPUTexture(device, texture);
    return nullptr;
  }

  auto *mapped =
      static_cast<Uint8 *>(SDL_MapGPUTransferBuffer(device, transfer, false));

  if (!mapped) {
    SDL_ReleaseGPUTransferBuffer(device, transfer);
    SDL_ReleaseGPUTexture(device, texture);
    return nullptr;
  }

  // Copiar linha por linha, respeitando o pitch de origem.
  const auto *source = static_cast<const Uint8 *>(atlas.surface->pixels);

  for (int row = 0; row < height; ++row) {
    std::memcpy(mapped + row * rowBytes, source + row * atlas.surface->pitch,
                rowBytes);
  }

  SDL_UnmapGPUTransferBuffer(device, transfer);

  SDL_GPUCommandBuffer *commandBuffer = SDL_AcquireGPUCommandBuffer(device);

  if (!commandBuffer) {
    SDL_ReleaseGPUTransferBuffer(device, transfer);
    SDL_ReleaseGPUTexture(device, texture);
    return nullptr;
  }

  SDL_GPUCopyPass *copyPass = SDL_BeginGPUCopyPass(commandBuffer);
  if (!copyPass) {
    SDL_CancelGPUCommandBuffer(commandBuffer);
    SDL_ReleaseGPUTransferBuffer(device, transfer);
    SDL_ReleaseGPUTexture(device, texture);
    return nullptr;
  }

  SDL_GPUTextureTransferInfo sourceInfo{};
  sourceInfo.transfer_buffer = transfer;
  sourceInfo.offset = 0;
  sourceInfo.pixels_per_row = width;
  sourceInfo.rows_per_layer = height;

  SDL_GPUTextureRegion destinationInfo{};
  destinationInfo.texture = texture;
  destinationInfo.mip_level = 0;
  destinationInfo.layer = 0;
  destinationInfo.x = 0;
  destinationInfo.y = 0;
  destinationInfo.z = 0;
  destinationInfo.w = width;
  destinationInfo.h = height;
  destinationInfo.d = 1;

  SDL_UploadToGPUTexture(copyPass, &sourceInfo, &destinationInfo, false);

  SDL_EndGPUCopyPass(copyPass);

  if (!SDL_SubmitGPUCommandBuffer(commandBuffer)) {
    // O estado do upload deve ser tratado como falha.
    // Não reutilize a textura como se estivesse pronta.
    SDL_ReleaseGPUTransferBuffer(device, transfer);
    SDL_ReleaseGPUTexture(device, texture);
    return nullptr;
  }

  // Exemplo simples para upload durante a inicialização.
  // Em produção, prefira gerenciar a conclusão por fence
  // ou manter o transfer buffer até a GPU terminar.
  if (!SDL_WaitForGPUIdle(device)) {
    SDL_ReleaseGPUTransferBuffer(device, transfer);
    SDL_ReleaseGPUTexture(device, texture);
    return nullptr;
  }

  SDL_ReleaseGPUTransferBuffer(device, transfer);

  return texture;
}

void TextManager::buildGlyphCache(const CpuFontAtlas &cpuAtlas,
                                  TTF_Font *font, FontAtlas &atlas) {
  atlas.textureWidth = cpuAtlas.surface->w;
  atlas.textureHeight = cpuAtlas.surface->h;

  atlas.ascent = static_cast<float>(TTF_GetFontAscent(font));

  atlas.lineSkip = static_cast<float>(TTF_GetFontLineSkip(font));

  atlas.glyphs.clear();
  atlas.glyphs.reserve(cpuAtlas.glyphs.size());

  for (const auto &[codepoint, source] : cpuAtlas.glyphs) {
    Glyph glyph{};

    glyph.sourceRect = SDL_FRect{static_cast<float>(source.sourceRect.x),
                                 static_cast<float>(source.sourceRect.y),
                                 static_cast<float>(source.sourceRect.w),
                                 static_cast<float>(source.sourceRect.h)};

    // glyph.bearingX = static_cast<float>(source.bearingX);
    // glyph.bearingY = static_cast<float>(source.bearingY);

    glyph.width = glyph.sourceRect.w;
    glyph.height = glyph.sourceRect.h;

    glyph.advance = static_cast<float>(source.advance);

    atlas.glyphs.emplace(codepoint, glyph);
  }
}
} // namespace dusk
