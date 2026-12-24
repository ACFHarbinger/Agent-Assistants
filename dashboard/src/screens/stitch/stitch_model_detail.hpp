// Internal helpers shared by the stitch_model*.cpp files.
#pragma once


#include <algorithm>
#include <cctype>
#include <set>

#include "stitch_model.hpp"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"

namespace rp::dashboard::stitch {


namespace detail_stitch_model {

constexpr const char* kDefaultOutLabel = "$ROGUE_PLAY_DATA/stitch";

inline std::string trim(const std::string& s) {
    size_t b = 0;
    while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    size_t e = s.size();
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

inline std::string to_lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

inline std::string normalize_slashes(std::string s) {
    for (char& c : s) {
        if (c == '\\') c = '/';
    }
    return s;
}

inline std::string basename_of(const std::string& path) {
    std::string norm = normalize_slashes(path);
    while (!norm.empty() && norm.back() == '/') norm.pop_back();
    const size_t pos = norm.find_last_of('/');
    return pos == std::string::npos ? norm : norm.substr(pos + 1);
}

inline bool path_has_segment(const std::string& lower_norm, const std::string& seg) {
    size_t start = 0;
    while (start <= lower_norm.size()) {
        size_t slash = lower_norm.find('/', start);
        size_t len = (slash == std::string::npos) ? (lower_norm.size() - start) : (slash - start);
        if (lower_norm.compare(start, len, seg) == 0) return true;
        if (slash == std::string::npos) break;
        start = slash + 1;
    }
    return false;
}

inline bool contains_shell_var(const std::string& s) {
    for (size_t i = 0; i + 1 < s.size(); ++i) {
        if (s[i] == '$') {
            char next = s[i + 1];
            if (std::isalpha(static_cast<unsigned char>(next)) || next == '_' || next == '{') return true;
        }
    }
    return false;
}

inline bool is_run_id_token(const std::string& s) {
    if (s.size() <= 1) return false;
    for (unsigned char c : s) {
        if (!(std::isalnum(c) || c == '.' || c == '_' || c == '-')) return false;
    }
    return true;
}

inline bool is_synthetic_image_ext(const std::string& path) {
    const std::string base = basename_of(path);
    const size_t dot = base.find_last_of('.');
    if (dot == std::string::npos || dot + 1 >= base.size()) return false;
    const std::string ext = to_lower(base.substr(dot + 1));
    return ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "webp" ||
           ext == "bmp" || ext == "tif" || ext == "tiff";
}

inline std::optional<bool> parse_append_flag(const std::string& raw) {
    const std::string low = to_lower(trim(raw));
    if (low == "append" || low == "1" || low == "true" || low == "yes") return true;
    if (low == "replace" || low == "0" || low == "false" || low == "no") return false;
    return std::nullopt;
}

inline std::optional<int> parse_synthetic_frame_id(const std::string& token) {
    if (token.size() < 2 || (token[0] != 'f' && token[0] != 'F')) return std::nullopt;
    for (size_t i = 1; i < token.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(token[i]))) return std::nullopt;
    }
    int val = std::stoi(token.substr(1));
    return val >= 1 ? std::optional<int>(val) : std::nullopt;
}

}  // namespace detail_stitch_model
using namespace detail_stitch_model;

}  // namespace rp::dashboard::stitch

#pragma GCC diagnostic pop
