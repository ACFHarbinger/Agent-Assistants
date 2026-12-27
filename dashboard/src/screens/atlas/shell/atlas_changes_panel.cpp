#include "screens/atlas/common/atlas_style.hpp"
#include "screens/atlas/shell/atlas_changes_panel_detail.hpp"
#include "screens/atlas/common/atlas_today.hpp"

namespace rp::dashboard::atlas_shell {

using namespace detail_atlas_changes_panel;

AtlasChangesPanel::AtlasChangesPanel(QWidget* parent) : QWidget(parent) {
  build_ui();
  restore_persisted_filter();
}

void AtlasChangesPanel::set_api_client(rp::dashboard::ApiClient* api) { api_ = api; }

void AtlasChangesPanel::set_entity_display_resolver(
    std::function<QString(const QString& kind, const QString& id)> resolver) {
  entity_resolver_ = std::move(resolver);
  refresh_entity_chip_row();
}

void AtlasChangesPanel::set_current_selection(const QString& kind,
                                              const QString& id,
                                              const QString& display_label) {
  const QString k = kind.trimmed();
  const QString i = id.trimmed();
  const QString lbl = display_label.trimmed().isEmpty() ? i : display_label.trimmed();
  if (current_selection_kind_ == k && current_selection_id_ == i &&
      current_selection_label_ == lbl) {
    return;
  }
  current_selection_kind_ = k;
  current_selection_id_ = i;
  current_selection_label_ = lbl;
  refresh_entity_chip_row();
}

void AtlasChangesPanel::build_ui() {
  auto* root = new QVBoxLayout(this);
  ui::theme_gaps(this, root, "space_sm", {"0"});

  // Shared ScreenStatusStrip for Loading / Empty / Error / Retry.
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this]() { refresh(); });
  root->addWidget(status_strip_);

  // Filter card: revision/date input + quick presets + feed summary.
  auto* filter_card = new QFrame(this);
  atlas::set_style(filter_card,
      "QFrame { background: @surface_alt; border: 1px solid @border; border-radius: @radius_md; }");
  auto* flay = new QVBoxLayout(filter_card);
  ui::theme_gaps(filter_card, flay, "space_sm", {"space_md", "space_sm"});

  auto* input_row = new QHBoxLayout();
  ui::theme_gaps(filter_card, input_row, "5");
  auto* since_lbl = new QLabel(QStringLiteral("Since:"), filter_card);
  atlas::set_style(since_lbl,
      "QLabel { background: transparent; border: none; color: @text_secondary; font-weight: bold; "
      "font-size: @fs_caption; }");
  input_row->addWidget(since_lbl);

  since_edit_ = new QLineEdit(filter_card);
  since_edit_->setPlaceholderText(QStringLiteral("HEAD~20 or YYYY-MM-DD"));
  since_edit_->setToolTip(QStringLiteral(
      "Enter a git revision (e.g. HEAD~20, commit SHA) or an ISO date (YYYY-MM-DD)"));
  atlas::set_style(since_edit_,
      "QLineEdit { background: @surface_alt; color: @text; border: 1px solid @border; "
      "border-radius: @radius_sm; padding: @space_xxs @space_sm; font-family: monospace; font-size: @fs_caption; }");
  connect(since_edit_, &QLineEdit::returnPressed, this, [this]() { refresh(); });
  input_row->addWidget(since_edit_, 1);

  refresh_btn_ = new QPushButton(QStringLiteral("Go"), filter_card);
  refresh_btn_->setCursor(Qt::PointingHandCursor);
  atlas::set_style(refresh_btn_,
      "QPushButton { background: @button_bg; color: @accent; border: 1px solid @accent; "
      "border-radius: @radius_sm; padding: @space_xxs @space_lg; font-size: @fs_caption; font-weight: bold; }"
      "QPushButton:hover { background: @button_hover; }");
  connect(refresh_btn_, &QPushButton::clicked, this, [this]() { refresh(); });
  input_row->addWidget(refresh_btn_);
  flay->addLayout(input_row);

  auto* preset_row = new QHBoxLayout();
  ui::theme_gaps(filter_card, preset_row, "space_xs");
  auto add_preset = [&](const QString& label, const QString& tip, auto&& value_fn) {
    auto* btn = new QPushButton(label, filter_card);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setToolTip(tip);
    atlas::set_style(btn, preset_btn_style());
    connect(btn, &QPushButton::clicked, this,
            [this, fn = std::forward<decltype(value_fn)>(value_fn)]() {
              set_since_input(fn(), true);
            });
    preset_row->addWidget(btn);
  };
  add_preset(QStringLiteral("HEAD~5"), QStringLiteral("Last 5 commits"),
             []() { return QStringLiteral("HEAD~5"); });
  add_preset(QStringLiteral("HEAD~20"), QStringLiteral("Last 20 commits"),
             []() { return QStringLiteral("HEAD~20"); });
  add_preset(QStringLiteral("HEAD~50"), QStringLiteral("Last 50 commits"),
             []() { return QStringLiteral("HEAD~50"); });
  add_preset(QStringLiteral("Today"), QStringLiteral("Lore commits from today (YYYY-MM-DD)"),
             []() { return atlas::today().toString(Qt::ISODate); });
  add_preset(QStringLiteral("7d"), QStringLiteral("Lore commits in the last 7 days"),
             []() { return atlas::today().addDays(-7).toString(Qt::ISODate); });
  preset_row->addStretch(1);
  flay->addLayout(preset_row);

  // Row 3: File category filter pills (#308).
  auto* file_row = new QHBoxLayout();
  ui::theme_gaps(filter_card, file_row, "space_xs");
  auto make_file_pill = [&](const QString& label, const QString& tip, ChangeFileCategory cat) {
    auto* btn = new QPushButton(label, filter_card);
    btn->setCheckable(true);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setToolTip(tip);
    atlas::set_style(btn, filter_pill_style());
    connect(btn, &QPushButton::clicked, this, [this, cat]() { set_file_category_filter(cat); });
    file_row->addWidget(btn);
    return btn;
  };
  file_all_btn_ = make_file_pill(QStringLiteral("All"),
                                 QStringLiteral("Show commits touching any lore file"),
                                 ChangeFileCategory::All);
  file_bible_btn_ = make_file_pill(QStringLiteral("Lore bible"),
                                   QStringLiteral("Show commits touching docs/design/bibles/*"),
                                   ChangeFileCategory::LoreBible);
  file_briefs_btn_ = make_file_pill(QStringLiteral("Briefs"),
                                    QStringLiteral("Show commits touching docs/design/characters/*"),
                                    ChangeFileCategory::Briefs);
  file_wmap_btn_ = make_file_pill(QStringLiteral("world_map.json"),
                                  QStringLiteral("Show commits touching game/data/world_map/world_map.json"),
                                  ChangeFileCategory::WorldMap);
  file_row->addStretch(1);
  flay->addLayout(file_row);

  // Row 4: Author dropdown + entity-less commit toggle (#308).
  auto* author_row = new QHBoxLayout();
  ui::theme_gaps(filter_card, author_row, "5");
  auto* author_lbl = new QLabel(QStringLiteral("Author:"), filter_card);
  atlas::set_style(author_lbl,
      "QLabel { background: transparent; border: none; color: @text_secondary; font-size: @fs_caption; "
      "font-weight: bold; }");
  author_row->addWidget(author_lbl);

  author_combo_ = new QComboBox(filter_card);
  author_combo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  author_combo_->setMinimumContentsLength(8);
  author_combo_->setToolTip(QStringLiteral("Filter lore commits by git commit author"));
  atlas::set_style(author_combo_,
      "QComboBox { background: @surface_alt; color: @text; border: 1px solid @border; "
      "border-radius: @radius_sm; padding: @space_xxs @space_sm; font-size: @fs_caption; }"
      "QComboBox::drop-down { border: none; width: 18px; }"
      "QComboBox QAbstractItemView { background: @surface_alt; color: @text; "
      "selection-background-color: @surface; selection-color: @accent; }");
  author_combo_->addItem(QStringLiteral("All authors"), QString());
  connect(author_combo_, &QComboBox::currentIndexChanged, this, [this](int idx) {
    if (restoring_ || !author_combo_) return;
    set_author_filter(idx >= 0 ? author_combo_->itemData(idx).toString() : QString());
  });
  author_row->addWidget(author_combo_, 1);

  show_entityless_btn_ = new QPushButton(QStringLiteral("Entity-less"), filter_card);
  show_entityless_btn_->setCheckable(true);
  show_entityless_btn_->setChecked(false);
  show_entityless_btn_->setCursor(Qt::PointingHandCursor);
  show_entityless_btn_->setToolTip(QStringLiteral(
      "Show commits with no touched lore entities (e.g. merge commits). Hidden by default."));
  atlas::set_style(show_entityless_btn_, entityless_toggle_style());
  connect(show_entityless_btn_, &QPushButton::toggled, this, [this](bool checked) {
    if (restoring_) return;
    set_show_entityless(checked);
  });
  author_row->addWidget(show_entityless_btn_);
  flay->addLayout(author_row);

  // Row 5: Entity filter chip (from current Atlas selection) + Clear filters (#308).
  entity_filter_bar_ = new QWidget(filter_card);
  atlas::set_style(entity_filter_bar_, "QWidget { background: transparent; border: none; }");
  auto* ent_row = new QHBoxLayout(entity_filter_bar_);
  ui::theme_gaps(entity_filter_bar_, ent_row, "space_xs", {"0"});

  active_entity_chip_ = new QPushButton(entity_filter_bar_);
  active_entity_chip_->setCursor(Qt::PointingHandCursor);
  active_entity_chip_->setVisible(false);
  connect(active_entity_chip_, &QPushButton::clicked, this,
          &AtlasChangesPanel::clear_entity_filter);
  ent_row->addWidget(active_entity_chip_);

  selection_entity_chip_ = new QPushButton(entity_filter_bar_);
  selection_entity_chip_->setCursor(Qt::PointingHandCursor);
  selection_entity_chip_->setVisible(false);
  connect(selection_entity_chip_, &QPushButton::clicked, this, [this]() {
    if (!current_selection_id_.isEmpty()) {
      set_entity_filter(current_selection_kind_, current_selection_id_);
    }
  });
  ent_row->addWidget(selection_entity_chip_);

  entity_hint_label_ =
      new QLabel(QStringLiteral("Select a pin, building, or character to filter by entity."),
                 entity_filter_bar_);
  entity_hint_label_->setWordWrap(true);
  entity_hint_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  atlas::set_style(entity_hint_label_,
      "QLabel { background: transparent; border: none; color: @muted; font-size: @fs_micro; }");
  ent_row->addWidget(entity_hint_label_, 1);

  ent_row->addStretch(1);

  clear_filters_btn_ = new QPushButton(QStringLiteral("Clear filters"), entity_filter_bar_);
  clear_filters_btn_->setCursor(Qt::PointingHandCursor);
  clear_filters_btn_->setToolTip(
      QStringLiteral("Clear entity, author, file, and entity-less filters"));
  atlas::set_style(clear_filters_btn_,
      "QPushButton { background: @button_bg; color: @text; border: 1px solid @button_border; "
      "border-radius: @radius_md; padding: @space_xxs @space_sm; font-size: @fs_micro; font-weight: bold; }"
      "QPushButton:hover { background: @button_hover; border-color: @accent; }");
  clear_filters_btn_->setVisible(false);
  connect(clear_filters_btn_, &QPushButton::clicked, this,
          &AtlasChangesPanel::clear_all_filters);
  ent_row->addWidget(clear_filters_btn_);
  flay->addWidget(entity_filter_bar_);

  summary_label_ = new QLabel(QStringLiteral("Ready · click Go or a preset to load lore history."),
                              filter_card);
  summary_label_->setWordWrap(true);
  summary_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  atlas::set_style(summary_label_,
      "QLabel { background: transparent; border: none; color: @muted; font-size: @fs_caption; }");
  flay->addWidget(summary_label_);

  // Active single-commit highlight indicator bar (#303).
  selected_commit_bar_ = new QWidget(filter_card);
  atlas::set_style(selected_commit_bar_,
      "QWidget { background: @surface; border: 1px solid @accent; border-radius: @radius_sm; }");
  auto* sel_row = new QHBoxLayout(selected_commit_bar_);
  ui::theme_gaps(selected_commit_bar_, sel_row, "space_sm", {"space_sm", "space_xs"});
  selected_commit_label_ = new QLabel(selected_commit_bar_);
  selected_commit_label_->setWordWrap(true);
  selected_commit_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  atlas::set_style(selected_commit_label_,
      "QLabel { background: transparent; border: none; color: @ok; font-size: @fs_caption; "
      "font-weight: bold; }");
  sel_row->addWidget(selected_commit_label_, 1);
  clear_commit_btn_ = new QPushButton(QStringLiteral("All commits"), selected_commit_bar_);
  clear_commit_btn_->setCursor(Qt::PointingHandCursor);
  clear_commit_btn_->setToolTip(
      QStringLiteral("Clear single-commit map filter and highlight all commits since ref"));
  atlas::set_style(clear_commit_btn_,
      "QPushButton { background: @button_bg; color: @text; border: 1px solid @accent; "
      "border-radius: @radius_sm; padding: @space_xxs @space_sm; font-size: @fs_micro; font-weight: bold; }"
      "QPushButton:hover { background: @button_hover; }");
  connect(clear_commit_btn_, &QPushButton::clicked, this,
          &AtlasChangesPanel::clear_selected_commit);
  sel_row->addWidget(clear_commit_btn_);
  selected_commit_bar_->setVisible(false);
  flay->addWidget(selected_commit_bar_);

  root->addWidget(filter_card);

  // Scrollable list of commit cards (never clips horizontally).
  scroll_area_ = new QScrollArea(this);
  scroll_area_->setWidgetResizable(true);
  scroll_area_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  atlas::set_style(scroll_area_,
      "QScrollArea { background: transparent; border: none; }");

  cards_host_ = new QWidget(scroll_area_);
  cards_host_->setMinimumWidth(0);
  cards_layout_ = new QVBoxLayout(cards_host_);
  ui::theme_gaps(cards_host_, cards_layout_, "space_md", {"0", "0", "space_xs", "space_md"});
  cards_layout_->addStretch(1);
  scroll_area_->setWidget(cards_host_);
  root->addWidget(scroll_area_, 1);
}

void AtlasChangesPanel::restore_persisted_filter() {
  restoring_ = true;
  const QString saved = rp::dashboard::common::LayoutStore::load_filter_string(
      kScreenId, kSinceFilterKey, QString::fromLatin1(kDefaultSince));
  if (since_edit_) {
    QSignalBlocker b(since_edit_);
    since_edit_->setText(saved.trimmed().isEmpty() ? QString::fromLatin1(kDefaultSince) : saved);
  }
  filter_opts_.show_entityless =
      rp::dashboard::common::LayoutStore::load_filter_bool(kScreenId, kShowEntitylessKey, false);
  filter_opts_.entity_id = rp::dashboard::common::LayoutStore::load_filter_string(
                               kScreenId, kEntityIdKey, QString())
                               .trimmed()
                               .toStdString();
  filter_opts_.entity_kind = rp::dashboard::common::LayoutStore::load_filter_string(
                                 kScreenId, kEntityKindKey, QString())
                                 .trimmed()
                                 .toStdString();
  filter_opts_.author = rp::dashboard::common::LayoutStore::load_filter_string(
                            kScreenId, kAuthorKey, QString())
                            .trimmed()
                            .toStdString();
  filter_opts_.file_category = parse_change_file_category(
      rp::dashboard::common::LayoutStore::load_filter_string(kScreenId, kFileCategoryKey,
                                                             QStringLiteral("all"))
          .toStdString());
  refresh_filter_controls();
  refresh_author_combo();
  refresh_entity_chip_row();
  restoring_ = false;
}

void AtlasChangesPanel::save_persisted_filters() {
  if (restoring_) return;
  rp::dashboard::common::LayoutStore::save_filter_bool(
      kScreenId, kShowEntitylessKey, filter_opts_.show_entityless);
  rp::dashboard::common::LayoutStore::save_filter_string(
      kScreenId, kEntityIdKey, QString::fromStdString(filter_opts_.entity_id));
  rp::dashboard::common::LayoutStore::save_filter_string(
      kScreenId, kEntityKindKey, QString::fromStdString(filter_opts_.entity_kind));
  rp::dashboard::common::LayoutStore::save_filter_string(
      kScreenId, kAuthorKey, QString::fromStdString(filter_opts_.author));
  rp::dashboard::common::LayoutStore::save_filter_string(
      kScreenId, kFileCategoryKey,
      QString::fromStdString(change_file_category_id(filter_opts_.file_category)));
}

void AtlasChangesPanel::set_since_input(const QString& value, bool trigger_fetch) {
  const QString cleaned = value.trimmed().isEmpty() ? QString::fromLatin1(kDefaultSince) : value.trimmed();
  if (since_edit_) {
    QSignalBlocker b(since_edit_);
    since_edit_->setText(cleaned);
  }
  if (!restoring_) {
    rp::dashboard::common::LayoutStore::save_filter_string(kScreenId, kSinceFilterKey, cleaned);
  }
  if (trigger_fetch) refresh();
}

QString AtlasChangesPanel::since_input() const {
  return since_edit_ ? since_edit_->text().trimmed() : QString::fromLatin1(kDefaultSince);
}

void AtlasChangesPanel::set_show_entityless(bool show) {
  if (filter_opts_.show_entityless == show) {
    refresh_filter_controls();
    return;
  }
  filter_opts_.show_entityless = show;
  save_persisted_filters();
  apply_filters_and_rebuild();
}

void AtlasChangesPanel::set_entity_filter(const QString& kind, const QString& id) {
  const std::string new_id = id.trimmed().toStdString();
  const std::string new_kind = new_id.empty() ? std::string() : kind.trimmed().toStdString();
  if (filter_opts_.entity_id == new_id && filter_opts_.entity_kind == new_kind) {
    refresh_entity_chip_row();
    return;
  }
  filter_opts_.entity_id = new_id;
  filter_opts_.entity_kind = new_kind;
  save_persisted_filters();
  apply_filters_and_rebuild();
}

void AtlasChangesPanel::clear_entity_filter() { set_entity_filter(QString(), QString()); }

void AtlasChangesPanel::set_author_filter(const QString& author) {
  const std::string cleaned = author.trimmed().toStdString();
  if (filter_opts_.author == cleaned) {
    refresh_author_combo();
    return;
  }
  filter_opts_.author = cleaned;
  save_persisted_filters();
  apply_filters_and_rebuild();
}

void AtlasChangesPanel::set_file_category_filter(ChangeFileCategory category) {
  if (filter_opts_.file_category == category) {
    refresh_filter_controls();
    return;
  }
  filter_opts_.file_category = category;
  save_persisted_filters();
  apply_filters_and_rebuild();
}

void AtlasChangesPanel::clear_all_filters() {
  filter_opts_ = ChangesFilterOptions{};
  save_persisted_filters();
  apply_filters_and_rebuild();
}

void AtlasChangesPanel::reset_layout() {
  restoring_ = true;
  if (since_edit_) {
    QSignalBlocker b(since_edit_);
    since_edit_->setText(QString::fromLatin1(kDefaultSince));
  }
  filter_opts_ = ChangesFilterOptions{};
  restoring_ = false;
  rp::dashboard::common::LayoutStore::save_filter_string(kScreenId, kSinceFilterKey,
                                                         QString::fromLatin1(kDefaultSince));
  save_persisted_filters();
  selected_commit_sha_.clear();
  update_selected_commit_banner();
  apply_filters_and_rebuild();
}

}  // namespace rp::dashboard::atlas_shell
