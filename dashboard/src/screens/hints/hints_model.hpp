#pragma once

// Qt-free core for HITL-DASH hints, not solutions (#657).
// Parses GET /hints. Never builds a patch or replacement file.

#include <string>
#include <vector>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::hints {

struct Finding {
  std::string kind;
  std::string detail;
};

struct Review {
  std::vector<Finding> findings;
  std::string summary;
  bool patched = false;
  bool contains_patch = false;
};

struct Item {
  std::string id;
  std::string title;
  std::string marked_by;
  std::string attempt;
  std::string status;
  std::string hint;
  bool hint_requested = false;
  bool review_requested = false;
  bool hint_hidden = true;
  Review review;
};

struct Store {
  std::string notice;
  std::vector<Item> items;
  bool patched = false;
  bool rewritten = false;
};

bool contains_patch(const std::string& text);

bool parse_store(const json_lite::Value& root, Store& out);

json_lite::Value build_mark_payload(const std::string& id, const std::string& title);

json_lite::Value build_attempt_payload(const std::string& id, const std::string& attempt);

json_lite::Value build_id_payload(const std::string& id);

}  // namespace rp::dashboard::hints
