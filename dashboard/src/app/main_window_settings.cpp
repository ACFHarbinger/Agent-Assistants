// MainWindow: applying the preference rows Application Settings edits (appearance,
// background image, global shortcuts, log level) and the preview/batch hooks it uses.

#include "app/main_window.hpp"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFont>

#include <optional>

#include "app/background_canvas.hpp"
#include "app/dashboard_logging.hpp"
#include "core/global_shortcuts.hpp"
#include "core/theme_settings.hpp"
#include "screens/review/review_thumb_provider.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard {

namespace {

// The font the application started with; a chosen family replaces only its family.
void apply_font_family(const std::string& family) {
  static std::optional<QFont> base;
  if (!base) base = QApplication::font();
  QFont font = *base;
  if (!family.empty()) font.setFamilies({QString::fromStdString(family)});
  if (!(QApplication::font() == font)) QApplication::setFont(font);
}

}  // namespace

void MainWindow::apply_theme_options(const ThemeOptions& options, bool persist) {
  const ThemeOptions clean = normalize_theme_options(options);
  theme_options_ = clean;
  current_theme_ = clean.theme_id;
  font_scale_ = clean.font_scale;
  // Painted widgets read the palette and the sizes from these; set them before the restyle
  // repaints them.
  setProperty("theme_id", QString::fromStdString(clean.theme_id));
  setProperty(ui::kThemeColorsProperty, ui::theme_colors_map(clean));
  setProperty(ui::kThemeMetricsProperty, ui::theme_metrics_map(clean));
  apply_font_family(clean.font_family);
  // Containers turn transparent only when the image really loaded.
  ThemeOptions styled = clean;
  if (!apply_background(clean)) styled.background.enabled = false;
  setStyleSheet(QString::fromStdString(stylesheet_for_theme(styled)));
  update_tasks_nav_badge();
  update_questions_nav_badge();
  size_desk_rule();
  update_status_bar_pills();
  if (theme_box_) {
    const int idx = theme_box_->findData(QString::fromStdString(clean.theme_id));
    if (idx >= 0 && theme_box_->currentIndex() != idx) {
      theme_box_->blockSignals(true);
      theme_box_->setCurrentIndex(idx);
      theme_box_->blockSignals(false);
    }
  }
  if (theme_studio_ && theme_studio_->current_options() != clean) {
    theme_studio_->set_options(clean, false, false);
  }
  if (persist) {
    if (settings_) {
      begin_settings_batch();
      store_theme_options(*settings_, clean);
      settings_->save();
      end_settings_batch();
    } else {
      ui::ThemeStudioWidget::save_options(clean);
    }
  }
  place_task_tray();
}

void MainWindow::preview_theme_options(const ThemeOptions& options) {
  if (normalize_theme_options(options) != theme_options_) apply_theme_options(options, false);
}

void MainWindow::revert_theme_preview() {
  if (!settings_) return;
  const ThemeOptions saved = load_theme_options(*settings_);
  if (saved != theme_options_) apply_theme_options(saved, false);
}

bool MainWindow::apply_background(const ThemeOptions& options) {
  if (!background_canvas_) return false;
  const BackgroundLayer layer = effective_background(options);
  const auto palette = resolved_palette(options);
  const bool shown = background_canvas_->set_background(options.background.enabled, layer,
                                                        QColor(QString::fromStdString(palette.at("bg"))));
  if (shown || !background_requested(options)) {
    // Take the old notice off the status line once the image loads (or is switched off).
    if (!background_notice_.isEmpty() && footer_status_ && footer_status_->text() == background_notice_) {
      footer_status_->clear();
    }
    background_notice_.clear();
    background_notice_path_.clear();
  } else if (background_notice_path_ != layer.path) {
    // One notice per path: the stored path is left as it is (the drive may come back).
    background_notice_path_ = layer.path;
    background_notice_ = background_canvas_->error() +
                         tr(" The window uses its plain colour instead.");
    if (footer_status_) footer_status_->setText(background_notice_);
  }
  return shown;
}

void MainWindow::begin_settings_batch() { ++settings_batch_depth_; }

void MainWindow::end_settings_batch() {
  if (settings_batch_depth_ > 0) --settings_batch_depth_;
  if (settings_batch_depth_ == 0 && settings_batch_pending_) {
    settings_batch_pending_ = false;
    apply_settings_from_store();
  }
}

void MainWindow::apply_setting_change(const std::string& key, const std::string& value) {
  if (is_appearance_key(key)) {
    const ThemeOptions next = load_theme_options(*settings_);
    if (next != theme_options_) apply_theme_options(next, false);
  } else if (key == "ui.sidebar_collapsed") {
    if ((value == "true") != sidebar_collapsed_) apply_sidebar_collapsed(value == "true", false);
  } else if (key == "ui.nav_desk") {
    apply_nav_desk(value, false);
  } else if (key == "ui.task_tray_collapsed" && task_tray_) {
    const QSignalBlocker block(task_tray_);  // collapsed_changed persists
    task_tray_->set_collapsed(value == "true");
  } else if (key.rfind("ui.shortcuts.", 0) == 0) {
    apply_shortcut_bindings();
  } else if (key == "logging.level") {
    dashboard_logging::apply_level(value);
  }
}

void MainWindow::apply_settings_from_store() {
  if (!settings_) return;
  const ThemeOptions next = load_theme_options(*settings_);
  if (next != theme_options_) apply_theme_options(next, false);
  for (const char* key : {"ui.sidebar_collapsed", "ui.nav_desk", "ui.task_tray_collapsed", "logging.level"}) {
    apply_setting_change(key, settings_->value(key));
  }
  apply_shortcut_bindings();
}

void MainWindow::bind_global_shortcut(const char* action_id, std::function<void()> handler) {
  global_shortcuts_[action_id].handler = std::move(handler);
}

void MainWindow::apply_shortcut_bindings() {
  for (auto& [id, binding] : global_shortcuts_) {
    const GlobalShortcutAction* action = find_global_shortcut(id);
    if (!action) continue;
    std::string text = settings_ ? settings_->value(shortcut_preference_key(id)) : std::string();
    if (text.empty()) text = action->default_keys;
    std::vector<QKeySequence> keys;
    // "none" is a deliberate unbinding.
    for (const auto& part : text == "none" ? std::vector<std::string>{} : split_shortcut_keys(text)) {
      const QKeySequence key = QKeySequence::fromString(QString::fromStdString(part),
                                                        QKeySequence::PortableText);
      if (!key.isEmpty()) keys.push_back(key);
    }
    while (binding.shortcuts.size() < keys.size()) {
      auto* shortcut = new QShortcut(this);
      shortcut->setContext(Qt::WindowShortcut);
      connect(shortcut, &QShortcut::activated, this, [this, id = id] {
        const auto it = global_shortcuts_.find(id);
        if (it != global_shortcuts_.end() && it->second.handler) it->second.handler();
      });
      binding.shortcuts.push_back(shortcut);
    }
    for (size_t i = 0; i < binding.shortcuts.size(); ++i) {
      QShortcut* shortcut = binding.shortcuts[i];
      shortcut->setKey(i < keys.size() ? keys[i] : QKeySequence());
      shortcut->setEnabled(i < keys.size());
    }
  }
}

QList<QKeySequence> MainWindow::shortcut_keys(const std::string& action_id) const {
  QList<QKeySequence> out;
  const auto it = global_shortcuts_.find(action_id);
  if (it == global_shortcuts_.end()) return out;
  for (const QShortcut* shortcut : it->second.shortcuts) {
    if (shortcut->isEnabled() && !shortcut->key().isEmpty()) out.push_back(shortcut->key());
  }
  return out;
}

std::string MainWindow::review_thumbnail_dir() const {
  // The same folder Review gives its ThumbnailProvider (ReviewWidget::set_data_root).
  const std::string& root = screen_data_root_.empty() ? data_root_ : screen_data_root_;
  return root.empty() ? std::string() : root + "/dashboard/thumbs";
}

int MainWindow::clear_thumbnail_caches() {
  for (auto* provider : findChildren<review::ThumbnailProvider*>()) provider->clear_memory_cache();
  const std::string dir = review_thumbnail_dir();
  if (dir.empty()) return 0;
  // Only the provider's own cache files (it prunes the same pattern), never subfolders.
  int removed = 0;
  const QDir folder(QString::fromStdString(dir));
  for (const QFileInfo& entry : folder.entryInfoList({QStringLiteral("*.png")}, QDir::Files)) {
    if (QFile::remove(entry.absoluteFilePath())) ++removed;
  }
  return removed;
}

}  // namespace rp::dashboard
