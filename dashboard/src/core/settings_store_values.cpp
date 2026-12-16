#include "core/settings_store.hpp"

#include <algorithm>

namespace rp::dashboard {

using json_util::JsonValue;

namespace {

std::optional<std::string> text_of(const JsonValue& value) {
  if (value.is_string()) return value.as_string();
  if (value.is_bool()) return std::string(value.as_bool() ? "true" : "false");
  if (value.is_number()) return json_util::json_stringify(value);
  return std::nullopt;
}

}  // namespace

// ---- Catalog and values ----------------------------------------------------------------------

void SettingsStore::define(PreferenceDefinition definition) {
  for (auto& row : catalog_) {
    if (row.key == definition.key) {
      row = std::move(definition);
      return;
    }
  }
  catalog_.push_back(std::move(definition));
}

const PreferenceDefinition* SettingsStore::definition(const std::string& key) const {
  for (const auto& row : catalog_) {
    if (row.key == key) return &row;
  }
  return nullptr;
}

PreferenceScope SettingsStore::scope_of(const std::string& key) const {
  // Never depends on the current account: what an account file holds under a key this build
  // has no row for is written back as it was, and not read.
  const auto* row = definition(key);
  return row ? row->scope : PreferenceScope::kDevice;
}

SettingsStore::Layer& SettingsStore::layer_for(const std::string& key) {
  switch (scope_of(key)) {
    case PreferenceScope::kAccount: return account_;
    case PreferenceScope::kSession: return session_;
    case PreferenceScope::kDevice: break;
  }
  return device_;
}

const JsonValue* SettingsStore::find(const std::string& key) const {
  const Layer& layer = const_cast<SettingsStore*>(this)->layer_for(key);
  const auto it = layer.values.find(key);
  return it == layer.values.end() ? nullptr : &it->second;
}

std::optional<std::string> SettingsStore::valid_text(const std::string& key) const {
  const JsonValue* stored = find(key);
  if (!stored) return std::nullopt;
  auto text = text_of(*stored);
  const auto* row = definition(key);
  if (!text || !row) return text;
  return accept_preference(*row, *text);
}

std::string SettingsStore::value(const std::string& key) const {
  if (auto text = valid_text(key)) return *text;
  const auto* row = definition(key);
  return row ? row->default_value : std::string();
}

std::string SettingsStore::get_string(const std::string& key, std::string_view fallback) const {
  const auto text = valid_text(key);
  return text ? *text : std::string(fallback);
}

int SettingsStore::get_int(const std::string& key, int fallback) const {
  const auto text = valid_text(key);
  if (!text) return fallback;
  const auto number = coerce_preference(PreferenceType::kInt, *text);
  return number ? std::stoi(*number) : fallback;
}

bool SettingsStore::get_bool(const std::string& key, bool fallback) const {
  const auto text = valid_text(key);
  if (!text) return fallback;
  const auto flag = coerce_preference(PreferenceType::kBool, *text);
  return flag ? *flag == "true" : fallback;
}

bool SettingsStore::set_value(const std::string& key, std::string_view raw) {
  std::string text(raw);
  if (const auto* row = definition(key)) {
    const auto accepted = accept_preference(*row, raw);
    if (!accepted) return false;
    text = *accepted;
  }
  if (valid_text(key) == text) return true;  // unchanged: not a change to save
  const std::string before = value(key);
  Layer& layer = layer_for(key);
  layer.values[key] = JsonValue(text);
  layer.dirty.insert(key);
  if (value(key) != before) notify(key);
  return true;
}

void SettingsStore::set_string(const std::string& key, std::string value) {
  set_value(key, value);
}

void SettingsStore::set_int(const std::string& key, int value) {
  set_value(key, std::to_string(value));
}

void SettingsStore::set_bool(const std::string& key, bool value) {
  set_value(key, value ? "true" : "false");
}

void SettingsStore::remove(const std::string& key) {
  const std::string before = value(key);
  Layer& layer = layer_for(key);
  layer.values.erase(key);
  layer.dirty.insert(key);
  if (value(key) != before) notify(key);
}

bool SettingsStore::contains(const std::string& key) const { return find(key) != nullptr; }

size_t SettingsStore::size() const {
  return device_.values.size() + account_.values.size() + session_.values.size();
}

// ---- Accounts and subscribers ----------------------------------------------------------------

bool SettingsStore::reload() {
  const auto before = snapshot();
  const bool loaded = load();
  notify_changes(before);
  return loaded;
}

int SettingsStore::subscribe(ChangeCallback callback) {
  subscribers_.emplace_back(next_subscriber_, std::move(callback));
  return next_subscriber_++;
}

int SettingsStore::subscribe_account(AccountCallback callback) {
  account_subscribers_.emplace_back(next_subscriber_, std::move(callback));
  return next_subscriber_++;
}

void SettingsStore::unsubscribe(int id) {
  const auto matches = [id](const auto& s) { return s.first == id; };
  subscribers_.erase(std::remove_if(subscribers_.begin(), subscribers_.end(), matches),
                     subscribers_.end());
  account_subscribers_.erase(
      std::remove_if(account_subscribers_.begin(), account_subscribers_.end(), matches),
      account_subscribers_.end());
}

std::map<std::string, std::string> SettingsStore::snapshot() const {
  std::map<std::string, std::string> out;
  for (const auto& row : catalog_) out[row.key] = value(row.key);
  for (const Layer* layer : std::initializer_list<const Layer*>{&device_, &account_, &session_}) {
    for (const auto& entry : layer->values) out[entry.first] = value(entry.first);
  }
  return out;
}

void SettingsStore::notify_changes(const std::map<std::string, std::string>& before) const {
  auto after = snapshot();
  for (const auto& entry : before) after.emplace(entry.first, value(entry.first));
  for (const auto& [key, now] : after) {
    const auto was = before.find(key);
    if (was == before.end() ? !now.empty() : was->second != now) notify(key);
  }
}

void SettingsStore::notify(const std::string& key) const {
  const auto subscribers = subscribers_;  // a callback may unsubscribe
  for (const auto& subscriber : subscribers) subscriber.second(key, value(key));
}

}  // namespace rp::dashboard
