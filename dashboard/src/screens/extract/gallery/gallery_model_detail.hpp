#pragma once

#include "gallery_model.hpp"
#include "screens/extract/options/options_model.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>

namespace rp::dashboard::extract {

namespace detail_gallery_model {


inline std::string to_lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

inline std::string trim(const std::string& s) {
    size_t b = 0;
    while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    size_t e = s.size();
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

inline std::string basename_of(const std::string& path) {
    std::string norm = path;
    for (char& c : norm) {
        if (c == '\\') c = '/';
    }
    while (!norm.empty() && norm.back() == '/') norm.pop_back();
    size_t pos = norm.find_last_of('/');
    return pos == std::string::npos ? norm : norm.substr(pos + 1);
}

inline std::string csv_escape(const std::string& field) {
    bool needs_quote = false;
    for (char c : field) {
        if (c == ',' || c == '"' || c == '\n' || c == '\r') {
            needs_quote = true;
            break;
        }
    }
    if (!needs_quote) return field;
    std::string out = "\"";
    for (char c : field) {
        if (c == '"') out += "\"\"";
        else out.push_back(c);
    }
    out.push_back('"');
    return out;
}

struct SearchToken {
    bool negated{false};
    std::vector<std::string> alternatives;  // OR alternatives (lowercase)
};

inline std::vector<SearchToken> tokenize_search(const std::string& query) {
    std::vector<SearchToken> tokens;
    size_t i = 0;
    const size_t n = query.size();
    while (i < n) {
        while (i < n && std::isspace(static_cast<unsigned char>(query[i]))) ++i;
        if (i >= n) break;

        bool neg = false;
        if (query[i] == '-' && i + 1 < n && !std::isspace(static_cast<unsigned char>(query[i + 1]))) {
            neg = true;
            ++i;
        }

        std::string raw;
        if (query[i] == '"') {
            ++i;
            while (i < n && query[i] != '"') {
                raw.push_back(query[i++]);
            }
            if (i < n && query[i] == '"') ++i;
            if (!raw.empty()) {
                tokens.push_back({neg, {to_lower(raw)}});
            }
            continue;
        }

        while (i < n && !std::isspace(static_cast<unsigned char>(query[i]))) {
            raw.push_back(query[i++]);
        }
        if (raw.empty()) continue;

        SearchToken tok;
        tok.negated = neg;
        size_t start = 0;
        while (start <= raw.size()) {
            size_t bar = raw.find('|', start);
            std::string part = (bar == std::string::npos) ? raw.substr(start) : raw.substr(start, bar - start);
            part = to_lower(trim(part));
            if (!part.empty()) tok.alternatives.push_back(std::move(part));
            if (bar == std::string::npos) break;
            start = bar + 1;
        }
        if (!tok.alternatives.empty()) {
            tokens.push_back(std::move(tok));
        }
    }
    return tokens;
}


}  // namespace detail_gallery_model

}  // namespace rp::dashboard::extract
