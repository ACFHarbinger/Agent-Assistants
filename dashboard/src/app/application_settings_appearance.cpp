// Application Settings: the Appearance and Themes page (theme, accent, text size, the 20
// overridable colours with contrast badges, font, density, corners, background image and a
// preview card). Every control edits the draft; the main window previews it live.

#include <QCheckBox>
#include <QColor>
#include <QColorDialog>
#include <QComboBox>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStyle>
#include <QTabBar>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <memory>

#include "app/application_settings_dialog.hpp"
#include "app/main_window.hpp"
#include "core/status_bar_model.hpp"
#include "core/theme_settings.hpp"

namespace rp::dashboard {

namespace {

QLabel* muted(const QString& text) {
  auto* label = new QLabel(text);
  label->setObjectName("mutedLabel");
  label->setWordWrap(true);
  return label;
}

// The template name resolved_palette uses for a colour token.
std::string palette_name(const std::string& token) {
  if (token == "window_bg") return "bg";
  if (token == "sidebar_bg") return "bg_sidebar";
  if (token == "text_muted") return "muted";
  return token;
}

void paint_swatch(QPushButton* swatch, const std::string& hex) {
  swatch->setStyleSheet(QStringLiteral("QPushButton { background: %1; border: 1px solid #777; "
                                       "min-width: 28px; max-width: 28px; min-height: 20px; }")
                            .arg(QString::fromStdString(hex)));
}

}  // namespace

void ApplicationSettingsDialog::build_appearance_page() {
  auto* page = add_page(kAppearancePage, tr("Appearance and Themes"));
  // Every appearance key belongs to this page (Reset this page restores all of them).
  for (const auto& key : appearance_keys()) add_page_key(kAppearancePage, key);

  // Edits one field of the draft options and stages every appearance row from the result, so
  // the rows always hold canonical text.
  auto stage = [this](const std::function<void(ThemeOptions&)>& edit) {
    ThemeOptions options = draft_theme_options();
    edit(options);
    for (const auto& [key, value] : theme_option_values(options)) draft_[key] = value;
    after_draft_change("ui.theme");
  };

  // ---- Theme, accent, text ----------------------------------------------------------------
  auto* style = new QGroupBox(tr("Dashboard appearance"));
  auto* form = new QFormLayout(style);
  std::vector<std::pair<QString, QString>> themes;
  for (const auto theme : known_theme_ids()) {
    themes.emplace_back(QString::fromLatin1(palette_for(theme).label), QString::fromUtf8(theme.data(), static_cast<int>(theme.size())));
  }
  form->addRow(tr("Theme"), bound_combo("ui.theme", themes));

  auto* scale = new QSpinBox;
  scale->setObjectName("ui.font_scale");
  scale->setRange(static_cast<int>(std::lround(kMinFontScale * 100)),
                  static_cast<int>(std::lround(kMaxFontScale * 100)));
  scale->setSuffix("%");
  connect(scale, &QSpinBox::valueChanged, this, [this, stage](int value) {
    if (!refreshing_) stage([value](ThemeOptions& o) { o.font_scale = value / 100.0; });
  });
  bind("ui.font_scale", [this, scale] {
    const QSignalBlocker block(scale);
    scale->setValue(static_cast<int>(std::lround(draft_theme_options().font_scale * 100)));
  });
  form->addRow(tr("Text size"), scale);

  auto* accent_row = new QHBoxLayout;
  auto* presets = new QComboBox;
  presets->setObjectName("accentPresets");
  presets->addItem(tr("Theme accent"), QString());
  for (const auto& preset : accent_presets()) {
    presets->addItem(QString::fromLatin1(preset.label), QString::fromLatin1(preset.hex));
  }
  presets->addItem(tr("Custom"), QStringLiteral("custom"));
  auto* accent_hex = bound_line("ui.accent", tr("#rrggbb"));
  accent_hex->setMaximumWidth(110);
  auto* accent_reset = new QPushButton(tr("Reset"));
  accent_reset->setObjectName("accentReset");
  accent_reset->setAutoDefault(false);
  accent_row->addWidget(presets, 1);
  accent_row->addWidget(accent_hex);
  accent_row->addWidget(accent_reset);
  form->addRow(tr("Accent"), accent_row);
  connect(presets, &QComboBox::currentIndexChanged, this, [this, presets](int) {
    if (refreshing_) return;
    const QString hex = presets->currentData().toString();
    if (hex != QLatin1String("custom")) set_draft("ui.accent", hex.toStdString());
  });
  connect(accent_reset, &QPushButton::clicked, this, [this] { set_draft("ui.accent", ""); });
  bind("", [this, presets] {
    const QSignalBlocker block(presets);
    const int index = presets->findData(QString::fromStdString(draft("ui.accent")));
    presets->setCurrentIndex(index >= 0 ? index : presets->count() - 1);
  });

  form->addRow(tr("Density"), bound_combo("ui.density", {{tr("Comfortable"), "comfortable"},
                                                        {tr("Compact"), "compact"},
                                                        {tr("Spacious"), "spacious"}}));
  std::vector<std::pair<QString, QString>> radii;
  for (const int radius : kCornerRadiusChoices) {
    radii.emplace_back(radius < 0 ? tr("Follow density") : tr("%1 px").arg(radius),
                       QString::number(radius));
  }
  form->addRow(tr("Corner radius"), bound_combo("ui.corner_radius", radii));

  std::vector<std::pair<QString, QString>> families = {{tr("System font"), QString()}};
  for (const QString& family : QFontDatabase::families()) {
    if (is_valid_font_family(family.toStdString())) families.emplace_back(family, family);
  }
  auto* font = bound_combo("ui.font_family", families);
  font->setMaxVisibleItems(20);
  form->addRow(tr("Font"), font);
  form->addRow(muted(tr("The font applies to the whole window; code and log views keep their "
                        "fixed-width font.")));
  page->addWidget(style);

  // ---- Colours ------------------------------------------------------------------------------
  auto* colours = new QGroupBox(tr("Colours"));
  auto* colour_box = new QVBoxLayout(colours);
  auto* colour_head = new QHBoxLayout;
  auto* colour_theme = new QComboBox;
  colour_theme->setObjectName("colourTheme");
  for (const auto& [label, id] : themes) colour_theme->addItem(label, id);
  auto* reset_all = new QPushButton(tr("Reset all colours"));
  reset_all->setObjectName("colourResetAll");
  reset_all->setAutoDefault(false);
  colour_head->addWidget(new QLabel(tr("Colours for")));
  colour_head->addWidget(colour_theme, 1);
  colour_head->addWidget(reset_all);
  colour_box->addLayout(colour_head);
  colour_box->addWidget(muted(
      tr("Status, warning, error, disabled and provenance tones are fixed so a warning always "
         "reads as one. Some painted views (charts, graphs) keep their own colours.")));
  auto* grid = new QGridLayout;
  grid->setColumnStretch(0, 1);
  colour_box->addLayout(grid);
  // The theme whose colours the rows edit: the chosen one, unless picked here.
  auto edited_theme = [colour_theme] { return colour_theme->currentData().toString().toStdString(); };
  int row = 0;
  for (const auto& token : color_tokens()) {
    const std::string id = token.id;
    auto* label = new QLabel(tr(token.label));
    auto* swatch = new QPushButton;
    swatch->setObjectName(QStringLiteral("colourSwatch_%1").arg(token.id));
    swatch->setAutoDefault(false);
    swatch->setToolTip(tr("Pick a colour"));
    auto* hex = new QLineEdit;
    hex->setObjectName(QStringLiteral("colourHex_%1").arg(token.id));
    hex->setMaximumWidth(100);
    auto* badge = new QLabel;
    badge->setObjectName(QStringLiteral("colourContrast_%1").arg(token.id));
    badge->setMinimumWidth(90);
    auto* reset = new QPushButton(tr("Reset"));
    reset->setObjectName(QStringLiteral("colourReset_%1").arg(token.id));
    reset->setAutoDefault(false);
    grid->addWidget(label, row, 0);
    grid->addWidget(swatch, row, 1);
    grid->addWidget(hex, row, 2);
    grid->addWidget(badge, row, 3);
    grid->addWidget(reset, row, 4);
    ++row;
    auto key = [edited_theme, id] { return color_preference_key(edited_theme(), id); };
    connect(hex, &QLineEdit::textEdited, this, [this, key](const QString& text) {
      const std::string value = text.trimmed().toStdString();
      if (value.empty() || is_valid_hex_color(value)) set_draft(key(), normalize_hex_color(value));
    });
    connect(reset, &QPushButton::clicked, this, [this, key] { set_draft(key(), ""); });
    connect(swatch, &QPushButton::clicked, this, [this, key, hex, id, edited_theme] {
      ThemeOptions options = draft_theme_options();
      options.theme_id = edited_theme();
      const QColor start(QString::fromStdString(resolved_palette(options)[palette_name(id)]));
      const QColor picked = QColorDialog::getColor(start, this, tr("Choose a colour"));
      if (picked.isValid()) set_draft(key(), picked.name().toStdString());
      hex->setFocus();
    });
    on_changed([this, key, hex, swatch, badge, reset, id, edited_theme] {
      ThemeOptions options = draft_theme_options();
      options.theme_id = edited_theme();
      const std::string chosen = draft(key());
      const std::string shown = resolved_palette(options)[palette_name(id)];
      if (!hex->hasFocus() || chosen == hex->text().toStdString()) {
        const QSignalBlocker block(hex);
        hex->setText(QString::fromStdString(chosen));
      }
      hex->setPlaceholderText(QString::fromStdString(shown));
      paint_swatch(swatch, shown);
      reset->setEnabled(!chosen.empty());
      // The weakest readable pair this colour takes part in.
      double worst = 0;
      for (const auto& check : contrast_checks(options)) {
        if (check.foreground != id && check.background != id) continue;
        if (worst == 0 || check.ratio < worst) worst = check.ratio;
      }
      if (worst == 0) {
        badge->clear();
        badge->setToolTip({});
      } else {
        const QString tone = worst < kContrastFloor ? tr("too low") : worst < kContrastWarn ? tr("low") : tr("ok");
        badge->setText(QStringLiteral("%1:1 %2").arg(worst, 0, 'f', 1).arg(tone));
        badge->setProperty("pillTone", worst < kContrastFloor ? "error" : worst < kContrastWarn ? "warn" : "ok");
        badge->style()->unpolish(badge);
        badge->style()->polish(badge);
        badge->setToolTip(tr("Contrast of the text pairs that use this colour (4.5:1 reads well; "
                             "under 3:1 is refused)."));
      }
    });
  }
  connect(colour_theme, &QComboBox::currentIndexChanged, this, [this] { refresh_controls(); });
  connect(reset_all, &QPushButton::clicked, this, [this, edited_theme] {
    if (!confirm(tr("Reset every colour for this theme?"))) return;
    for (const auto& token : color_tokens()) draft_[color_preference_key(edited_theme(), token.id)] = "";
    after_draft_change("ui.theme");
  });
  // The rows follow the chosen theme; picking another one here edits that theme instead.
  on_changed([this, colour_theme, followed = std::make_shared<std::string>()] {
    if (*followed == draft("ui.theme")) return;
    *followed = draft("ui.theme");
    const int index = colour_theme->findData(QString::fromStdString(*followed));
    if (index >= 0 && index != colour_theme->currentIndex()) {
      const QSignalBlocker block(colour_theme);
      colour_theme->setCurrentIndex(index);
      refresh_controls();
    }
  });
  page->addWidget(colours);

  // ---- Background image -------------------------------------------------------------------
  auto* background = new QGroupBox(tr("Background image"));
  auto* bg_form = new QFormLayout(background);
  bg_form->addRow(bound_check("ui.background.enabled", tr("Show a background image")));
  bg_form->addRow(bound_check("ui.background.per_theme", tr("Use a different image for each theme")));
  auto* layer_note = muted({});
  bg_form->addRow(layer_note);
  // The layer the rows below edit: the global one, or the chosen theme's.
  auto layer_key = [this](const char* field) {
    const bool per_theme = draft("ui.background.per_theme") == "true";
    return background_preference_key(per_theme ? draft("ui.theme") : std::string(), field);
  };
  auto* path_row = new QHBoxLayout;
  auto* path = new QLineEdit;
  path->setObjectName("backgroundPath");
  path->setPlaceholderText(tr("No image"));
  auto* browse = new QPushButton(tr("Browse…"));
  browse->setObjectName("backgroundBrowse");
  browse->setAutoDefault(false);
  auto* clear = new QPushButton(tr("Clear"));
  clear->setObjectName("backgroundClear");
  clear->setAutoDefault(false);
  path_row->addWidget(path, 1);
  path_row->addWidget(browse);
  path_row->addWidget(clear);
  bg_form->addRow(tr("Image"), path_row);
  auto* file_state = muted({});
  file_state->setObjectName("backgroundFileState");
  bg_form->addRow(file_state);
  auto* fit = new QComboBox;
  fit->setObjectName("backgroundFit");
  for (const auto& [label, id] : std::vector<std::pair<QString, const char*>>{
           {tr("Fill (crop to cover)"), "fill"}, {tr("Fit (letterbox)"), "fit"},
           {tr("Stretch"), "stretch"}, {tr("Tile"), "tile"}, {tr("Centre"), "center"}}) {
    fit->addItem(label, QString::fromLatin1(id));
  }
  bg_form->addRow(tr("Fit"), fit);
  auto* opacity = new QSpinBox;
  opacity->setObjectName("backgroundOpacity");
  opacity->setRange(10, 100);
  opacity->setSuffix("%");
  bg_form->addRow(tr("Image opacity"), opacity);
  auto* dim = new QSpinBox;
  dim->setObjectName("backgroundDim");
  dim->setRange(0, 90);
  dim->setSuffix("%");
  bg_form->addRow(tr("Dim the image"), dim);
  bg_form->addRow(tr("Card and panel opacity"),
                  bound_spin("ui.background.surface_opacity", 60, 100, "%"));
  bg_form->addRow(muted(tr("Text sits on cards over the image. Keep the dimming at 30% or more, "
                           "or the card opacity high, so it stays readable.")));
  connect(path, &QLineEdit::textEdited, this, [this, layer_key](const QString& text) {
    set_draft(layer_key("path"), text.trimmed().toStdString());
  });
  connect(browse, &QPushButton::clicked, this, [this, layer_key] {
    const QString file = pick_file(false, tr("Choose a background image"));
    if (!file.isEmpty()) set_draft(layer_key("path"), QFileInfo(file).absoluteFilePath().toStdString());
  });
  connect(clear, &QPushButton::clicked, this, [this, layer_key] { set_draft(layer_key("path"), ""); });
  connect(fit, &QComboBox::currentIndexChanged, this, [this, fit, layer_key](int) {
    if (!refreshing_) set_draft(layer_key("fit"), fit->currentData().toString().toStdString());
  });
  connect(opacity, &QSpinBox::valueChanged, this, [this, layer_key](int value) {
    if (!refreshing_) set_draft(layer_key("opacity"), std::to_string(value));
  });
  connect(dim, &QSpinBox::valueChanged, this, [this, layer_key](int value) {
    if (!refreshing_) set_draft(layer_key("dim"), std::to_string(value));
  });
  on_changed([this, layer_key, path, fit, opacity, dim, file_state, layer_note] {
    const bool per_theme = draft("ui.background.per_theme") == "true";
    layer_note->setText(per_theme ? tr("Editing the image for the %1 theme.")
                                        .arg(QString::fromLatin1(palette_for(draft("ui.theme")).label))
                                  : tr("Editing the image every theme uses."));
    const QString file = QString::fromStdString(draft(layer_key("path")));
    if (path->text().trimmed() != file) {
      const QSignalBlocker block(path);
      path->setText(file);
    }
    {
      const QSignalBlocker block(fit);
      fit->setCurrentIndex(std::max(0, fit->findData(QString::fromStdString(draft(layer_key("fit"))))));
    }
    {
      const QSignalBlocker block(opacity);
      opacity->setValue(QString::fromStdString(draft(layer_key("opacity"))).toInt());
    }
    {
      const QSignalBlocker block(dim);
      dim->setValue(QString::fromStdString(draft(layer_key("dim"))).toInt());
    }
    if (file.isEmpty()) {
      file_state->setText(tr("No image chosen."));
    } else if (!is_valid_background_path(file.toStdString())) {
      file_state->setText(tr("Use a full path to an image file."));
    } else if (!QImageReader(file).canRead()) {
      file_state->setText(tr("This file cannot be read as an image; the window will use its plain "
                             "colour."));
    } else {
      const QSize size = QImageReader(file).size();
      file_state->setText(tr("%1 × %2 image. The file is not copied; keep it where it is.")
                              .arg(size.width())
                              .arg(size.height()));
    }
  });
  page->addWidget(background);

  // ---- Preview ------------------------------------------------------------------------------
  auto* preview_box = new QGroupBox(tr("Preview"));
  auto* preview_layout = new QVBoxLayout(preview_box);
  auto* card = new QFrame;
  card->setObjectName("settingsPreviewCard");
  auto* card_layout = new QVBoxLayout(card);
  auto* title = new QLabel(tr("Sample card"));
  title->setObjectName("statValue");
  auto* body = new QLabel(tr("Body text on a card. Muted text sits below."));
  auto* note = new QLabel(tr("Muted caption"));
  note->setObjectName("mutedLabel");
  auto* input = new QLineEdit(tr("Input field"));
  // Every button state. Hover, pressed and focus cannot be held on a still widget, so those
  // samples wear the state's colours from the resolved palette (see the style below).
  auto* buttons = new QHBoxLayout;
  auto sample = [buttons](const QString& text, const char* object, const char* role = nullptr) {
    auto* button = new QPushButton(text);
    button->setObjectName(object);
    button->setAutoDefault(false);
    button->setFocusPolicy(Qt::NoFocus);
    if (role) button->setProperty("role", role);
    buttons->addWidget(button);
    return button;
  };
  sample(tr("Primary"), "settingsPreviewPrimary", "primary");
  sample(tr("Secondary"), "settingsPreviewSecondary");
  sample(tr("Hover"), "settingsPreviewHover");
  sample(tr("Pressed"), "settingsPreviewPressed");
  sample(tr("Focus"), "settingsPreviewFocus");
  sample(tr("Ghost"), "settingsPreviewGhost", "ghost");
  sample(tr("Disabled"), "settingsPreviewDisabled")->setEnabled(false);
  buttons->addStretch();
  auto* controls = new QHBoxLayout;
  auto* check = new QCheckBox(tr("Checked option"));
  check->setChecked(true);
  auto* pill = new QLabel(tr("Status pill"));
  pill->setObjectName("statusPill");
  pill->setProperty("pillTone", "info");
  controls->addWidget(check);
  controls->addWidget(pill);
  controls->addStretch();
  auto* tabs = new QTabBar;
  tabs->setObjectName("settingsPreviewTabs");
  tabs->addTab(tr("Selected tab"));
  tabs->addTab(tr("Tab"));
  tabs->addTab(tr("Tab"));
  tabs->setExpanding(false);
  auto* list = new QListWidget;
  list->setObjectName("settingsPreviewList");
  list->addItems({tr("Selected row"), tr("Row"), tr("Row")});
  list->setCurrentRow(0);
  // Room for the three rows at any density (rows are at least @row_height tall).
  list->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  list->setFixedHeight(3 * std::max(40, list->fontMetrics().height() + 18) + 12);
  card_layout->addWidget(title);
  card_layout->addWidget(body);
  card_layout->addWidget(note);
  card_layout->addWidget(input);
  card_layout->addLayout(buttons);
  card_layout->addLayout(controls);
  card_layout->addWidget(tabs);
  card_layout->addWidget(list);
  preview_layout->addWidget(card);
  preview_layout->addWidget(muted(tr("Status pills, warnings and chips keep their own colours; "
                                     "they cannot be overridden.")));
  on_changed([this, card] {
    ThemeOptions options = draft_theme_options();
    options.background.enabled = false;  // the card shows the colours, not the image
    const auto colors = resolved_palette(options);
    auto color = [&colors](const char* token) {
      const auto it = colors.find(token);
      return QString::fromStdString(it == colors.end() ? std::string() : it->second);
    };
    const QString states =
        QStringLiteral(
            "QPushButton#settingsPreviewHover { background: %1; border: 1px solid %2; }"
            "QPushButton#settingsPreviewPressed { background: %3; }"
            "QPushButton#settingsPreviewFocus { border: 2px solid %4; }")
            .arg(color("button_hover"), color("accent"), color("button_pressed"), color("focus_ring"));
    card->setStyleSheet(QString::fromStdString(stylesheet_for_theme(options)) + states);
  });
  page->addWidget(preview_box);
  page->addStretch();
}

}  // namespace rp::dashboard
