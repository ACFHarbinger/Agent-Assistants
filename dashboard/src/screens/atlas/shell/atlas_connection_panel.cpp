#include "screens/atlas/common/atlas_style.hpp"
#include "screens/atlas/shell/atlas_connection_panel_detail.hpp"

namespace rp::dashboard::atlas_shell {

using namespace detail_atlas_connection_panel;

AtlasConnectionPanel::AtlasConnectionPanel(QWidget* parent) : QFrame(parent) {
  setObjectName(QStringLiteral("atlasConnectionPanel"));
  setFrameShape(QFrame::StyledPanel);
  setMinimumWidth(0);
  setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  atlas::set_style(this, QStringLiteral(
      "QFrame#atlasConnectionPanel { background: @surface; border: 1px solid @border; "
      "border-radius: @radius_md; }"));

  auto* root = new QVBoxLayout(this);
  ui::theme_gaps(this, root, "space_sm", {"space_lg"});

  // Header row: title + <=3 hops pill + Clear.
  auto* hdr = new QHBoxLayout();
  ui::theme_gaps(this, hdr, "space_sm");
  auto* title = new QLabel(QStringLiteral("How are they connected?"), this);
  atlas::set_style(title, QStringLiteral(
      "QLabel { background: transparent; border: none; color: @accent; font-weight: bold; "
      "font-size: @fs_body; }"));
  hdr->addWidget(title);

  auto* hop_chip = new QLabel(QStringLiteral("≤ 3 hops"), this);
  atlas::set_style(hop_chip, QStringLiteral(
      "QLabel { background: @surface; color: @text_secondary; border: 1px solid @border; "
      "border-radius: @radius_md; padding: @space_xxs @space_sm; font-size: @fs_micro; }"));
  hdr->addWidget(hop_chip);
  hdr->addStretch(1);

  clear_btn_ = new QPushButton(QStringLiteral("Clear"), this);
  clear_btn_->setObjectName(QStringLiteral("atlasConnectClearBtn"));
  clear_btn_->setMinimumHeight(22);
  clear_btn_->setEnabled(false);
  atlas::set_style(clear_btn_, QStringLiteral(
      "QPushButton { background: @button_bg; color: @text_secondary; border: 1px solid @button_border; "
      "border-radius: @radius_xs; padding: 0 @space_md; font-size: @fs_caption; }"
      "QPushButton:hover { border-color: @accent; color: @text; }"
      "QPushButton:disabled { color: @disabled_text; border-color: @button_border; }"));
  connect(clear_btn_, &QPushButton::clicked, this, &AtlasConnectionPanel::clear_connection);
  hdr->addWidget(clear_btn_);
  root->addLayout(hdr);

  // Endpoint A row.
  auto* row_a = new QHBoxLayout();
  ui::theme_gaps(this, row_a, "space_sm");
  auto* badge_a = new QLabel(QStringLiteral("A"), this);
  badge_a->setAlignment(Qt::AlignCenter);
  badge_a->setMinimumSize(20, 20);
  atlas::set_style(badge_a, QStringLiteral(
      "QLabel { background: @accent; color: @accent_text; border-radius: @radius_xs; "
      "font-weight: bold; font-size: @fs_caption; }"));
  row_a->addWidget(badge_a);

  from_combo_ = new QComboBox(this);
  from_combo_->setObjectName(QStringLiteral("atlasConnectFromCombo"));
  atlas::set_style(from_combo_, combo_style());
  from_combo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  from_combo_->setMinimumContentsLength(6);
  from_combo_->setMinimumWidth(0);
  from_combo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  row_a->addWidget(from_combo_, 1);

  swap_btn_ = new QPushButton(QStringLiteral("⇄"), this);
  swap_btn_->setObjectName(QStringLiteral("atlasConnectSwapBtn"));
  swap_btn_->setToolTip(QStringLiteral("Swap A and B"));
  swap_btn_->setMinimumSize(28, 24);
  atlas::set_style(swap_btn_, QStringLiteral(
      "QPushButton { background: @button_bg; color: @text; border: 1px solid @button_border; "
      "border-radius: @radius_sm; font-weight: bold; }"
      "QPushButton:hover { border-color: @accent; color: @accent; }"));
  connect(swap_btn_, &QPushButton::clicked, this, &AtlasConnectionPanel::swap_endpoints);
  row_a->addWidget(swap_btn_);
  root->addLayout(row_a);

  // Endpoint B row.
  auto* row_b = new QHBoxLayout();
  ui::theme_gaps(this, row_b, "space_sm");
  auto* badge_b = new QLabel(QStringLiteral("B"), this);
  badge_b->setAlignment(Qt::AlignCenter);
  badge_b->setMinimumSize(20, 20);
  atlas::set_style(badge_b, QStringLiteral(
      "QLabel { background: @accent; color: @accent_text; border-radius: @radius_xs; "
      "font-weight: bold; font-size: @fs_caption; }"));
  row_b->addWidget(badge_b);

  to_combo_ = new QComboBox(this);
  to_combo_->setObjectName(QStringLiteral("atlasConnectToCombo"));
  atlas::set_style(to_combo_, combo_style());
  to_combo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  to_combo_->setMinimumContentsLength(6);
  to_combo_->setMinimumWidth(0);
  to_combo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  row_b->addWidget(to_combo_, 1);
  root->addLayout(row_b);

  // Controls row: Decided only + quick-fill Sel→A / Sel→B.
  auto* ctrl_row = new QHBoxLayout();
  ui::theme_gaps(this, ctrl_row, "space_sm");
  decided_only_check_ = new QCheckBox(QStringLiteral("Decided only"), this);
  decided_only_check_->setObjectName(QStringLiteral("atlasConnectDecidedOnlyCheck"));
  decided_only_check_->setToolTip(QStringLiteral("Avoid inferred and open (dashed) §7 edges"));
  atlas::set_style(decided_only_check_, QStringLiteral(
      "QCheckBox { color: @text; background: transparent; spacing: 6px; font-size: @fs_caption; }"));
  ctrl_row->addWidget(decided_only_check_);
  ctrl_row->addStretch(1);

  set_a_btn_ = new QPushButton(QStringLiteral("Sel→A"), this);
  set_a_btn_->setObjectName(QStringLiteral("atlasConnectSetABtn"));
  set_a_btn_->setToolTip(QStringLiteral("Use currently selected entity as A"));
  set_a_btn_->setMinimumHeight(22);
  atlas::set_style(set_a_btn_, QStringLiteral(
      "QPushButton { background: @button_bg; color: @text_secondary; border: 1px solid @button_border; "
      "border-radius: @radius_xs; padding: 0 @space_sm; font-size: @fs_micro; }"
      "QPushButton:hover { border-color: @accent; color: @accent; }"
      "QPushButton:disabled { color: @disabled_text; border-color: @button_border; }"));
  connect(set_a_btn_, &QPushButton::clicked, this, [this]() {
    if (selected_entity_hint_.isEmpty()) return;
    select_combo_by_id(from_combo_, selected_entity_hint_);
  });
  ctrl_row->addWidget(set_a_btn_);

  set_b_btn_ = new QPushButton(QStringLiteral("Sel→B"), this);
  set_b_btn_->setObjectName(QStringLiteral("atlasConnectSetBBtn"));
  set_b_btn_->setToolTip(QStringLiteral("Use currently selected entity as B"));
  set_b_btn_->setMinimumHeight(22);
  atlas::set_style(set_b_btn_, set_a_btn_->property("atlasStylePattern").toString());
  connect(set_b_btn_, &QPushButton::clicked, this, [this]() {
    if (selected_entity_hint_.isEmpty()) return;
    select_combo_by_id(to_combo_, selected_entity_hint_);
  });
  ctrl_row->addWidget(set_b_btn_);
  root->addLayout(ctrl_row);

  // Summary strip.
  summary_label_ = new QLabel(
      QStringLiteral("Pick two §7 graph entities or use Ctrl+K → Connect to highlight shortest "
                     "paths (up to 3 hops)."),
      this);
  summary_label_->setObjectName(QStringLiteral("atlasConnectSummary"));
  summary_label_->setWordWrap(true);
  summary_label_->setMinimumWidth(0);
  summary_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  atlas::set_style(summary_label_, QStringLiteral(
      "QLabel { background: @surface_alt; color: @text_secondary; border: 1px solid @border; "
      "border-radius: @radius_sm; padding: @space_sm @space_md; font-size: @fs_caption; }"));
  root->addWidget(summary_label_);

  results_layout_ = new QVBoxLayout();
  ui::theme_gaps(this, results_layout_, "space_md", {"0", "space_xxs", "0", "0"});
  root->addLayout(results_layout_);

  connect(from_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
    if (!updating_controls_) recompute_and_render();
  });
  connect(to_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
    if (!updating_controls_) recompute_and_render();
  });
  connect(decided_only_check_, &QCheckBox::toggled, this, [this](bool) {
    if (!updating_controls_) recompute_and_render();
  });

  rebuild_combos();
  update_quick_fill_buttons();
}

void AtlasConnectionPanel::set_index(const AtlasIndex* index) {
  const QString prev_from = from_id();
  const QString prev_to = to_id();
  index_ = index;
  rebuild_combos();
  updating_controls_ = true;
  select_combo_by_id(from_combo_, prev_from);
  select_combo_by_id(to_combo_, prev_to);
  updating_controls_ = false;
  update_quick_fill_buttons();
  recompute_and_render();
}

void AtlasConnectionPanel::set_show_mechanics(bool show_mechanics) {
  if (show_mechanics_ == show_mechanics) return;
  show_mechanics_ = show_mechanics;
  render_result();
}

void AtlasConnectionPanel::set_selected_entity_hint(const QString& entity_id) {
  selected_entity_hint_ = entity_id;
  update_quick_fill_buttons();
}

void AtlasConnectionPanel::set_endpoints(const QString& from_id, const QString& to_id,
                                         bool decided_only) {
  updating_controls_ = true;
  select_combo_by_id(from_combo_, from_id);
  select_combo_by_id(to_combo_, to_id);
  decided_only_check_->setChecked(decided_only);
  updating_controls_ = false;
  recompute_and_render();
}

void AtlasConnectionPanel::set_decided_only(bool decided_only) {
  if (decided_only_check_->isChecked() == decided_only) return;
  decided_only_check_->setChecked(decided_only);
}

void AtlasConnectionPanel::swap_endpoints() {
  const QString a = from_id();
  const QString b = to_id();
  if (a.isEmpty() && b.isEmpty()) return;
  updating_controls_ = true;
  select_combo_by_id(from_combo_, b);
  select_combo_by_id(to_combo_, a);
  updating_controls_ = false;
  recompute_and_render();
}

void AtlasConnectionPanel::clear_connection() {
  updating_controls_ = true;
  from_combo_->setCurrentIndex(0);
  to_combo_->setCurrentIndex(0);
  decided_only_check_->setChecked(false);
  updating_controls_ = false;
  recompute_and_render();
}

QString AtlasConnectionPanel::from_id() const {
  return from_combo_ ? from_combo_->currentData().toString() : QString{};
}

QString AtlasConnectionPanel::to_id() const {
  return to_combo_ ? to_combo_->currentData().toString() : QString{};
}

bool AtlasConnectionPanel::decided_only() const {
  return decided_only_check_ && decided_only_check_->isChecked();
}

QString AtlasConnectionPanel::summary_text() const {
  return summary_label_ ? summary_label_->text() : QString{};
}

void AtlasConnectionPanel::rebuild_combos() {
  updating_controls_ = true;
  from_combo_->clear();
  to_combo_->clear();
  from_combo_->addItem(QStringLiteral("— pick entity A —"), QString{});
  to_combo_->addItem(QStringLiteral("— pick entity B —"), QString{});
  for (const auto& ch : sorted_graph_choices(index_)) {
    from_combo_->addItem(ch.display, ch.id);
    to_combo_->addItem(ch.display, ch.id);
  }
  updating_controls_ = false;
}

void AtlasConnectionPanel::update_quick_fill_buttons() {
  bool in_graph = false;
  if (index_ && !selected_entity_hint_.isEmpty()) {
    const std::string target = selected_entity_hint_.toStdString();
    for (const auto& n : index_->graph_nodes) {
      if (n.id == target) {
        in_graph = true;
        break;
      }
    }
  }
  if (set_a_btn_) set_a_btn_->setEnabled(in_graph);
  if (set_b_btn_) set_b_btn_->setEnabled(in_graph);
}

void AtlasConnectionPanel::recompute_and_render() {
  const QString a = from_id();
  const QString b = to_id();
  if (!index_ || a.isEmpty() || b.isEmpty()) {
    result_ = {};
  } else {
    PathFindOptions opts;
    opts.max_hops = 3;
    opts.decided_only = decided_only();
    result_ = find_shortest_paths(*index_, a.toStdString(), b.toStdString(), opts);
  }
  if (clear_btn_) clear_btn_->setEnabled(!a.isEmpty() || !b.isEmpty() || decided_only());
  render_result();
  emit path_changed(result_);
}

void AtlasConnectionPanel::clear_results_layout() {
  if (!results_layout_) return;
  while (QLayoutItem* item = results_layout_->takeAt(0)) {
    if (QWidget* w = item->widget()) {
      w->hide();
      w->setParent(nullptr);
      w->deleteLater();
    }
    delete item;
  }
  rendered_edge_cards_ = 0;
}

}  // namespace rp::dashboard::atlas_shell
