#include "app/session_state.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

#include "core/layout_keys.hpp"
#include "core/settings_store.hpp"

namespace rp::dashboard {

namespace {

constexpr size_t kMaxNavHistoryCapture = 100;

std::string sanitize_account_filename(std::string_view raw) {
  std::string out;
  out.reserve(raw.size());
  for (unsigned char c : raw) {
    if (std::isalnum(c) || c == '-' || c == '_') {
      out.push_back(static_cast<char>(c));
    }
  }
  if (out.empty()) return "local";
  if (out.size() > 64) out.resize(64);
  return out;
}

json_util::JsonValue route_to_json(const NavigationRequest& req) {
  json_util::JsonObject obj;
  obj["screen_id"] = req.screen_id;
  json_util::JsonObject params;
  for (const auto& [k, v] : req.params) {
    params[k] = v;
  }
  obj["params"] = std::move(params);
  return json_util::JsonValue(std::move(obj));
}

std::optional<NavigationRequest> route_from_json(const json_util::JsonValue& val) {
  if (!val.is_object()) return std::nullopt;
  const auto* sid = val.find("screen_id");
  if (!sid || !sid->is_string()) return std::nullopt;
  NavigationRequest req;
  req.screen_id = sid->as_string();
  if (const auto* params = val.find("params"); params && params->is_object()) {
    for (const auto& [k, v] : *params->as_object()) {
      if (v.is_string()) req.params[k] = v.as_string();
    }
  }
  return sanitize_persisted_route(req);
}

bool ensure_private_dir(const std::filesystem::path& dir) {
  std::error_code ec;
  if (!std::filesystem::exists(dir, ec)) {
    std::filesystem::create_directories(dir, ec);
    if (ec) return false;
  }
  ::chmod(dir.c_str(), 0700);
  return true;
}

}  // namespace

SessionRestoreScope parse_session_restore_scope(std::string_view raw) {
  if (raw == "off") return SessionRestoreScope::kOff;
  if (raw == "current_tab") return SessionRestoreScope::kCurrentTab;
  if (raw == "current_category") return SessionRestoreScope::kCurrentCategory;
  return SessionRestoreScope::kWholeApp;
}

std::string session_restore_scope_id(SessionRestoreScope scope) {
  switch (scope) {
    case SessionRestoreScope::kOff:
      return "off";
    case SessionRestoreScope::kCurrentTab:
      return "current_tab";
    case SessionRestoreScope::kCurrentCategory:
      return "current_category";
    case SessionRestoreScope::kWholeApp:
      return "whole_app";
  }
  return "whole_app";
}

SessionRestoreScope effective_session_restore_scope(const SettingsStore* settings) {
  if (!settings) return SessionRestoreScope::kWholeApp;
  if (!settings->get_bool("ui.session_restore.enabled", true)) {
    return SessionRestoreScope::kOff;
  }
  return parse_session_restore_scope(settings->value("ui.session_restore.scope"));
}

bool screen_in_restore_scope(SessionRestoreScope scope,
                             std::string_view screen_id,
                             std::string_view screen_category,
                             std::string_view anchor_screen_id,
                             std::string_view anchor_category) {
  if (screen_id.empty()) return false;
  switch (scope) {
    case SessionRestoreScope::kOff:
      return false;
    case SessionRestoreScope::kCurrentTab:
      return !anchor_screen_id.empty() && screen_id == anchor_screen_id;
    case SessionRestoreScope::kCurrentCategory:
      return (!anchor_category.empty() && screen_category == anchor_category) ||
             (!anchor_screen_id.empty() && screen_id == anchor_screen_id);
    case SessionRestoreScope::kWholeApp:
      return true;
  }
  return false;
}

std::filesystem::path session_state_file_path(const std::string& data_root,
                                              const std::string& account_layout_ini,
                                              const SettingsStore* settings) {
  if (!account_layout_ini.empty()) {
    return std::filesystem::path(account_layout_ini).parent_path() / "session_state.json";
  }
  if (data_root.empty()) return {};
  const std::string acct = sanitize_account_filename(
      settings ? settings->account() : std::string(SettingsStore::kLocalAccount));
  return std::filesystem::path(data_root) / "dashboard" / "sessions" / (acct + ".json");
}

json_util::JsonValue session_snapshot_to_json(const AppSessionSnapshot& snapshot) {
  json_util::JsonObject root;
  root["schema"] = AppSessionSnapshot::kSchemaVersion;
  root["active_screen_id"] = snapshot.active_screen_id;
  root["active_category"] = snapshot.active_category;
  if (!snapshot.active_route.screen_id.empty()) {
    if (auto safe = sanitize_persisted_route(snapshot.active_route)) {
      root["active_route"] = route_to_json(*safe);
    }
  }
  json_util::JsonArray hist;
  const size_t start = snapshot.nav_history.size() > kMaxNavHistoryCapture
                           ? snapshot.nav_history.size() - kMaxNavHistoryCapture
                           : 0;
  for (size_t i = start; i < snapshot.nav_history.size(); ++i) {
    if (auto safe = sanitize_persisted_route(snapshot.nav_history[i])) {
      hist.push_back(route_to_json(*safe));
    }
  }
  root["nav_history"] = std::move(hist);
  root["nav_history_index"] = snapshot.nav_history_index >= static_cast<int>(start)
                                  ? snapshot.nav_history_index - static_cast<int>(start)
                                  : -1;
  root["nav_filter"] = snapshot.nav_filter;
  json_util::JsonArray collapsed;
  for (const auto& g : snapshot.collapsed_nav_groups) collapsed.emplace_back(g);
  root["collapsed_nav_groups"] = std::move(collapsed);
  root["inspector_drawer_expanded"] = snapshot.inspector_drawer_expanded;
  root["inspector_drawer_tab"] = snapshot.inspector_drawer_tab;

  json_util::JsonObject screens;
  for (const auto& [sid, entry] : snapshot.screens) {
    json_util::JsonObject sobj;
    sobj["category"] = entry.category;
    if (!entry.custom_state.empty()) sobj["custom_state"] = entry.custom_state;
    if (!entry.widgets.empty()) sobj["widgets"] = entry.widgets;
    screens[sid] = std::move(sobj);
  }
  root["screens"] = std::move(screens);
  return json_util::JsonValue(std::move(root));
}

std::optional<AppSessionSnapshot> session_snapshot_from_json(const json_util::JsonValue& value) {
  if (!value.is_object()) return std::nullopt;
  const auto* schema = value.find("schema");
  if (!schema || schema->as_int(0) != AppSessionSnapshot::kSchemaVersion) return std::nullopt;

  AppSessionSnapshot snap;
  if (const auto* f = value.find("active_screen_id")) snap.active_screen_id = f->as_string();
  if (const auto* f = value.find("active_category")) snap.active_category = f->as_string();
  if (const auto* f = value.find("active_route")) {
    if (auto route = route_from_json(*f)) snap.active_route = std::move(*route);
  }
  if (const auto* f = value.find("nav_history"); f && f->is_array()) {
    for (const auto& item : *f->as_array()) {
      if (auto route = route_from_json(item)) snap.nav_history.push_back(std::move(*route));
    }
  }
  if (const auto* f = value.find("nav_history_index")) {
    snap.nav_history_index = static_cast<int>(f->as_int(-1));
  }
  if (snap.nav_history.empty()) {
    snap.nav_history_index = -1;
  } else {
    snap.nav_history_index =
        std::clamp(snap.nav_history_index, 0, static_cast<int>(snap.nav_history.size()) - 1);
  }
  if (const auto* f = value.find("nav_filter")) snap.nav_filter = f->as_string();
  if (const auto* f = value.find("collapsed_nav_groups"); f && f->is_array()) {
    for (const auto& item : *f->as_array()) {
      if (item.is_string()) snap.collapsed_nav_groups.push_back(item.as_string());
    }
  }
  if (const auto* f = value.find("inspector_drawer_expanded")) {
    snap.inspector_drawer_expanded = f->as_bool(false);
  }
  if (const auto* f = value.find("inspector_drawer_tab")) {
    snap.inspector_drawer_tab = static_cast<int>(f->as_int(0));
  }
  if (const auto* f = value.find("screens"); f && f->is_object()) {
    for (const auto& [sid, sval] : *f->as_object()) {
      if (!sval.is_object()) continue;
      ScreenSessionEntry entry;
      if (const auto* c = sval.find("category")) entry.category = c->as_string();
      if (const auto* cs = sval.find("custom_state")) entry.custom_state = cs->as_string();
      if (const auto* w = sval.find("widgets"); w && w->is_object()) entry.widgets = *w->as_object();
      snap.screens[sid] = std::move(entry);
    }
  }
  return snap;
}

bool save_session_snapshot_file(const std::filesystem::path& path,
                                const AppSessionSnapshot& snapshot) {
  if (path.empty()) return false;
  if (!ensure_private_dir(path.parent_path())) return false;
  const std::string payload = json_util::json_stringify(session_snapshot_to_json(snapshot), true);
  const std::filesystem::path tmp = path.string() + ".tmp." + std::to_string(::getpid());
  const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
  if (fd < 0) return false;
  size_t written = 0;
  bool ok = true;
  while (written < payload.size()) {
    const ssize_t n = ::write(fd, payload.data() + written, payload.size() - written);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) continue;
      ok = false;
      break;
    }
    written += static_cast<size_t>(n);
  }
  if (ok && ::fsync(fd) != 0) ok = false;
  if (::close(fd) != 0) ok = false;
  if (!ok) {
    ::unlink(tmp.c_str());
    return false;
  }
  ::chmod(tmp.c_str(), 0600);
  std::error_code ec;
  std::filesystem::rename(tmp, path, ec);
  if (ec) {
    ::unlink(tmp.c_str());
    return false;
  }
  return true;
}

std::optional<AppSessionSnapshot> load_session_snapshot_file(const std::filesystem::path& path) {
  if (path.empty()) return std::nullopt;
  std::ifstream in(path);
  if (!in.is_open()) return std::nullopt;
  std::ostringstream buf;
  buf << in.rdbuf();
  json_util::JsonValue parsed;
  if (!json_util::json_parse(buf.str(), parsed)) return std::nullopt;
  return session_snapshot_from_json(parsed);
}

void remove_session_snapshot_file(const std::filesystem::path& path) {
  if (path.empty()) return;
  std::error_code ec;
  std::filesystem::remove(path, ec);
}

}  // namespace rp::dashboard
