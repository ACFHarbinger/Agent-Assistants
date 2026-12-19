#include "layout_store.hpp"

#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMainWindow>
#include <QRect>
#include <QScreen>
#include <QSplitter>

#include <algorithm>
#include <filesystem>
#include <utility>
#include <vector>

#include "core/ca_control.hpp"

namespace rp::dashboard::common {

namespace {

QString& backing_file_ref() {
  static QString path;
  return path;
}

QString qkey(const std::string& key) { return QString::fromStdString(key); }

// Installed providers, newest last. A window removes only its own, so a window closing after
// its replacement was built (an account switch) leaves the new one's provider in place.
struct ProviderSlots {
  int next_token = 0;
  std::vector<std::pair<int, LayoutStore::DefaultProvider>> providers;
};

ProviderSlots& provider_slots() {
  static ProviderSlots registry;
  return registry;
}

struct RestorePredicateSlots {
  int next_token = 0;
  std::vector<std::pair<int, LayoutStore::ScreenRestorePredicate>> predicates;
};

RestorePredicateSlots& restore_predicate_slots() {
  static RestorePredicateSlots registry;
  return registry;
}

std::optional<QString> screen_default(std::string_view screen_id, std::string_view name) {
  return LayoutStore::preference_default("screen_defaults." + std::string(screen_id) + "." +
                                         std::string(name));
}

}  // namespace

int LayoutStore::set_screen_restore_predicate(ScreenRestorePredicate predicate) {
  RestorePredicateSlots& registry = restore_predicate_slots();
  registry.predicates.emplace_back(++registry.next_token, std::move(predicate));
  return registry.next_token;
}

void LayoutStore::clear_screen_restore_predicate(int token) {
  auto& predicates = restore_predicate_slots().predicates;
  predicates.erase(std::remove_if(predicates.begin(), predicates.end(),
                                  [token](const auto& entry) { return entry.first == token; }),
                   predicates.end());
}

bool LayoutStore::may_restore_screen(std::string_view screen_id) {
  if (screen_id == "window") return true;
  const auto& predicates = restore_predicate_slots().predicates;
  if (predicates.empty() || !predicates.back().second) return true;
  return predicates.back().second(screen_id);
}

int LayoutStore::set_default_provider(DefaultProvider provider) {
  ProviderSlots& registry = provider_slots();
  registry.providers.emplace_back(++registry.next_token, std::move(provider));
  return registry.next_token;
}

void LayoutStore::clear_default_provider(int token) {
  auto& providers = provider_slots().providers;
  providers.erase(std::remove_if(providers.begin(), providers.end(),
                                 [token](const auto& entry) { return entry.first == token; }),
                  providers.end());
}

std::optional<QString> LayoutStore::preference_default(const std::string& key) {
  const auto& providers = provider_slots().providers;
  if (providers.empty() || !providers.back().second) return std::nullopt;
  return providers.back().second(key);
}

std::optional<QString> LayoutStore::saved_filter_text(std::string_view screen_id,
                                                      std::string_view name) {
  auto s = make_settings();
  const QString key = qkey(rp::dashboard::screen_filter_key(screen_id, name));
  if (!s->contains(key)) return std::nullopt;
  return s->value(key).toString();
}

void LayoutStore::set_backing_file(const QString& ini_path) {
  backing_file_ref() = ini_path.trimmed();
}

QString LayoutStore::backing_file() { return backing_file_ref(); }

QString LayoutStore::backing_file_for_data_root(const std::string& data_root) {
  if (data_root.empty()) return {};
  const std::filesystem::path p = std::filesystem::path(data_root) / "dashboard" / "layout.ini";
  return QString::fromStdString(p.string());
}

std::unique_ptr<QSettings> LayoutStore::make_settings() {
  const QString custom = backing_file_ref();
  if (!custom.isEmpty()) {
    const QFileInfo fi(custom);
    QDir().mkpath(fi.absolutePath());
    return std::make_unique<QSettings>(custom, QSettings::IniFormat);
  }
  return std::make_unique<QSettings>(QSettings::IniFormat, QSettings::UserScope,
                                     QString::fromLatin1(rp::dashboard::ca::kOrganizationName),
                                     QString::fromLatin1(rp::dashboard::ca::kApplicationName));
}

void LayoutStore::clear_all() {
  auto s = make_settings();
  s->remove(qkey(rp::dashboard::layout_root_group()));
  s->sync();
}

void LayoutStore::clear_screen(std::string_view screen_id) {
  const std::string sid = rp::dashboard::sanitize_layout_segment(screen_id);
  if (sid == "window") return;
  auto s = make_settings();
  s->remove(qkey(rp::dashboard::layout_root_group() + "/screens/" + sid));
  s->remove(qkey(rp::dashboard::layout_root_group() + "/splitters/" + sid));
  s->sync();
}

void LayoutStore::clear_screens_except(
    const std::function<bool(std::string_view screen_id)>& keep) {
  auto s = make_settings();
  const QString screens_prefix = qkey(rp::dashboard::layout_root_group() + "/screens");
  s->beginGroup(screens_prefix);
  const QStringList screen_groups = s->childGroups();
  s->endGroup();
  for (const QString& group : screen_groups) {
    const std::string sid = group.toStdString();
    if (!keep || !keep(sid)) {
      s->remove(screens_prefix + QLatin1Char('/') + group);
    }
  }
  const QString splitters_prefix = qkey(rp::dashboard::layout_root_group() + "/splitters");
  s->beginGroup(splitters_prefix);
  const QStringList splitter_groups = s->childGroups();
  s->endGroup();
  for (const QString& group : splitter_groups) {
    const std::string sid = group.toStdString();
    if (sid == "window") continue;
    if (!keep || !keep(sid)) {
      s->remove(splitters_prefix + QLatin1Char('/') + group);
    }
  }
  s->sync();
}

void LayoutStore::save_window(const QMainWindow* window) {
  if (!window) return;
  auto s = make_settings();
  s->setValue(qkey(rp::dashboard::window_geometry_key()), window->saveGeometry());
  s->setValue(qkey(rp::dashboard::window_state_key()), window->saveState());
  const QRect g =
      (window->isMaximized() && window->normalGeometry().isValid()) ? window->normalGeometry()
                                                                    : window->geometry();
  s->setValue(qkey(rp::dashboard::layout_root_group() + "/window/width"), std::max(800, g.width()));
  s->setValue(qkey(rp::dashboard::layout_root_group() + "/window/height"),
              std::max(600, g.height()));
  s->sync();
}

bool LayoutStore::restore_window(QMainWindow* window) {
  if (!window) return false;
  auto s = make_settings();
  const QByteArray geom = s->value(qkey(rp::dashboard::window_geometry_key())).toByteArray();
  const QByteArray state = s->value(qkey(rp::dashboard::window_state_key())).toByteArray();
  bool restored = false;
  if (!geom.isEmpty()) {
    restored = window->restoreGeometry(geom);
  }
  if (!state.isEmpty()) {
    window->restoreState(state);
  }
  if (restored) {
    const int saved_w = s->value(qkey(rp::dashboard::layout_root_group() + "/window/width"), 0).toInt();
    const int saved_h =
        s->value(qkey(rp::dashboard::layout_root_group() + "/window/height"), 0).toInt();
    if (!window->isMaximized() && saved_w >= 800 && saved_h >= 600 &&
        (window->width() != saved_w || window->height() != saved_h)) {
      window->resize(saved_w, saved_h);
    }
    // Clamp position back onto an active screen if a previous monitor was disconnected.
    const QRect g = window->geometry();
    bool on_any_screen = false;
    for (QScreen* scr : QGuiApplication::screens()) {
      if (scr && scr->availableGeometry().intersects(g)) {
        on_any_screen = true;
        break;
      }
    }
    if (!on_any_screen) {
      if (QScreen* primary = QGuiApplication::primaryScreen()) {
        const QRect avail = primary->availableGeometry();
        const int x = std::clamp(g.x(), avail.left(), std::max(avail.left(), avail.right() - g.width()));
        const int y = std::clamp(g.y(), avail.top(), std::max(avail.top(), avail.bottom() - g.height()));
        window->move(x, y);
      }
    }
  }
  return restored;
}

void LayoutStore::save_last_route(const rp::dashboard::NavigationRequest& req) {
  const std::string uri = rp::dashboard::format_persisted_route(req);
  if (uri.empty()) return;
  auto s = make_settings();
  s->setValue(qkey(rp::dashboard::last_route_key()), QString::fromStdString(uri));
  s->sync();
}

std::optional<rp::dashboard::NavigationRequest> LayoutStore::load_last_route() {
  auto s = make_settings();
  const QString raw = s->value(qkey(rp::dashboard::last_route_key())).toString();
  if (raw.isEmpty()) return std::nullopt;
  return rp::dashboard::parse_persisted_route(raw.toStdString());
}

void LayoutStore::save_nav_filter(const QString& query) {
  auto s = make_settings();
  s->setValue(qkey(rp::dashboard::nav_filter_key()), query);
  s->sync();
}

QString LayoutStore::load_nav_filter() {
  auto s = make_settings();
  return s->value(qkey(rp::dashboard::nav_filter_key())).toString();
}

void LayoutStore::save_splitter(std::string_view screen_id,
                                std::string_view name,
                                const QSplitter* splitter) {
  if (!splitter) return;
  auto s = make_settings();
  s->setValue(qkey(rp::dashboard::splitter_key(screen_id, name)), splitter->saveState());
  s->sync();
}

bool LayoutStore::restore_splitter(std::string_view screen_id,
                                   std::string_view name,
                                   QSplitter* splitter) {
  if (!splitter) return false;
  if (!may_restore_screen(screen_id)) return false;
  auto s = make_settings();
  const QByteArray raw = s->value(qkey(rp::dashboard::splitter_key(screen_id, name))).toByteArray();
  if (raw.isEmpty()) return false;
  return splitter->restoreState(raw);
}

void LayoutStore::bind_splitter(std::string_view screen_id,
                                std::string_view name,
                                QSplitter* splitter,
                                const QList<int>& default_sizes) {
  if (!splitter) return;
  if (!restore_splitter(screen_id, name, splitter) && !default_sizes.isEmpty()) {
    splitter->setSizes(default_sizes);
  }
  const std::string sid(screen_id);
  const std::string sname(name);
  QObject::connect(splitter, &QSplitter::splitterMoved, splitter,
                   [sid, sname, splitter](int, int) {
                     LayoutStore::save_splitter(sid, sname, splitter);
                   });
}

void LayoutStore::save_filter_string(std::string_view screen_id,
                                     std::string_view name,
                                     const QString& value) {
  auto s = make_settings();
  s->setValue(qkey(rp::dashboard::screen_filter_key(screen_id, name)), value);
  s->sync();
}

QString LayoutStore::load_filter_string(std::string_view screen_id,
                                        std::string_view name,
                                        const QString& fallback) {
  if (!may_restore_screen(screen_id)) {
    if (const auto preferred = screen_default(screen_id, name)) return *preferred;
    return fallback;
  }
  auto s = make_settings();
  const QString key = qkey(rp::dashboard::screen_filter_key(screen_id, name));
  if (!s->contains(key)) {
    if (const auto preferred = screen_default(screen_id, name)) return *preferred;
  }
  return s->value(key, fallback).toString();
}

void LayoutStore::save_filter_bool(std::string_view screen_id,
                                   std::string_view name,
                                   bool value) {
  auto s = make_settings();
  s->setValue(qkey(rp::dashboard::screen_filter_key(screen_id, name)), value);
  s->sync();
}

bool LayoutStore::load_filter_bool(std::string_view screen_id,
                                   std::string_view name,
                                   bool fallback) {
  if (!may_restore_screen(screen_id)) {
    if (const auto preferred = screen_default(screen_id, name)) return *preferred == "true";
    return fallback;
  }
  auto s = make_settings();
  const QString key = qkey(rp::dashboard::screen_filter_key(screen_id, name));
  if (!s->contains(key)) {
    if (const auto preferred = screen_default(screen_id, name)) return *preferred == "true";
  }
  return s->value(key, fallback).toBool();
}

void LayoutStore::save_filter_int(std::string_view screen_id, std::string_view name, int value) {
  auto s = make_settings();
  s->setValue(qkey(rp::dashboard::screen_filter_key(screen_id, name)), value);
  s->sync();
}

int LayoutStore::load_filter_int(std::string_view screen_id, std::string_view name, int fallback) {
  if (!may_restore_screen(screen_id)) {
    bool ok = false;
    if (const auto preferred = screen_default(screen_id, name)) {
      const int value = preferred->toInt(&ok);
      if (ok) return value;
    }
    return fallback;
  }
  auto s = make_settings();
  const QString key = qkey(rp::dashboard::screen_filter_key(screen_id, name));
  if (!s->contains(key)) {
    bool ok = false;
    if (const auto preferred = screen_default(screen_id, name)) {
      const int value = preferred->toInt(&ok);
      if (ok) return value;
    }
  }
  return s->value(key, fallback).toInt();
}

void LayoutStore::save_filter_list(std::string_view screen_id,
                                   std::string_view name,
                                   const QStringList& values) {
  auto s = make_settings();
  s->setValue(qkey(rp::dashboard::screen_filter_key(screen_id, name)), values);
  s->sync();
}

QStringList LayoutStore::load_filter_list(std::string_view screen_id,
                                          std::string_view name,
                                          const QStringList& fallback) {
  if (!may_restore_screen(screen_id)) return fallback;
  auto s = make_settings();
  const QString key = qkey(rp::dashboard::screen_filter_key(screen_id, name));
  if (!s->contains(key)) return fallback;
  return s->value(key).toStringList();
}

void LayoutStore::save_sort_string(std::string_view screen_id,
                                   std::string_view name,
                                   const QString& value) {
  auto s = make_settings();
  s->setValue(qkey(rp::dashboard::screen_sort_key(screen_id, name)), value);
  s->sync();
}

QString LayoutStore::load_sort_string(std::string_view screen_id,
                                      std::string_view name,
                                      const QString& fallback) {
  if (!may_restore_screen(screen_id)) return fallback;
  auto s = make_settings();
  return s->value(qkey(rp::dashboard::screen_sort_key(screen_id, name)), fallback).toString();
}

void LayoutStore::save_sort_int(std::string_view screen_id, std::string_view name, int value) {
  auto s = make_settings();
  s->setValue(qkey(rp::dashboard::screen_sort_key(screen_id, name)), value);
  s->sync();
}

int LayoutStore::load_sort_int(std::string_view screen_id, std::string_view name, int fallback) {
  if (!may_restore_screen(screen_id)) return fallback;
  auto s = make_settings();
  return s->value(qkey(rp::dashboard::screen_sort_key(screen_id, name)), fallback).toInt();
}

}  // namespace rp::dashboard::common
