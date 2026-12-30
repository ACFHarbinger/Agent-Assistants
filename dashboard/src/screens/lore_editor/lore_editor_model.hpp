#pragma once

// Qt-free core for the hand-written lore editor (#649).
// Parses GET /lore-editor and builds POST payloads. Never invents entry text.

#include <string>
#include <vector>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::lore_editor {

struct Entry {
  std::string id;
  std::string title;
  std::string body;
  std::string written_by;
};

struct Link {
  std::string from_id;
  std::string to_id;
  std::string relation;
  std::string note;
  std::string written_by;
};

struct Flag {
  std::string kind;
  std::string subject;
  std::string predicate;
  std::string detail;
};

struct Store {
  std::string notice;
  std::vector<Entry> entries;
  std::vector<Link> links;
  std::vector<Flag> flags;
  bool rewritten = false;
};

bool parse_store(const json_lite::Value& root, Store& out);

json_lite::Value build_entry_payload(const std::string& id,
                                     const std::string& title,
                                     const std::string& body);

json_lite::Value build_link_payload(const std::string& from_id,
                                    const std::string& to_id,
                                    const std::string& relation,
                                    const std::string& note);

}  // namespace rp::dashboard::lore_editor
