#include "ui/theme/theme_studio_widget.hpp"

#include <QColor>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QSize>
#include <QSlider>
#include <QStyle>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <memory>

#include "ui/frame/layout_store.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::ui {
namespace {

std::unique_ptr<QSettings> open_settings(const QString& ini_path) {
  const QString trimmed = ini_path.trimmed();
  if (!trimmed.isEmpty()) {
    const QFileInfo fi(trimmed);
    QDir().mkpath(fi.absolutePath());
    return std::make_unique<QSettings>(trimmed, QSettings::IniFormat);
  }
  return rp::dashboard::common::LayoutStore::make_settings();
}

void repolish(QWidget* w) {
  if (!w) return;
  if (QStyle* s = w->style()) {
    s->unpolish(w);
    s->polish(w);
  }
  w->update();
}

QIcon make_color_dot_icon(const char* hex, int size = 12) {
  QPixmap pm(size, size);
  pm.fill(Qt::transparent);
  QPainter painter(&pm);
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setPen(Qt::NoPen);
  painter.setBrush(QColor(QString::fromLatin1(hex)));
  painter.drawEllipse(1, 1, size - 2, size - 2);
  return QIcon(pm);
}

QIcon make_palette_triad_icon(const rp::dashboard::ThemePalette& pal) {
  constexpr int kWidth = 34;
  constexpr int kHeight = 14;
  QPixmap pm(kWidth, kHeight);
  pm.fill(Qt::transparent);
  QPainter painter(&pm);
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setPen(QColor(QString::fromLatin1(pal.border_strong)));

  const char* swatches[3] = {pal.bg, pal.bg_raised, pal.accent};
  for (int i = 0; i < 3; ++i) {
    painter.setBrush(QColor(QString::fromLatin1(swatches[i])));
    painter.drawRoundedRect(1 + i * 11, 2, 10, 10, 3, 3);
  }
  return QIcon(pm);
}

const char* subtitle_for_theme(std::string_view theme_id) {
  if (theme_id == "velvet") return "Warm Dark";
  if (theme_id == "parchment") return "Warm Light";
  return "Deep Slate";
}

int scale_to_slider(double scale) {
  const double clamped =
      std::isfinite(scale)
          ? std::clamp(scale, rp::dashboard::kThemeMinFontScale, rp::dashboard::kThemeMaxFontScale)
          : 1.0;
  return static_cast<int>(std::llround(clamped * 100.0));
}

double slider_to_scale(int value) {
  return std::clamp(static_cast<double>(value) / 100.0, rp::dashboard::kThemeMinFontScale,
                    rp::dashboard::kThemeMaxFontScale);
}

}  // namespace

ThemeStudioWidget::ThemeStudioWidget(QWidget* parent, const QString& settings_ini_path)
    : QWidget(parent), settings_ini_path_(settings_ini_path) {
  setObjectName(QStringLiteral("themeStudioWidget"));
  options_ = load_saved_options(settings_ini_path_);
  build_ui();
  sync_controls_from_options();
  update_preview();
}

rp::dashboard::ThemeOptions ThemeStudioWidget::load_saved_options(
    const QString& settings_ini_path) {
  auto s = open_settings(settings_ini_path);
  rp::dashboard::ThemeOptions opts;
  opts.theme_id = s->value(QString::fromLatin1(kKeyTheme),
                           QString::fromLatin1(rp::dashboard::kDefaultThemeId))
                      .toString()
                      .toStdString();
  opts.accent_override =
      s->value(QString::fromLatin1(kKeyAccent), QString()).toString().toStdString();
  opts.density = rp::dashboard::parse_density(
      s->value(QString::fromLatin1(kKeyDensity), QStringLiteral("comfortable"))
          .toString()
          .toStdString());
  bool ok = false;
  const double saved_scale = s->value(QString::fromLatin1(kKeyFontScale), 1.0).toDouble(&ok);
  opts.font_scale = ok ? saved_scale : 1.0;
  return rp::dashboard::normalize_theme_options(opts);
}

void ThemeStudioWidget::save_options(const rp::dashboard::ThemeOptions& raw_options,
                                     const QString& settings_ini_path) {
  const rp::dashboard::ThemeOptions opts = rp::dashboard::normalize_theme_options(raw_options);
  auto s = open_settings(settings_ini_path);
  s->setValue(QString::fromLatin1(kKeyTheme), QString::fromStdString(opts.theme_id));
  s->setValue(QString::fromLatin1(kKeyAccent), QString::fromStdString(opts.accent_override));
  s->setValue(QString::fromLatin1(kKeyDensity),
              QString::fromStdString(rp::dashboard::density_id(opts.density)));
  s->setValue(QString::fromLatin1(kKeyFontScale), opts.font_scale);
  s->sync();
}

void ThemeStudioWidget::set_options(const rp::dashboard::ThemeOptions& options,
                                    bool persist,
                                    bool emit_signal) {
  options_ = rp::dashboard::normalize_theme_options(options);
  sync_controls_from_options();
  update_preview();
  if (persist && !options_source_) save_options(options_, settings_ini_path_);
  if (emit_signal) emit theme_changed(options_);
}

void ThemeStudioWidget::set_options_source(std::function<rp::dashboard::ThemeOptions()> source) {
  options_source_ = std::move(source);
}

void ThemeStudioWidget::reload_from_settings() {
  set_options(options_source_ ? options_source_() : load_saved_options(settings_ini_path_),
              /*persist*/ false, /*emit_signal*/ true);
}

void ThemeStudioWidget::reset_to_defaults() {
  const rp::dashboard::ThemeOptions stock;
  rp::dashboard::ThemeOptions next = options_;
  next.theme_id = stock.theme_id;
  next.accent_override = stock.accent_override;
  next.density = stock.density;
  next.font_scale = stock.font_scale;
  set_options(next, /*persist*/ true, /*emit_signal*/ true);
}

void ThemeStudioWidget::apply_and_save() {
  if (!options_source_) save_options(options_, settings_ini_path_);
  emit theme_changed(options_);
}

void ThemeStudioWidget::build_ui() {
  auto* root = new QVBoxLayout(this);
  theme_gaps(this, root, "14", {"space_xxl"});

  auto* title = new QLabel(QStringLiteral("Appearance & Theme Studio"), this);
  title->setObjectName(QStringLiteral("statValue"));
  auto* subtitle = new QLabel(
      QStringLiteral("Customize base theme, accent override, UI density, and font scale with live "
                     "preview."),
      this);
  subtitle->setObjectName(QStringLiteral("mutedLabel"));
  subtitle->setWordWrap(true);
  root->addWidget(title);
  root->addWidget(subtitle);

  // ---- 1. Base Theme Selector ----------------------------------------------
  auto* theme_card = new QFrame(this);
  theme_card->setProperty("card", true);
  auto* theme_layout = new QVBoxLayout(theme_card);
  theme_gaps(theme_card, theme_layout, "space_md");
  auto* theme_heading = new QLabel(QStringLiteral("Base Theme"), theme_card);
  theme_heading->setObjectName(QStringLiteral("taskTrayTitle"));
  theme_layout->addWidget(theme_heading);

  auto* theme_row = new QHBoxLayout();
  theme_gaps(theme_card, theme_row, "space_sm");
  for (std::string_view tid : rp::dashboard::known_theme_ids()) {
    const rp::dashboard::ThemePalette& pal = rp::dashboard::palette_for(tid);
    const QString label = QStringLiteral("%1\n%2")
                              .arg(QString::fromLatin1(pal.label),
                                   QString::fromLatin1(subtitle_for_theme(tid)));
    auto* btn = new QPushButton(label, theme_card);
    btn->setObjectName(QStringLiteral("themeCard"));
    btn->setIcon(make_palette_triad_icon(pal));
    btn->setIconSize(QSize(18, 9));
    btn->setCursor(Qt::PointingHandCursor);
    const std::string id_str(tid);
    connect(btn, &QPushButton::clicked, this, [this, id_str] {
      if (syncing_) return;
      options_.theme_id = id_str;
      commit_change(true);
    });
    theme_row->addWidget(btn, 1);
    theme_cards_.push_back({id_str, btn});
  }
  theme_layout->addLayout(theme_row);
  root->addWidget(theme_card);

  // ---- 2. Accent Colour Presets + Custom Hex -------------------------------
  auto* accent_card = new QFrame(this);
  accent_card->setProperty("card", true);
  auto* accent_layout = new QVBoxLayout(accent_card);
  theme_gaps(accent_card, accent_layout, "space_md");
  auto* accent_heading = new QLabel(QStringLiteral("Accent Colour"), accent_card);
  accent_heading->setObjectName(QStringLiteral("taskTrayTitle"));
  accent_layout->addWidget(accent_heading);

  auto* swatch_grid = new QGridLayout();
  theme_gaps(accent_card, swatch_grid, "space_sm");
  int swatch_idx = 0;
  for (const auto& preset : rp::dashboard::accent_presets()) {
    auto* btn = new QPushButton(QString::fromLatin1(preset.label), accent_card);
    btn->setObjectName(QStringLiteral("accentSwatch"));
    btn->setIcon(make_color_dot_icon(preset.hex));
    btn->setIconSize(QSize(12, 12));
    btn->setToolTip(QString::fromLatin1(preset.hex));
    btn->setCursor(Qt::PointingHandCursor);
    const std::string hex_str(preset.hex);
    connect(btn, &QPushButton::clicked, this, [this, hex_str] {
      if (syncing_) return;
      options_.accent_override = hex_str;
      commit_change(true);
    });
    swatch_grid->addWidget(btn, swatch_idx / 3, swatch_idx % 3);
    ++swatch_idx;
    accent_buttons_.push_back({hex_str, btn});
  }
  accent_layout->addLayout(swatch_grid);

  auto* custom_row = new QHBoxLayout();
  theme_gaps(accent_card, custom_row, "space_md");
  auto* custom_label = new QLabel(QStringLiteral("Custom Hex:"), accent_card);
  custom_label->setObjectName(QStringLiteral("mutedLabel"));
  custom_hex_input_ = new QLineEdit(accent_card);
  custom_hex_input_->setObjectName(QStringLiteral("accentHexInput"));
  custom_hex_input_->setPlaceholderText(
      QString::fromLatin1(rp::dashboard::palette_for(rp::dashboard::kDefaultThemeId).accent));
  custom_hex_input_->setMaximumWidth(120);
  reset_accent_btn_ = new QPushButton(QStringLiteral("Reset Accent"), accent_card);
  reset_accent_btn_->setObjectName(QStringLiteral("resetAccentBtn"));
  reset_accent_btn_->setProperty("role", QStringLiteral("ghost"));
  accent_status_label_ = new QLabel(accent_card);
  accent_status_label_->setObjectName(QStringLiteral("mutedLabel"));
  accent_status_label_->setWordWrap(true);

  connect(custom_hex_input_, &QLineEdit::editingFinished, this, [this] {
    if (syncing_) return;
    const std::string raw = custom_hex_input_->text().toStdString();
    if (raw.empty()) {
      options_.accent_override.clear();
      commit_change(true);
      return;
    }
    const std::string normalized = rp::dashboard::normalize_hex_color(raw);
    if (!normalized.empty()) {
      options_.accent_override = normalized;
      commit_change(true);
    } else if (accent_status_label_) {
      accent_status_label_->setText(
          QStringLiteral("Enter a 6-digit hex colour (e.g. %1)")
              .arg(QString::fromLatin1(
                  rp::dashboard::palette_for(rp::dashboard::kDefaultThemeId).accent)));
    }
  });
  connect(reset_accent_btn_, &QPushButton::clicked, this, [this] {
    if (syncing_) return;
    options_.accent_override.clear();
    commit_change(true);
  });

  custom_row->addWidget(custom_label);
  custom_row->addWidget(custom_hex_input_);
  custom_row->addWidget(reset_accent_btn_);
  custom_row->addStretch(1);
  accent_layout->addLayout(custom_row);
  accent_layout->addWidget(accent_status_label_);
  root->addWidget(accent_card);

  // ---- 3. UI Density & Font Scale ------------------------------------------
  auto* metrics_card = new QFrame(this);
  metrics_card->setProperty("card", true);
  auto* metrics_layout = new QVBoxLayout(metrics_card);
  theme_gaps(metrics_card, metrics_layout, "space_lg");

  auto* density_heading = new QLabel(QStringLiteral("UI Density"), metrics_card);
  density_heading->setObjectName(QStringLiteral("taskTrayTitle"));
  metrics_layout->addWidget(density_heading);

  auto* density_row = new QHBoxLayout();
  theme_gaps(metrics_card, density_row, "space_sm");

  const rp::dashboard::UiDensity densities[3] = {
      rp::dashboard::UiDensity::Compact,
      rp::dashboard::UiDensity::Comfortable,
      rp::dashboard::UiDensity::Spacious,
  };
  for (rp::dashboard::UiDensity d : densities) {
    const auto m = rp::dashboard::metrics_for_density(d);
    auto* btn =
        new QPushButton(QString::fromStdString(rp::dashboard::density_label(d)), metrics_card);
    btn->setObjectName(QStringLiteral("densityBtn"));
    btn->setToolTip(QStringLiteral("Row %1px · Button %2×%3px · Card %4px")
                        .arg(m.row_height)
                        .arg(m.btn_pad_v)
                        .arg(m.btn_pad_h)
                        .arg(m.card_pad));
    btn->setCursor(Qt::PointingHandCursor);
    connect(btn, &QPushButton::clicked, this, [this, d] {
      if (syncing_) return;
      options_.density = d;
      commit_change(true);
    });
    density_row->addWidget(btn, 1);
    density_buttons_.push_back({d, btn});
  }
  metrics_layout->addLayout(density_row);

  auto* scale_row = new QHBoxLayout();
  theme_gaps(metrics_card, scale_row, "space_lg");
  auto* scale_heading = new QLabel(QStringLiteral("Font Scale"), metrics_card);
  scale_heading->setObjectName(QStringLiteral("taskTrayTitle"));
  font_scale_slider_ = new QSlider(Qt::Horizontal, metrics_card);
  font_scale_slider_->setObjectName(QStringLiteral("fontScaleSlider"));
  font_scale_slider_->setRange(scale_to_slider(rp::dashboard::kThemeMinFontScale),
                               scale_to_slider(rp::dashboard::kThemeMaxFontScale));
  font_scale_slider_->setSingleStep(5);
  font_scale_slider_->setPageStep(10);
  font_scale_value_label_ = new QLabel(QStringLiteral("100%"), metrics_card);
  font_scale_value_label_->setObjectName(QStringLiteral("fontScaleReadout"));
  font_scale_value_label_->setMinimumWidth(48);

  connect(font_scale_slider_, &QSlider::valueChanged, this, [this](int val) {
    if (syncing_) return;
    options_.font_scale = slider_to_scale(val);
    commit_change(true);
  });

  scale_row->addWidget(scale_heading);
  scale_row->addWidget(font_scale_slider_, 1);
  scale_row->addWidget(font_scale_value_label_);
  metrics_layout->addLayout(scale_row);
  root->addWidget(metrics_card);

  // ---- 4. Embedded Live Preview Sandbox ------------------------------------
  preview_card_ = new QFrame(this);
  preview_card_->setObjectName(QStringLiteral("themePreviewSandbox"));
  preview_card_->setProperty("card", true);
  auto* preview_layout = new QVBoxLayout(preview_card_);
  theme_gaps(preview_card_, preview_layout, "space_lg");

  auto* preview_header = new QHBoxLayout();
  auto* preview_title = new QLabel(QStringLiteral("Live Preview Sandbox"), preview_card_);
  preview_title->setObjectName(QStringLiteral("taskTrayTitle"));
  auto* measured_pill = new QLabel(QStringLiteral("MEASURED"), preview_card_);
  measured_pill->setObjectName(QStringLiteral("previewMeasuredPill"));
  measured_pill->setProperty("provenance", QStringLiteral("measured"));
  auto* estimated_pill = new QLabel(QStringLiteral("ESTIMATED"), preview_card_);
  estimated_pill->setObjectName(QStringLiteral("previewEstimatedPill"));
  estimated_pill->setProperty("provenance", QStringLiteral("estimated"));
  preview_header->addWidget(preview_title);
  preview_header->addStretch(1);
  preview_header->addWidget(measured_pill);
  preview_header->addWidget(estimated_pill);
  preview_layout->addLayout(preview_header);

  auto* preview_buttons = new QHBoxLayout();
  theme_gaps(preview_card_, preview_buttons, "space_md");
  auto* primary_btn = new QPushButton(QStringLiteral("Primary"), preview_card_);
  primary_btn->setProperty("role", QStringLiteral("primary"));
  auto* secondary_btn = new QPushButton(QStringLiteral("Secondary"), preview_card_);
  auto* ghost_btn = new QPushButton(QStringLiteral("Ghost"), preview_card_);
  ghost_btn->setProperty("role", QStringLiteral("ghost"));
  auto* danger_btn = new QPushButton(QStringLiteral("Danger"), preview_card_);
  danger_btn->setProperty("role", QStringLiteral("danger"));
  preview_buttons->addWidget(primary_btn);
  preview_buttons->addWidget(secondary_btn);
  preview_buttons->addWidget(ghost_btn);
  preview_buttons->addWidget(danger_btn);
  preview_buttons->addStretch(1);
  preview_layout->addLayout(preview_buttons);

  auto* preview_input = new QLineEdit(preview_card_);
  preview_input->setPlaceholderText(
      QStringLiteral("Sample input — focus to inspect accent ring & density"));
  preview_layout->addWidget(preview_input);
  root->addWidget(preview_card_);

  // ---- 5. Bottom Action Bar ------------------------------------------------
  auto* footer = new QHBoxLayout();
  theme_gaps(this, footer, "space_md");
  auto* reset_all_btn = new QPushButton(QStringLiteral("Reset to Defaults"), this);
  reset_all_btn->setObjectName(QStringLiteral("themeResetDefaultsBtn"));
  reset_all_btn->setProperty("role", QStringLiteral("ghost"));
  auto* reload_btn = new QPushButton(QStringLiteral("Reload"), this);
  reload_btn->setObjectName(QStringLiteral("themeReloadBtn"));
  auto* apply_btn = new QPushButton(QStringLiteral("Apply && Save"), this);
  apply_btn->setObjectName(QStringLiteral("themeApplySaveBtn"));
  apply_btn->setProperty("role", QStringLiteral("primary"));

  connect(reset_all_btn, &QPushButton::clicked, this, &ThemeStudioWidget::reset_to_defaults);
  connect(reload_btn, &QPushButton::clicked, this, &ThemeStudioWidget::reload_from_settings);
  connect(apply_btn, &QPushButton::clicked, this, &ThemeStudioWidget::apply_and_save);

  footer->addWidget(reset_all_btn);
  footer->addStretch(1);
  footer->addWidget(reload_btn);
  footer->addWidget(apply_btn);
  root->addLayout(footer);
  root->addStretch(1);
}

void ThemeStudioWidget::sync_controls_from_options() {
  syncing_ = true;
  for (const auto& entry : theme_cards_) {
    const bool selected = (entry.theme_id == options_.theme_id);
    entry.button->setProperty("selected", selected);
    repolish(entry.button);
  }
  for (const auto& entry : accent_buttons_) {
    const bool selected = (!options_.accent_override.empty() && entry.hex == options_.accent_override);
    entry.button->setProperty("selected", selected);
    repolish(entry.button);
  }
  if (custom_hex_input_) {
    custom_hex_input_->setText(QString::fromStdString(options_.accent_override));
  }
  if (accent_status_label_) {
    if (options_.accent_override.empty()) {
      const auto& pal = rp::dashboard::palette_for(options_.theme_id);
      accent_status_label_->setText(QStringLiteral("Using base theme default (%1)")
                                        .arg(QString::fromLatin1(pal.accent)));
    } else {
      accent_status_label_->setText(QStringLiteral("Override active (%1)")
                                        .arg(QString::fromStdString(options_.accent_override)));
    }
  }
  for (const auto& entry : density_buttons_) {
    const bool selected = (entry.density == options_.density);
    entry.button->setProperty("selected", selected);
    repolish(entry.button);
  }
  const int pct = scale_to_slider(options_.font_scale);
  if (font_scale_slider_) font_scale_slider_->setValue(pct);
  if (font_scale_value_label_) {
    font_scale_value_label_->setText(QStringLiteral("%1%").arg(pct));
  }
  syncing_ = false;
}

void ThemeStudioWidget::update_preview() {
  if (!preview_card_) return;
  preview_card_->setStyleSheet(
      QString::fromStdString(rp::dashboard::stylesheet_for_theme(options_)));
}

void ThemeStudioWidget::commit_change(bool persist) {
  options_ = rp::dashboard::normalize_theme_options(options_);
  sync_controls_from_options();
  update_preview();
  if (persist && !options_source_) save_options(options_, settings_ini_path_);
  emit theme_changed(options_);
}

}  // namespace rp::dashboard::ui
