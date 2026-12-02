#include "graphics.hpp"

#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <variant>

namespace dusk {
namespace {

struct JsonValue {
  using Array = std::vector<JsonValue>;
  using Object = std::unordered_map<std::string, JsonValue>;
  using Value = std::variant<std::nullptr_t, bool, double, std::string, Array,
                             Object>;
  Value value;

  const Object *object() const { return std::get_if<Object>(&value); }
  const Array *array() const { return std::get_if<Array>(&value); }
  const std::string *string() const { return std::get_if<std::string>(&value); }
  const double *number() const { return std::get_if<double>(&value); }
  const bool *boolean() const { return std::get_if<bool>(&value); }
};

class JsonParser {
public:
  explicit JsonParser(std::string_view input) : m_input(input) {}

  bool parse(JsonValue &value) {
    skipWhitespace();
    if (!parseValue(value, 0)) return false;
    skipWhitespace();
    if (m_position != m_input.size()) return fail("unexpected trailing data");
    return true;
  }

  const std::string &error() const { return m_error; }

private:
  bool fail(std::string_view message) {
    if (m_error.empty()) {
      m_error = std::string(message) + " at byte " +
                std::to_string(m_position);
    }
    return false;
  }

  void skipWhitespace() {
    while (m_position < m_input.size()) {
      const char c = m_input[m_position];
      if (c != ' ' && c != '\n' && c != '\r' && c != '\t') break;
      ++m_position;
    }
  }

  bool consume(char expected) {
    skipWhitespace();
    if (m_position >= m_input.size() || m_input[m_position] != expected) {
      return false;
    }
    ++m_position;
    return true;
  }

  static void appendUtf8(std::string &output, Uint32 codepoint) {
    if (codepoint <= 0x7F) {
      output.push_back(static_cast<char>(codepoint));
    } else if (codepoint <= 0x7FF) {
      output.push_back(static_cast<char>(0xC0 | (codepoint >> 6)));
      output.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    } else if (codepoint <= 0xFFFF) {
      output.push_back(static_cast<char>(0xE0 | (codepoint >> 12)));
      output.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
      output.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    } else {
      output.push_back(static_cast<char>(0xF0 | (codepoint >> 18)));
      output.push_back(static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F)));
      output.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
      output.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    }
  }

  bool parseHexQuad(Uint32 &value) {
    if (m_position + 4 > m_input.size()) return fail("incomplete unicode escape");
    value = 0;
    for (int i = 0; i < 4; ++i) {
      const char c = m_input[m_position++];
      value <<= 4;
      if (c >= '0' && c <= '9') value |= static_cast<Uint32>(c - '0');
      else if (c >= 'a' && c <= 'f') value |= static_cast<Uint32>(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') value |= static_cast<Uint32>(c - 'A' + 10);
      else return fail("invalid unicode escape");
    }
    return true;
  }

  bool parseString(std::string &output) {
    if (!consume('"')) return fail("expected string");
    while (m_position < m_input.size()) {
      const unsigned char c = static_cast<unsigned char>(m_input[m_position++]);
      if (c == '"') return true;
      if (c < 0x20) return fail("control character in string");
      if (c != '\\') {
        output.push_back(static_cast<char>(c));
        continue;
      }
      if (m_position >= m_input.size()) return fail("incomplete escape");
      switch (m_input[m_position++]) {
      case '"': output.push_back('"'); break;
      case '\\': output.push_back('\\'); break;
      case '/': output.push_back('/'); break;
      case 'b': output.push_back('\b'); break;
      case 'f': output.push_back('\f'); break;
      case 'n': output.push_back('\n'); break;
      case 'r': output.push_back('\r'); break;
      case 't': output.push_back('\t'); break;
      case 'u': {
        Uint32 codepoint = 0;
        if (!parseHexQuad(codepoint)) return false;
        if (codepoint >= 0xD800 && codepoint <= 0xDBFF) {
          if (m_position + 2 > m_input.size() || m_input[m_position] != '\\' ||
              m_input[m_position + 1] != 'u') {
            return fail("missing low surrogate");
          }
          m_position += 2;
          Uint32 low = 0;
          if (!parseHexQuad(low)) return false;
          if (low < 0xDC00 || low > 0xDFFF) return fail("invalid low surrogate");
          codepoint = 0x10000 + ((codepoint - 0xD800) << 10) + (low - 0xDC00);
        } else if (codepoint >= 0xDC00 && codepoint <= 0xDFFF) {
          return fail("unexpected low surrogate");
        }
        appendUtf8(output, codepoint);
        break;
      }
      default: return fail("invalid string escape");
      }
    }
    return fail("unterminated string");
  }

  bool parseNumber(JsonValue &value) {
    const std::size_t start = m_position;
    if (m_input[m_position] == '-') ++m_position;
    if (m_position >= m_input.size()) return fail("invalid number");
    if (m_input[m_position] == '0') {
      ++m_position;
    } else {
      if (m_input[m_position] < '1' || m_input[m_position] > '9')
        return fail("invalid number");
      while (m_position < m_input.size() && m_input[m_position] >= '0' &&
             m_input[m_position] <= '9') ++m_position;
    }
    if (m_position < m_input.size() && m_input[m_position] == '.') {
      ++m_position;
      const std::size_t fractionStart = m_position;
      while (m_position < m_input.size() && m_input[m_position] >= '0' &&
             m_input[m_position] <= '9') ++m_position;
      if (fractionStart == m_position) return fail("invalid number fraction");
    }
    if (m_position < m_input.size() &&
        (m_input[m_position] == 'e' || m_input[m_position] == 'E')) {
      ++m_position;
      if (m_position < m_input.size() &&
          (m_input[m_position] == '+' || m_input[m_position] == '-')) ++m_position;
      const std::size_t exponentStart = m_position;
      while (m_position < m_input.size() && m_input[m_position] >= '0' &&
             m_input[m_position] <= '9') ++m_position;
      if (exponentStart == m_position) return fail("invalid number exponent");
    }
    double number = 0.0;
    const auto parsed = std::from_chars(m_input.data() + start,
                                        m_input.data() + m_position, number);
    if (parsed.ec != std::errc{} || !std::isfinite(number))
      return fail("number out of range");
    value.value = number;
    return true;
  }

  bool parseValue(JsonValue &value, std::size_t depth) {
    if (depth > 64) return fail("maximum nesting depth exceeded");
    skipWhitespace();
    if (m_position >= m_input.size()) return fail("unexpected end of input");
    const char c = m_input[m_position];
    if (c == '{') {
      ++m_position;
      JsonValue::Object object;
      skipWhitespace();
      if (consume('}')) { value.value = std::move(object); return true; }
      while (true) {
        std::string key;
        if (!parseString(key) || !consume(':')) return fail("invalid object member");
        JsonValue member;
        if (!parseValue(member, depth + 1)) return false;
        if (!object.emplace(std::move(key), std::move(member)).second)
          return fail("duplicate object key");
        if (consume('}')) break;
        if (!consume(',')) return fail("expected comma in object");
      }
      value.value = std::move(object);
      return true;
    }
    if (c == '[') {
      ++m_position;
      JsonValue::Array array;
      skipWhitespace();
      if (consume(']')) { value.value = std::move(array); return true; }
      while (true) {
        JsonValue element;
        if (!parseValue(element, depth + 1)) return false;
        array.emplace_back(std::move(element));
        if (consume(']')) break;
        if (!consume(',')) return fail("expected comma in array");
      }
      value.value = std::move(array);
      return true;
    }
    if (c == '"') {
      std::string string;
      if (!parseString(string)) return false;
      value.value = std::move(string);
      return true;
    }
    if (c == '-' || (c >= '0' && c <= '9')) return parseNumber(value);
    if (m_input.substr(m_position, 4) == "true") {
      m_position += 4; value.value = true; return true;
    }
    if (m_input.substr(m_position, 5) == "false") {
      m_position += 5; value.value = false; return true;
    }
    if (m_input.substr(m_position, 4) == "null") {
      m_position += 4; value.value = nullptr; return true;
    }
    return fail("invalid value");
  }

  std::string_view m_input;
  std::size_t m_position = 0;
  std::string m_error;
};

const JsonValue *member(const JsonValue::Object &object, std::string_view key) {
  const auto it = object.find(std::string(key));
  return it == object.end() ? nullptr : &it->second;
}

bool requiredString(const JsonValue::Object &object, std::string_view key,
                    std::string &output) {
  const JsonValue *value = member(object, key);
  if (!value || !value->string() || value->string()->empty()) return false;
  output = *value->string();
  return true;
}

bool requiredUint(const JsonValue::Object &object, std::string_view key,
                  Uint32 &output, bool allowZero = false) {
  const JsonValue *value = member(object, key);
  if (!value || !value->number()) return false;
  const double number = *value->number();
  if (number < (allowZero ? 0.0 : 1.0) ||
      number > std::numeric_limits<Uint32>::max() || std::floor(number) != number)
    return false;
  output = static_cast<Uint32>(number);
  return true;
}

std::optional<std::filesystem::path> locateAsset(const std::string &path) {
  namespace fs = std::filesystem;
  const fs::path requested(path);
  const std::array candidates{requested, fs::path("assets") / requested,
                              fs::path("../../assets") / requested};
  for (const fs::path &candidate : candidates) {
    std::error_code error;
    if (fs::is_regular_file(candidate, error)) return candidate;
  }
  return std::nullopt;
}

} // namespace

const SpriteFrame *Sprite::frame(std::size_t index) const {
  return index < m_frames.size() ? &m_frames[index] : nullptr;
}

const SpriteAnimation *Sprite::animation(std::string_view name) const {
  const auto it = m_animations.find(std::string(name));
  return it == m_animations.end() ? nullptr : &it->second;
}

const SpriteFrame *Sprite::frame(std::string_view name) const {
  const auto it = m_frameIndices.find(std::string(name));
  return it == m_frameIndices.end() ? nullptr : frame(it->second);
}

bool SpriteState::play(const Sprite &sprite, std::string_view animationName) {
  const SpriteAnimation *animation = sprite.animation(animationName);
  if (!animation || animation->frames.empty() || animation->frameDurationMs == 0)
    return false;
  m_sprite = &sprite;
  m_animation = animation;
  m_animationName = animationName;
  m_elapsedMs = 0;
  return true;
}

void SpriteState::update(Uint64 elapsedMs) {
  if (!m_animation || m_animation->frames.empty()) return;
  const Uint64 duration = m_animation->frameDurationMs;
  const Uint64 total = duration * m_animation->frames.size();
  if (m_animation->loop) {
    const Uint64 delta = elapsedMs % total;
    m_elapsedMs = m_elapsedMs >= total - delta
                      ? m_elapsedMs - (total - delta)
                      : m_elapsedMs + delta;
  } else {
    const Uint64 remaining = total - 1 - m_elapsedMs;
    m_elapsedMs += std::min(elapsedMs, remaining);
  }
}

const SpriteFrame *SpriteState::currentFrame() const {
  if (!m_sprite || !m_animation || m_animation->frames.empty()) return nullptr;
  const std::size_t frameIndex = static_cast<std::size_t>(
      m_elapsedMs / m_animation->frameDurationMs);
  return m_sprite->frame(m_animation->frames[
      std::min(frameIndex, m_animation->frames.size() - 1)]);
}

SpriteId SpriteManager::load(const std::string &name,
                             const std::string &definitionPath,
                             TextureManager &textures) {
  if (name.empty() || m_spriteMap.contains(name)) {
    SDL_Log("Sprite name is empty or already loaded: %s", name.c_str());
    return INVALID_SPRITE_ID;
  }
  const auto path = locateAsset(definitionPath);
  if (!path) {
    SDL_Log("Sprite definition not found: %s", definitionPath.c_str());
    return INVALID_SPRITE_ID;
  }
  std::ifstream file(*path, std::ios::binary);
  const std::string contents((std::istreambuf_iterator<char>(file)),
                             std::istreambuf_iterator<char>());
  if (!file.good() && !file.eof()) {
    SDL_Log("Failed to read sprite definition: %s", path->string().c_str());
    return INVALID_SPRITE_ID;
  }

  JsonValue rootValue;
  JsonParser parser(contents);
  if (!parser.parse(rootValue) || !rootValue.object()) {
    SDL_Log("Invalid sprite JSON %s: %s", path->string().c_str(),
            parser.error().c_str());
    return INVALID_SPRITE_ID;
  }
  const auto &root = *rootValue.object();
  const JsonValue *textureValue = member(root, "texture");
  const JsonValue *framesValue = member(root, "frames");
  const JsonValue *statesValue = member(root, "states");
  if (!textureValue || !textureValue->object() || !framesValue ||
      !framesValue->object() || !statesValue || !statesValue->object()) {
    SDL_Log("Sprite definition requires texture, frames and states objects");
    return INVALID_SPRITE_ID;
  }

  std::string textureName;
  std::string textureFile;
  if (!requiredString(*textureValue->object(), "name", textureName) ||
      !requiredString(*textureValue->object(), "file", textureFile)) {
    SDL_Log("Sprite texture requires non-empty name and file fields");
    return INVALID_SPRITE_ID;
  }

  auto sprite = std::make_unique<Sprite>();
  sprite->m_name = name;
  const auto &frameObjects = *framesValue->object();
  sprite->m_frames.reserve(frameObjects.size());
  sprite->m_frameIndices.reserve(frameObjects.size());
  for (const auto &[frameName, frameValue] : frameObjects) {
    const auto *frameObject = frameValue.object();
    Uint32 x = 0, y = 0, width = 0, height = 0;
    if (frameName.empty() || !frameObject ||
        !requiredUint(*frameObject, "x", x, true) ||
        !requiredUint(*frameObject, "y", y, true) ||
        !requiredUint(*frameObject, "width", width) ||
        !requiredUint(*frameObject, "height", height)) {
      SDL_Log("Invalid frame '%s' in sprite '%s'", frameName.c_str(),
              name.c_str());
      return INVALID_SPRITE_ID;
    }
    const std::size_t index = sprite->m_frames.size();
    sprite->m_frameIndices.emplace(frameName, index);
    sprite->m_frames.push_back(SpriteFrame{
        frameName, Rect(static_cast<float>(x), static_cast<float>(y),
                        static_cast<float>(width), static_cast<float>(height))});
  }
  if (sprite->m_frames.empty()) {
    SDL_Log("Sprite '%s' has no frames", name.c_str());
    return INVALID_SPRITE_ID;
  }

  const auto &stateObjects = *statesValue->object();
  for (const auto &[stateName, stateValue] : stateObjects) {
    const auto *stateObject = stateValue.object();
    if (stateName.empty() || !stateObject) {
      SDL_Log("Invalid state in sprite '%s'", name.c_str());
      return INVALID_SPRITE_ID;
    }
    const JsonValue *sequenceValue = member(*stateObject, "frames");
    const JsonValue *loopValue = member(*stateObject, "loop");
    Uint32 frameDuration = 0;
    if (!sequenceValue || !sequenceValue->array() || !loopValue ||
        !loopValue->boolean() ||
        !requiredUint(*stateObject, "frame_duration_ms", frameDuration)) {
      SDL_Log("Invalid animation state '%s' in sprite '%s'", stateName.c_str(),
              name.c_str());
      return INVALID_SPRITE_ID;
    }
    SpriteAnimation animation;
    animation.frameDurationMs = frameDuration;
    animation.loop = *loopValue->boolean();
    animation.frames.reserve(sequenceValue->array()->size());
    for (const JsonValue &frameNameValue : *sequenceValue->array()) {
      const std::string *frameName = frameNameValue.string();
      if (!frameName) {
        SDL_Log("Animation '%s' contains a non-string frame", stateName.c_str());
        return INVALID_SPRITE_ID;
      }
      const auto frameIt = sprite->m_frameIndices.find(*frameName);
      if (frameIt == sprite->m_frameIndices.end()) {
        SDL_Log("Animation '%s' references unknown frame '%s'",
                stateName.c_str(), frameName->c_str());
        return INVALID_SPRITE_ID;
      }
      animation.frames.push_back(frameIt->second);
    }
    if (animation.frames.empty()) {
      SDL_Log("Animation '%s' has no frames", stateName.c_str());
      return INVALID_SPRITE_ID;
    }
    sprite->m_animations.emplace(stateName, std::move(animation));
  }
  if (sprite->m_animations.empty()) {
    SDL_Log("Sprite '%s' has no animation states", name.c_str());
    return INVALID_SPRITE_ID;
  }

  auto textureId = textures.findId(textureName);
  if (!textureId) {
    textures.load(textureName, textureFile);
    textureId = textures.findId(textureName);
  }
  if (!textureId) {
    SDL_Log("Failed to load texture '%s' for sprite '%s'", textureName.c_str(),
            name.c_str());
    return INVALID_SPRITE_ID;
  }
  const Texture &texture = textures.access(*textureId);
  for (const SpriteFrame &frame : sprite->m_frames) {
    if (frame.source.x + frame.source.w > texture.getWidth() ||
        frame.source.y + frame.source.h > texture.getHeight()) {
      SDL_Log("Frame '%s' exceeds texture bounds for sprite '%s'",
              frame.name.c_str(), name.c_str());
      return INVALID_SPRITE_ID;
    }
  }
  if (m_sprites.size() > static_cast<std::size_t>(
                             std::numeric_limits<SpriteId>::max())) {
    SDL_Log("Sprite manager is full");
    return INVALID_SPRITE_ID;
  }
  const SpriteId id = static_cast<SpriteId>(m_sprites.size());
  sprite->m_id = id;
  sprite->m_textureId = *textureId;
  m_sprites.push_back(std::move(sprite));
  m_spriteMap.emplace(name, id);
  return id;
}

const Sprite &SpriteManager::access(SpriteId id) const {
  if (id < 0 || static_cast<std::size_t>(id) >= m_sprites.size())
    throw std::out_of_range("Invalid sprite id");
  return *m_sprites[static_cast<std::size_t>(id)];
}

const Sprite &SpriteManager::access(std::string_view name) const {
  return access(getId(name));
}

SpriteId SpriteManager::getId(std::string_view name) const {
  const auto it = m_spriteMap.find(std::string(name));
  if (it == m_spriteMap.end()) throw std::out_of_range("Unknown sprite name");
  return it->second;
}

void SpriteManager::clear() {
  m_sprites.clear();
  m_spriteMap.clear();
}

} // namespace dusk
