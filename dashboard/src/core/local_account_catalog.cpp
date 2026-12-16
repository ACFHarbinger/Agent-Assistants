// SHA-256, catalog key discovery and per-account paths.
#include "core/local_account.hpp"

#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <sstream>

#include "core/local_account_detail.hpp"
#include "core/preference_catalog.hpp"
#include "core/settings_store.hpp"

namespace rp::dashboard {
namespace {

namespace fs = std::filesystem;
using detail_local_account::wipe;

constexpr std::size_t kKeyBytes = 32;

uint32_t rotr(uint32_t value, uint32_t bits) {
  return (value >> bits) | (value << (32 - bits));
}

}  // namespace

std::string sha256_hex(std::string_view data) {
  static constexpr uint32_t k[64] = {
      0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u,
      0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu,
      0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu,
      0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
      0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
      0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
      0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u,
      0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
      0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u,
      0xc67178f2u};
  uint32_t h0 = 0x6a09e667u, h1 = 0xbb67ae85u, h2 = 0x3c6ef372u, h3 = 0xa54ff53au;
  uint32_t h4 = 0x510e527fu, h5 = 0x9b05688cu, h6 = 0x1f83d9abu, h7 = 0x5be0cd19u;

  const uint64_t bit_len = static_cast<uint64_t>(data.size()) * 8ull;
  std::string padded(data);
  padded.push_back(static_cast<char>(0x80));
  while ((padded.size() % 64) != 56) padded.push_back('\0');
  for (int shift = 56; shift >= 0; shift -= 8) {
    padded.push_back(static_cast<char>((bit_len >> shift) & 0xffu));
  }

  for (std::size_t offset = 0; offset < padded.size(); offset += 64) {
    const auto* block = reinterpret_cast<const unsigned char*>(padded.data() + offset);
    uint32_t w[64];
    for (int i = 0; i < 16; ++i) {
      const unsigned char* p = block + i * 4;
      w[i] = (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
    }
    for (int i = 16; i < 64; ++i) {
      const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
      const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h0, b = h1, c = h2, d = h3, e = h4, f = h5, g = h6, h = h7;
    for (int i = 0; i < 64; ++i) {
      const uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
      const uint32_t ch = (e & f) ^ ((~e) & g);
      const uint32_t temp1 = h + s1 + ch + k[i] + w[i];
      const uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
      const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
      const uint32_t temp2 = s0 + maj;
      h = g;
      g = f;
      f = e;
      e = d + temp1;
      d = c;
      c = b;
      b = a;
      a = temp1 + temp2;
    }
    h0 += a;
    h1 += b;
    h2 += c;
    h3 += d;
    h4 += e;
    h5 += f;
    h6 += g;
    h7 += h;
  }
  wipe(padded);

  const uint32_t words[8] = {h0, h1, h2, h3, h4, h5, h6, h7};
  std::ostringstream out;
  out << std::hex << std::setfill('0');
  for (uint32_t word : words) out << std::setw(8) << word;
  return out.str();
}

CatalogKeyStatus inspect_catalog_key(const fs::path& path) {
  if (path.empty()) return CatalogKeyStatus::kMissing;
  std::error_code ec;
  // status follows a symlink. A link to the key file is the key file.
  const auto kind = fs::status(path, ec);
  if (ec || !fs::is_regular_file(kind)) return CatalogKeyStatus::kMissing;
  const auto size = fs::file_size(path, ec);
  if (ec) return CatalogKeyStatus::kMissing;
  return size == kKeyBytes ? CatalogKeyStatus::kReady : CatalogKeyStatus::kInvalid;
}

namespace {

const char* nonempty_env(const char* key) {
  const char* value = std::getenv(key);
  return value && *value ? value : nullptr;
}

bool key_ready(const fs::path& home) {
  if (home.empty()) return false;
  return inspect_catalog_key(home / "catalog.key") == CatalogKeyStatus::kReady;
}

}  // namespace

fs::path catalog_key_path() {
  const char* mode = nonempty_env("RP_CATALOG_SESSION_MODE");
  if (mode && std::string_view(mode) == "personal" && nonempty_env("RP_CATALOG_SESSION_TOKEN") &&
      nonempty_env("RP_CATALOG_SESSION_ORIGIN")) {
    if (const char* key = nonempty_env("RP_CATALOG_SESSION_KEY_FILE")) return fs::path(key);
  }
  if (const char* env = nonempty_env("RP_PROVENANCE_HOME")) {
    constexpr std::string_view whitespace = " \t\r\n\v\f";
    const std::string_view raw(env);
    const auto first = raw.find_first_not_of(whitespace);
    if (first != std::string_view::npos) {
      const auto last = raw.find_last_not_of(whitespace);
      std::error_code ec;
      const auto dir = fs::absolute(fs::path(raw.substr(first, last - first + 1)), ec);
      return ec ? fs::path{} : dir / "catalog.key";
    }
  }
  const char* home = nonempty_env("HOME");
  const fs::path local = home ? fs::path(home) / "RoguePlay-Data" / "provenance" : fs::path{};
  if (key_ready(local)) return local / "catalog.key";
  // The just recipes use the same fallback when the variable is unset and the
  // home copy is not a ready key. This is the machine catalog Cross uses.
  const fs::path drive{"/run/media/pkhunter/3d451180-2fa3-4340-a650-d16d05c4b491/"
                       "Rogue-Play-Datasets/Provenance"};
  if (key_ready(drive)) return drive / "catalog.key";
  if (!local.empty()) return local / "catalog.key";
  return {};
}

bool catalog_auto_unlocks(bool catalog_access, CatalogKeyStatus key) {
  return catalog_access && key == CatalogKeyStatus::kReady;
}

fs::path account_layout_path(const fs::path& data_root, const std::string& account_id) {
  if (!valid_account_key(account_id)) return {};
  return data_root / "dashboard" / "accounts" / account_id / "layout.ini";
}


}  // namespace rp::dashboard
