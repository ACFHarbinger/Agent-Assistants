#include "atlas_model.hpp"

#include "atlas_model_detail.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>

namespace rp::dashboard::atlas {

namespace {

// ---------------------------------------------------------------------------
// Pure C++17 FIPS-180-4 SHA-256
// ---------------------------------------------------------------------------

constexpr std::array<std::uint32_t, 64> kSha256K = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU, 0x59f111f1U, 0x923f82a4U,
    0xab1c5ed5U, 0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU,
    0x9bdc06a7U, 0xc19bf174U, 0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU, 0x2de92c6fU,
    0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU, 0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
    0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U, 0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU,
    0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U, 0xa2bfe8a1U, 0xa81a664bU,
    0xc24b8b70U, 0xc76c51a3U, 0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U, 0x19a4c116U,
    0x1e376c08U, 0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
    0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U, 0x90befffaU, 0xa4506cebU, 0xbef9a3f7U,
    0xc67178f2U};

inline std::uint32_t rotr(std::uint32_t x, std::uint32_t n) {
  return (x >> n) | (x << (32U - n));
}

class Sha256Hasher {
 public:
  Sha256Hasher() { reset(); }

  void reset() {
    h_ = {0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
          0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U};
    buf_len_ = 0;
    total_bits_ = 0;
  }

  void update(const std::uint8_t* data, std::size_t len) {
    for (std::size_t i = 0; i < len; ++i) {
      buf_[buf_len_++] = data[i];
      if (buf_len_ == 64) {
        compress(buf_.data());
        total_bits_ += 512;
        buf_len_ = 0;
      }
    }
  }

  std::string finish_hex() {
    total_bits_ += static_cast<std::uint64_t>(buf_len_) * 8U;
    buf_[buf_len_++] = 0x80U;
    if (buf_len_ > 56) {
      while (buf_len_ < 64) buf_[buf_len_++] = 0x00U;
      compress(buf_.data());
      buf_len_ = 0;
    }
    while (buf_len_ < 56) buf_[buf_len_++] = 0x00U;
    for (int i = 7; i >= 0; --i) {
      buf_[buf_len_++] = static_cast<std::uint8_t>((total_bits_ >> (i * 8)) & 0xffU);
    }
    compress(buf_.data());

    static constexpr char kHex[] = "0123456789abcdef";
    std::string hex;
    hex.reserve(64);
    for (std::uint32_t word : h_) {
      for (int shift = 28; shift >= 0; shift -= 4) {
        hex.push_back(kHex[(word >> shift) & 0x0fU]);
      }
    }
    return hex;
  }

 private:
  void compress(const std::uint8_t* block) {
    std::array<std::uint32_t, 64> w{};
    for (std::size_t i = 0; i < 16; ++i) {
      w[i] = (static_cast<std::uint32_t>(block[i * 4]) << 24) |
             (static_cast<std::uint32_t>(block[i * 4 + 1]) << 16) |
             (static_cast<std::uint32_t>(block[i * 4 + 2]) << 8) |
             static_cast<std::uint32_t>(block[i * 4 + 3]);
    }
    for (std::size_t i = 16; i < 64; ++i) {
      const std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
      const std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    std::uint32_t a = h_[0], b = h_[1], c = h_[2], d = h_[3];
    std::uint32_t e = h_[4], f = h_[5], g = h_[6], h = h_[7];

    for (std::size_t i = 0; i < 64; ++i) {
      const std::uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
      const std::uint32_t ch = (e & f) ^ ((~e) & g);
      const std::uint32_t temp1 = h + s1 + ch + kSha256K[i] + w[i];
      const std::uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
      const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
      const std::uint32_t temp2 = s0 + maj;

      h = g;
      g = f;
      f = e;
      e = d + temp1;
      d = c;
      c = b;
      b = a;
      a = temp1 + temp2;
    }

    h_[0] += a;
    h_[1] += b;
    h_[2] += c;
    h_[3] += d;
    h_[4] += e;
    h_[5] += f;
    h_[6] += g;
    h_[7] += h;
  }

  std::array<std::uint32_t, 8> h_{};
  std::array<std::uint8_t, 64> buf_{};
  std::size_t buf_len_ = 0;
  std::uint64_t total_bits_ = 0;
};

bool is_valid_sha256_hex(std::string_view s) {
  if (s.size() != 64) return false;
  for (unsigned char c : s) {
    if (!std::isxdigit(c)) return false;
  }
  return true;
}

std::string short_hash(const std::string& h) {
  return h.size() > 12 ? h.substr(0, 12) + "..." : h;
}

bool is_safe_id_token(std::string_view id) {
  if (id.empty()) return false;
  for (unsigned char c : id) {
    if (!(std::isalnum(c) || c == '_' || c == '-')) return false;
  }
  return true;
}

}  // namespace

// ---------------------------------------------------------------------------
// 1. Plate integrity guard
// ---------------------------------------------------------------------------

std::string sha256_bytes(const std::uint8_t* data, std::size_t size) {
  Sha256Hasher h;
  if (data && size > 0) h.update(data, size);
  return h.finish_hex();
}

std::string sha256_string(std::string_view text) {
  return sha256_bytes(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
}

bool sha256_file(const std::string& file_path, std::string& out_hex, std::string* error_out) {
  std::ifstream in(file_path, std::ios::binary);
  if (!in.is_open()) {
    if (error_out) *error_out = "unable to open plate file: " + file_path;
    return false;
  }
  Sha256Hasher h;
  std::array<char, 65536> buf{};
  while (in.good()) {
    in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
    const std::streamsize n = in.gcount();
    if (n > 0) {
      h.update(reinterpret_cast<const std::uint8_t*>(buf.data()), static_cast<std::size_t>(n));
    }
  }
  if (!in.eof() && in.fail()) {
    if (error_out) *error_out = "read error while hashing plate file: " + file_path;
    return false;
  }
  out_hex = h.finish_hex();
  return true;
}

bool read_png_dimensions(const std::string& file_path, int& out_width, int& out_height,
                         std::string* error_out) {
  std::ifstream in(file_path, std::ios::binary);
  if (!in.is_open()) {
    if (error_out) *error_out = "unable to open PNG file: " + file_path;
    return false;
  }
  std::array<std::uint8_t, 24> hdr{};
  in.read(reinterpret_cast<char*>(hdr.data()), static_cast<std::streamsize>(hdr.size()));
  if (in.gcount() != 24) {
    if (error_out) *error_out = "file too short to be a valid PNG: " + file_path;
    return false;
  }
  static constexpr std::array<std::uint8_t, 8> kPngSig = {0x89, 0x50, 0x4e, 0x47,
                                                          0x0d, 0x0a, 0x1a, 0x0a};
  if (!std::equal(kPngSig.begin(), kPngSig.end(), hdr.begin())) {
    if (error_out) *error_out = "invalid PNG signature: " + file_path;
    return false;
  }
  if (hdr[12] != 'I' || hdr[13] != 'H' || hdr[14] != 'D' || hdr[15] != 'R') {
    if (error_out) *error_out = "PNG missing IHDR header chunk: " + file_path;
    return false;
  }
  const auto read_be32 = [&](std::size_t off) -> std::uint32_t {
    return (static_cast<std::uint32_t>(hdr[off]) << 24) |
           (static_cast<std::uint32_t>(hdr[off + 1]) << 16) |
           (static_cast<std::uint32_t>(hdr[off + 2]) << 8) |
           static_cast<std::uint32_t>(hdr[off + 3]);
  };
  const std::uint32_t w = read_be32(16);
  const std::uint32_t h = read_be32(20);
  if (w == 0 || h == 0 || w > 65536 || h > 65536) {
    if (error_out) *error_out = "invalid PNG dimensions in IHDR";
    return false;
  }
  out_width = static_cast<int>(w);
  out_height = static_cast<int>(h);
  return true;
}

PlateValidation validate_plate_metadata(const PlateSpec& expected,
                                        const std::string& actual_sha256,
                                        int actual_width, int actual_height) {
  PlateValidation res;
  res.expected_sha256 = to_lower_ascii(expected.sha256);
  res.actual_sha256 = to_lower_ascii(actual_sha256);
  res.expected_width = expected.width;
  res.expected_height = expected.height;
  res.actual_width = actual_width;
  res.actual_height = actual_height;

  if (!is_valid_sha256_hex(res.expected_sha256)) {
    res.ok = false;
    res.reason = "Missing or invalid expected plate_sha256 in map metadata; refusing to draw pins.";
    return res;
  }
  if (res.expected_width <= 0 || res.expected_height <= 0) {
    res.ok = false;
    res.reason = "Missing or invalid expected plate_size in map metadata; refusing to draw pins.";
    return res;
  }
  if (res.actual_width <= 0 || res.actual_height <= 0) {
    res.ok = false;
    res.reason = "Plate image has invalid dimensions (" + std::to_string(actual_width) + "x" +
                 std::to_string(actual_height) + "); refusing to draw pins.";
    return res;
  }
  if (res.actual_width != res.expected_width || res.actual_height != res.expected_height) {
    res.ok = false;
    res.reason = "Plate size mismatch: expected " + std::to_string(res.expected_width) + "x" +
                 std::to_string(res.expected_height) + ", got " +
                 std::to_string(res.actual_width) + "x" + std::to_string(res.actual_height) +
                 "; refusing to draw pins.";
    return res;
  }
  if (!is_valid_sha256_hex(res.actual_sha256) || res.actual_sha256 != res.expected_sha256) {
    res.ok = false;
    res.reason = "Plate SHA-256 mismatch: expected " + short_hash(res.expected_sha256) +
                 ", got " + short_hash(res.actual_sha256) + "; refusing to draw pins.";
    return res;
  }
  res.ok = true;
  return res;
}

PlateValidation validate_plate_file(const PlateSpec& expected, const std::string& file_path) {
  PlateValidation res;
  res.expected_sha256 = to_lower_ascii(expected.sha256);
  res.expected_width = expected.width;
  res.expected_height = expected.height;

  int w = 0, h = 0;
  std::string err;
  if (!read_png_dimensions(file_path, w, h, &err)) {
    res.ok = false;
    res.reason = err + "; refusing to draw pins.";
    return res;
  }
  std::string actual_hash;
  if (!sha256_file(file_path, actual_hash, &err)) {
    res.ok = false;
    res.reason = err + "; refusing to draw pins.";
    return res;
  }
  return validate_plate_metadata(expected, actual_hash, w, h);
}

// ---------------------------------------------------------------------------
// 2. Confidence, U1 portraits, medallions & JSON model
// ---------------------------------------------------------------------------

PlacementConfidence parse_placement_confidence(std::string_view raw) {
  const std::string low = to_lower_ascii(raw);
  if (low == "overseer") return PlacementConfidence::Overseer;
  if (low == "inferred") return PlacementConfidence::Inferred;
  return PlacementConfidence::Open;
}

CoordConfidence parse_coord_confidence(std::string_view raw) {
  const std::string low = to_lower_ascii(raw);
  if (low == "overseer_reviewed" || low == "overseer") return CoordConfidence::OverseerReviewed;
  if (low == "drafted" || low == "draft") return CoordConfidence::Drafted;
  return CoordConfidence::Unknown;
}

ZoomBand parse_zoom_band(std::string_view raw) {
  const std::string low = to_lower_ascii(raw);
  if (low == "regional") return ZoomBand::Regional;
  if (low == "local") return ZoomBand::Local;
  return ZoomBand::World;
}

std::string placement_confidence_label(PlacementConfidence c) {
  switch (c) {
    case PlacementConfidence::Overseer: return "overseer";
    case PlacementConfidence::Inferred: return "inferred";
    case PlacementConfidence::Open: return "open (?)";
  }
  return "open (?)";
}

std::string coord_confidence_label(CoordConfidence c) {
  switch (c) {
    case CoordConfidence::OverseerReviewed: return "reviewed";
    case CoordConfidence::Drafted: return "drafted";
    case CoordConfidence::Unknown: return "unknown (?)";
  }
  return "unknown (?)";
}

std::string zoom_band_id(ZoomBand b) {
  switch (b) {
    case ZoomBand::World: return "world";
    case ZoomBand::Regional: return "regional";
    case ZoomBand::Local: return "local";
  }
  return "world";
}

bool is_tier_t0(std::string_view tier) {
  return to_lower_ascii(trim_ascii(tier)) == "t0";
}

PortraitDisplayState classify_portrait_state(const CharacterPortraitSpec& p, bool safe_share) {
  if (!p.available) return PortraitDisplayState::Missing;
  if (is_tier_t0(p.tier)) return PortraitDisplayState::NormalT0;
  if (safe_share) return PortraitDisplayState::SafeMasked;
  return PortraitDisplayState::NormalHigherTier;
}

std::string build_portrait_url(std::string_view character_id, std::string_view size_token,
                               bool safe_share) {
  const std::string cid = to_lower_ascii(trim_ascii(character_id));
  if (!is_safe_id_token(cid)) return {};
  const std::string sz = (to_lower_ascii(size_token) == "full") ? "full" : "thumb";
  return "/lore/portrait/" + cid + "?size=" + sz + "&safe=" + (safe_share ? "1" : "0");
}

std::string character_monogram(std::string_view name_or_id, bool is_missing) {
  if (is_missing) return "?";
  const std::string trimmed = trim_ascii(name_or_id);
  if (trimmed.empty()) return "?";
  const std::string low = to_lower_ascii(trimmed);
  if (low == "client" || low == "childhood_friend" || low == "unknown") return "?";

  std::string out;
  for (unsigned char c : trimmed) {
    if (std::isalpha(c)) {
      out.push_back(static_cast<char>(std::toupper(c)));
      if (out.size() == 2) break;
    }
  }
  return out.empty() ? "?" : out;
}

std::string picked_pin_medallion_rel_path(std::string_view region_id) {
  const std::string id = to_lower_ascii(trim_ascii(region_id));
  if (id == "annex") return "game/art/concepts/world-map/pins/annex-2.jpg";
  if (id == "eastern_empire") return "game/art/concepts/world-map/pins/eastern-empire-2.jpg";
  if (id == "feline_homeland") return "game/art/concepts/world-map/pins/feline-homeland-1.jpg";
  if (id == "human_homeland") return "game/art/concepts/world-map/pins/human-homeland-1.jpg";
  if (id == "iron_conservatory") return "game/art/concepts/world-map/pins/iron-conservatory-1.jpg";
  if (id == "eastern_island_offshoot")
    return "game/art/concepts/world-map/pins/island-offshoot-1.jpg";
  if (id == "species_meeting_ground")
    return "game/art/concepts/world-map/pins/meeting-ground-2.jpg";
  if (id == "quicksilver_gallery")
    return "game/art/concepts/world-map/pins/quicksilver-gallery-1.jpg";
  if (id == "sovereign_sanctum") return "game/art/concepts/world-map/pins/sovereign-sanctum-1.jpg";
  if (id == "twins_homeland") return "game/art/concepts/world-map/pins/twins-homeland-1.jpg";
  return {};
}

std::string region_art_rel_path_data(std::string_view region_id) {
  const std::string id = to_lower_ascii(trim_ascii(region_id));
  if (!is_safe_id_token(id)) return {};
  return "atlas/regions/" + id + ".png";
}

std::string region_art_rel_path_repo(std::string_view region_id) {
  const std::string id = to_lower_ascii(trim_ascii(region_id));
  if (!is_safe_id_token(id)) return {};
  return "game/art/concepts/world-map/regions/" + id + ".png";
}

std::string building_sprite_rel_path_data(std::string_view region_id,
                                          std::string_view building_id) {
  const std::string rid = to_lower_ascii(trim_ascii(region_id));
  const std::string bid = to_lower_ascii(trim_ascii(building_id));
  if (!is_safe_id_token(rid) || !is_safe_id_token(bid)) return {};
  return "atlas/models/" + rid + "/" + bid + ".png";
}

std::string building_sprite_rel_path_data_2x(std::string_view region_id,
                                             std::string_view building_id) {
  const std::string rid = to_lower_ascii(trim_ascii(region_id));
  const std::string bid = to_lower_ascii(trim_ascii(building_id));
  if (!is_safe_id_token(rid) || !is_safe_id_token(bid)) return {};
  return "atlas/models/" + rid + "/" + bid + "@2x.png";
}

std::string building_sprite_rel_path_repo(std::string_view region_id, std::string_view building_id) {
  const std::string rel = building_sprite_rel_path_data(region_id, building_id);
  return rel.empty() ? std::string() : "game/art/models/atlas/" + rel.substr(std::string("atlas/models/").size());
}

std::string building_sprite_rel_path_repo_2x(std::string_view region_id,
                                             std::string_view building_id) {
  const std::string rel = building_sprite_rel_path_data_2x(region_id, building_id);
  return rel.empty() ? std::string() : "game/art/models/atlas/" + rel.substr(std::string("atlas/models/").size());
}

}  // namespace rp::dashboard::atlas
