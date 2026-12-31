#include "lore_editor_model.hpp"

namespace rp::dashboard::lore_editor {

bool parse_store(const json_lite::Value& root, Store& out) {
  if (!root.is_object()) return false;
  out = Store{};
  out.notice = root.string_or("notice");
  out.rewritten = root.bool_or("rewritten", false);
  if (const auto* entries = root.find("entries")) {
    if (!entries->is_array()) return false;
    for (const auto& row : entries->arr_val) {
      out.entries.push_back({row.string_or("id"), row.string_or("title"),
                             row.string_or("body"), row.string_or("written_by")});
    }
  }
  if (const auto* links = root.find("links")) {
    if (!links->is_array()) return false;
    for (const auto& row : links->arr_val) {
      out.links.push_back({row.string_or("from_id"), row.string_or("to_id"),
                           row.string_or("relation"), row.string_or("note"),
                           row.string_or("written_by")});
    }
  }
  if (const auto* flags = root.find("flags")) {
    if (!flags->is_array()) return false;
    for (const auto& row : flags->arr_val) {
      out.flags.push_back({row.string_or("kind"), row.string_or("subject"),
                           row.string_or("predicate"), row.string_or("detail")});
    }
  }
  return true;
}

json_lite::Value build_entry_payload(const std::string& id,
                                     const std::string& title,
                                     const std::string& body) {
  return json_lite::Value::object({
      {"id", json_lite::Value::string(id)},
      {"title", json_lite::Value::string(title)},
      {"body", json_lite::Value::string(body)},
  });
}

json_lite::Value build_link_payload(const std::string& from_id,
                                    const std::string& to_id,
                                    const std::string& relation,
                                    const std::string& note) {
  return json_lite::Value::object({
      {"from_id", json_lite::Value::string(from_id)},
      {"to_id", json_lite::Value::string(to_id)},
      {"relation", json_lite::Value::string(relation)},
      {"note", json_lite::Value::string(note)},
  });
}

}  // namespace rp::dashboard::lore_editor
