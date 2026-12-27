#pragma once

// The colours that carry the Atlas's data, in one place. A data colour is picked at run time
// from a field of a world record (how sure the record is, what kind of thing it names) and
// that field is drawn with it on the map, in the inspector and in an exported picture. It
// means the same in every theme, so it is not a theme token; what a control looks like is
// the theme's business and is not here.
//
// Confidence has three sets today, kept as they were: the inspector's chips, the rims of
// avatars, and the map's pins. Qt-free; atlas_data_colors_qt.hpp gives a QColor or the
// "#rrggbb" a stylesheet takes.

#include <cstdint>
#include <string>
#include <string_view>

namespace rp::dashboard::atlas {

struct DataColor {
  std::uint8_t r = 0, g = 0, b = 0, a = 255;

  friend constexpr bool operator==(const DataColor& x, const DataColor& y) {
    return x.r == y.r && x.g == y.g && x.b == y.b && x.a == y.a;
  }
};

// 0xRRGGBB, opaque.
constexpr DataColor data_rgb(std::uint32_t rrggbb) {
  return {static_cast<std::uint8_t>(rrggbb >> 16), static_cast<std::uint8_t>(rrggbb >> 8),
          static_cast<std::uint8_t>(rrggbb), 255};
}

// "#rrggbb"; the alpha is not written.
inline std::string data_hex(DataColor c) {
  static constexpr char kDigits[] = "0123456789abcdef";
  std::string out = "#";
  for (const std::uint8_t part : {c.r, c.g, c.b}) {
    out += kDigits[part >> 4];
    out += kDigits[part & 15];
  }
  return out;
}

// How sure a record is of what it says.
enum class Confidence { Overseer, Doc, Drafted, Inferred, Open };

// What a record's confidence word means: "overseer" and "overseer_reviewed" are Overseer;
// "doc", "drafted" and "inferred" are themselves; any other word, and none, is Open. Case is
// ignored, blanks are not.
inline Confidence confidence_of(std::string_view word) {
  std::string lower(word);
  for (char& ch : lower) {
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  }
  if (lower == "overseer" || lower == "overseer_reviewed") return Confidence::Overseer;
  if (lower == "doc") return Confidence::Doc;
  if (lower == "drafted") return Confidence::Drafted;
  if (lower == "inferred") return Confidence::Inferred;
  return Confidence::Open;
}

// A chip: a small framed label. The frame is dashed for what nobody has decided.
struct ChipColors {
  DataColor fill, text, border;
  bool dashed = false;
};

constexpr ChipColors confidence_chip(Confidence level) {
  switch (level) {
    case Confidence::Overseer: return {data_rgb(0x3a2b12), data_rgb(0xf6d37b), data_rgb(0xd9a74a), false};
    case Confidence::Doc: return {data_rgb(0x18332a), data_rgb(0x8ae6c1), data_rgb(0x3e9b78), false};
    case Confidence::Drafted: return {data_rgb(0x152d36), data_rgb(0x8ee2f7), data_rgb(0x48b6d4), true};
    case Confidence::Inferred: return {data_rgb(0x3b2312), data_rgb(0xf7ba74), data_rgb(0xe38b3b), true};
    case Confidence::Open: break;
  }
  return {data_rgb(0x2d2220), data_rgb(0xd4c3b3), data_rgb(0x8c7565), true};
}

// The ring around an avatar, on screen and on an exported character sheet.
constexpr DataColor confidence_rim(Confidence level) {
  switch (level) {
    case Confidence::Overseer: return data_rgb(0xe5b254);
    case Confidence::Doc: return data_rgb(0x5ed4a4);
    case Confidence::Drafted: return data_rgb(0x5ac6e4);
    case Confidence::Inferred: return data_rgb(0xee9442);
    case Confidence::Open: break;
  }
  return data_rgb(0x9e9084);
}

// The map's pins, on screen and on an exported poster. A level shows as a fill, a rim or a
// ring, never all three, and the line (solid, dashed, hatched) says it a second time.
namespace pin {
inline constexpr DataColor kOverseerFill{227, 184, 87};  // warm antique gold
inline constexpr DataColor kOverseerRim{28, 22, 16};  // dark ink
inline constexpr DataColor kDocRim{86, 196, 146};  // emerald
inline constexpr DataColor kDraftedRing{126, 214, 232};  // cyan, drawn dashed
inline constexpr DataColor kInferredFill{224, 122, 95, 210};  // amber-coral, drawn hatched
inline constexpr DataColor kInferredRim{246, 173, 120};  // drawn dashed
inline constexpr DataColor kOpenFill{156, 136, 214, 220};  // muted violet, with a "?"
}  // namespace pin

}  // namespace rp::dashboard::atlas
