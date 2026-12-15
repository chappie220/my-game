#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <vector>

#ifdef OMG_HUD_FONTS
#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#endif

namespace omg::city::home::hud {
struct Glyph {
  int left{}, top{}, advance{}, width{}, height{};
  std::vector<std::uint8_t> coverage;
};

// Original 5x7 capitals, packed left-to-right by column. Always available
// for missing fonts, headless machines and builds without a font stack.
inline Glyph bitmap(char32_t c, int size) {
  constexpr std::u32string_view chars =
      U"0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ.:%-/[]+ ";
  static constexpr unsigned char columns[][5] = {
      {62, 65, 65, 65, 62},  {0, 66, 127, 64, 0},
      {98, 81, 73, 73, 70},  {34, 65, 73, 73, 54},
      {24, 20, 18, 127, 16}, {39, 69, 69, 69, 57},
      {62, 73, 73, 73, 50},  {1, 113, 9, 5, 3},
      {54, 73, 73, 73, 54},  {38, 73, 73, 73, 62},
      {126, 9, 9, 9, 126},   {127, 73, 73, 73, 54},
      {62, 65, 65, 65, 34},  {127, 65, 65, 65, 62},
      {127, 73, 73, 73, 65}, {127, 9, 9, 9, 1},
      {62, 65, 73, 73, 122}, {127, 8, 8, 8, 127},
      {0, 65, 127, 65, 0},   {32, 64, 65, 63, 1},
      {127, 8, 20, 34, 65},  {127, 64, 64, 64, 64},
      {127, 2, 12, 2, 127},  {127, 4, 8, 16, 127},
      {62, 65, 65, 65, 62},  {127, 9, 9, 9, 6},
      {62, 65, 81, 33, 94},  {127, 9, 25, 41, 70},
      {38, 73, 73, 73, 50},  {1, 1, 127, 1, 1},
      {63, 64, 64, 64, 63},  {31, 32, 64, 32, 31},
      {63, 64, 56, 64, 63},  {99, 20, 8, 20, 99},
      {3, 4, 120, 4, 3},     {97, 81, 73, 69, 67},
      {0, 0, 96, 96, 0},     {0, 0, 54, 54, 0},
      {67, 35, 8, 100, 98},  {8, 8, 8, 8, 8},
      {64, 32, 8, 2, 1},     {0, 127, 65, 65, 0},
      {0, 65, 65, 127, 0},   {8, 8, 62, 8, 8}, {}};
  static_assert(std::size(columns) == chars.size());
  auto index = std::min(chars.find(c), chars.size() - 1);
  const int d = std::max(1, (size + 3) / 8);
  Glyph g{0, (7 * d + 1) / 2, 6 * d, 5 * d, 7 * d, {}};
  for (int y = 0; y < g.height; ++y)
    for (int x = 0; x < g.width; ++x)
      g.coverage.push_back(
          (unsigned(columns[index][x / d]) >> unsigned(y / d)) & 1u ? 255 : 0);
  return g;
}

class Font {
  std::unordered_map<unsigned, Glyph> cache_;
#ifdef OMG_HUD_FONTS
  std::unique_ptr<FT_LibraryRec_, decltype(&FT_Done_FreeType)> library_{
      nullptr, FT_Done_FreeType};
  std::unique_ptr<FT_FaceRec_, decltype(&FT_Done_Face)> face_{nullptr,
                                                              FT_Done_Face};

  void load() {
    // Use a private configuration. Other libraries may own the global one.
    std::unique_ptr<FcConfig, decltype(&FcConfigDestroy)> config(
        FcInitLoadConfigAndFonts(), FcConfigDestroy);
    using Pattern = std::unique_ptr<FcPattern, decltype(&FcPatternDestroy)>;
    if (!config) return;
    FT_Library library{};
    if (FT_Init_FreeType(&library)) return;
    library_.reset(library);
    for (const char* name : {"Noto Sans CJK SC:lang=zh-cn:weight=medium", "sans-serif:lang=en"}) {
      Pattern request(FcNameParse(reinterpret_cast<const FcChar8 *>(name)), FcPatternDestroy);
      if (!request || !FcConfigSubstitute(config.get(), request.get(), FcMatchPattern))
        continue;
      FcDefaultSubstitute(request.get());
      FcResult result{};
      Pattern match(FcFontMatch(config.get(), request.get(), &result), FcPatternDestroy);
      FcChar8 *path{};
      int index{};
      if (!match ||
          FcPatternGetString(match.get(), FC_FILE, 0, &path) != FcResultMatch ||
          FcPatternGetInteger(match.get(), FC_INDEX, 0, &index) != FcResultMatch)
        continue;
      FT_Face face{};
      if (FT_New_Face(library, reinterpret_cast<const char *>(path), index, &face))
        continue;
      face_.reset(face);
      if (chinese()) break;
    }
  }
#endif

  Glyph render(char32_t c, int size) {
#ifdef OMG_HUD_FONTS
    auto face = face_.get();
    if (c == U'₂') {
      auto sub = render(U'2', std::max(7, (size * 3) / 4));
      sub.top -= size / 4;
      return sub;
    }
    if (face && !FT_Set_Pixel_Sizes(face, 0, size) &&
        !FT_Load_Char(face, c,
                      FT_LOAD_RENDER | FT_LOAD_NO_BITMAP |
                          FT_LOAD_TARGET_LIGHT)) {
      auto slot = face->glyph;
      auto &b = slot->bitmap;
      if (b.pixel_mode == FT_PIXEL_MODE_GRAY && b.width <= unsigned(3 * size) &&
          b.rows <= unsigned(3 * size)) {
        Glyph g{slot->bitmap_left,
                slot->bitmap_top - (size * 38 + 50) / 100,
                int((slot->advance.x + 32) / 64),
                int(b.width),
                int(b.rows),
                {}};
        g.coverage.resize(std::size_t(b.width) * b.rows);
        for (std::ptrdiff_t row = 0; row < g.height; ++row)
          std::copy_n(b.buffer + row * b.pitch, g.width,
                      g.coverage.begin() + row * g.width);
        return g;
      }
    }
#endif
    if (c >= U'a' && c <= U'z') c -= U'a' - U'A';
    return bitmap(c, size);
  }

public:
  Font() {
#ifdef OMG_HUD_FONTS
    load();
#endif
  }
  bool chinese() const {
#ifdef OMG_HUD_FONTS
    return face_ && FT_Get_Char_Index(face_.get(), U'厅') && FT_Get_Char_Index(face_.get(), U'楼');
#else
    return false;
#endif
  }
  void begin() {
    // Bound retention across continuous window resizes.
    if (cache_.size() > 768)
      cache_.clear();
  }
  const Glyph &get(char32_t c, int size) {
    const unsigned key = (unsigned(size) << 16u) | unsigned(c);
    auto it = cache_.find(key);
    if (it == cache_.end())
      it = cache_.emplace(key, render(c, size)).first;
    return it->second;
  }
  int width(std::u32string_view text, int size) {
    int w = 0;
    for (auto c : text)
      w += get(c, size).advance;
    return w;
  }
};
} // namespace omg::city::home::hud
