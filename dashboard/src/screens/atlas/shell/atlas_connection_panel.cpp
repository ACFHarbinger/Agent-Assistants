#include "screens/atlas/shell/atlas_connection_panel_detail.hpp"

namespace rp::dashboard::atlas_shell {

using namespace detail_atlas_connection_panel;

AtlasConnectionPanel::AtlasConnectionPanel(QWidget* parent) : QFrame(parent) {
  setObjectName(QStringLiteral("atlasConnectionPanel"));
  setFrameShape(QFrame::StyledPanel);
  setMinimumWidth(0);
  setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  setStyleSheet(QStringLiteral(
      "QFrame#atlasConnectionPanel { background: #211611; border: 1px solid #6b4e35; "
      "border-radius: 10px; }"));

  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(10, 10, 10, 10);
  root->setSpacing(7);

  // Header row: title + <=3 hops pill + Clear.
  auto* hdr = new QHBoxLayout();
  hdr->setSpacing(6);
  auto* title = new QLabel(QStringLiteral("How are they connected?"), this);
  title->setStyleSheet(QStringLiteral(
      "QLabel { background: transparent; border: none; color: #f6d37b; font-weight: bold; "
      "font-size: 13px; }"));
  hdr->addWidget(title);

  auto* hop_chip = new QLabel(QStringLiteral("≤ 3 hops"), this);
  hop_chip->setStyleSheet(QStringLiteral(
      "QLabel { background: #2e2017; color: #cbb69e; border: 1px solid #5c4230; "
      "border-radius: 8px; padding: 1px 6px; font-size: 10px; }"));
  hdr->addWidget(hop_chip);
  hdr->addStretch(1);

  clear_btn_ = new QPushButton(QStringLiteral("Clear"), this);
  clear_btn_->setObjectName(QStringLiteral("atlasConnectClearBtn"));
  clear_btn_->setFixedHeight(22);
  clear_btn_->setEnabled(false);
  clear_btn_->setStyleSheet(QStringLiteral(
      "QPushButton { background: #2b1d16; color: #d9c6b2; border: 1px solid #5a3f2f; "
      "border-radius: 4px; padding: 0 8px; font-size: 11px; }"
      "QPushButton:hover { border-color: #b88c4a; color: #f6e7cf; }"
      "QPushButton:disabled { color: #6e5a4b; border-color: #3a2920; }"));
  connect(clear_btn_, &QPushButton::clicked, this, &AtlasConnectionPanel::clear_connection);
  hdr->addWidget(clear_btn_);
  root->addLayout(hdr);

  // Endpoint A row.
  auto* row_a = new QHBoxLayout();
  row_a->setSpacing(6);
  auto* badge_a = new QLabel(QStringLiteral("A"), this);
  badge_a->setAlignment(Qt::AlignCenter);
  badge_a->setFixedSize(20, 20);
  badge_a->setStyleSheet(QStringLiteral(
      "QLabel { background: #f6d37b; color: #1a110e; border-radius: 4px; "
      "font-weight: bold; font-size: 11px; }"));
  row_a->addWidget(badge_a);

  from_combo_ = new QComboBox(this);
  from_combo_->setObjectName(QStringLiteral("atlasConnectFromCombo"));
  from_combo_->setStyleSheet(combo_style());
  from_combo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  from_combo_->setMinimumContentsLength(6);
  from_combo_->setMinimumWidth(0);
  from_combo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  row_a->addWidget(from_combo_, 1);

  swap_btn_ = new QPushButton(QStringLiteral("⇄"), this);
  swap_btn_->setObjectName(QStringLiteral("atlasConnectSwapBtn"));
  swap_btn_->setToolTip(QStringLiteral("Swap A and B"));
  swap_btn_->setFixedSize(28, 24);
  swap_btn_->setStyleSheet(QStringLiteral(
      "QPushButton { background: #2b1d16; color: #f0e2d0; border: 1px solid #593e2e; "
      "border-radius: 5px; font-weight: bold; }"
      "QPushButton:hover { border-color: #c49a45; color: #f6d37b; }"));
  connect(swap_btn_, &QPushButton::clicked, this, &AtlasConnectionPanel::swap_endpoints);
  row_a->addWidget(swap_btn_);
  root->addLayout(row_a);

  // Endpoint B row.
  auto* row_b = new QHBoxLayout();
  row_b->setSpacing(6);
  auto* badge_b = new QLabel(QStringLiteral("B"), this);
  badge_b->setAlignment(Qt::AlignCenter);
  badge_b->setFixedSize(20, 20);
  badge_b->setStyleSheet(QStringLiteral(
      "QLabel { background: #f6d37b; color: #1a110e; border-radius: 4px; "
      "font-weight: bold; font-size: 11px; }"));
  row_b->addWidget(badge_b);

  to_combo_ = new QComboBox(this);
  to_combo_->setObjectName(QStringLiteral("atlasConnectToCombo"));
  to_combo_->setStyleSheet(combo_style());
  to_combo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  to_combo_->setMinimumContentsLength(6);
  to_combo_->setMinimumWidth(0);
  to_combo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  row_b->addWidget(to_combo_, 1);
  root->addLayout(row_b);

  // Controls row: Decided only + quick-fill Sel→A / Sel→B.
  auto* ctrl_row = new QHBoxLayout();
  ctrl_row->setSpacing(6);
  decided_only_check_ = new QCheckBox(QStringLiteral("Decided only"), this);
  decided_only_check_->setObjectName(QStringLiteral("atlasConnectDecidedOnlyCheck"));
  decided_only_check_->setToolTip(QStringLiteral("Avoid inferred and open (dashed) §7 edges"));
  decided_only_check_->setStyleSheet(QStringLiteral(
      "QCheckBox { color: #e2d1be; background: transparent; spacing: 6px; font-size: 11px; }"));
  ctrl_row->addWidget(decided_only_check_);
  ctrl_row->addStretch(1);

  set_a_btn_ = new QPushButton(QStringLiteral("Sel→A"), this);
  set_a_btn_->setObjectName(QStringLiteral("atlasConnectSetABtn"));
  set_a_btn_->setToolTip(QStringLiteral("Use currently selected entity as A"));
  set_a_btn_->setFixedHeight(22);
  set_a_btn_->setStyleSheet(QStringLiteral(
      "QPushButton { background: #251a14; color: #cbb69e; border: 1px solid #4e3729; "
      "border-radius: 4px; padding: 0 6px; font-size: 10px; }"
      "QPushButton:hover { border-color: #b88c4a; color: #f6d37b; }"
      "QPushButton:disabled { color: #614e41; border-color: #33241c; }"));
  connect(set_a_btn_, &QPushButton::clicked, this, [this]() {
    if (selected_entity_hint_.isEmpty()) return;
    select_combo_by_id(from_combo_, selected_entity_hint_);
  });
  ctrl_row->addWidget(set_a_btn_);

  set_b_btn_ = new QPushButton(QStringLiteral("Sel→B"), this);
  set_b_btn_->setObjectName(QStringLiteral("atlasConnectSetBBtn"));
  set_b_btn_->setToolTip(QStringLiteral("Use currently selected entity as B"));
  set_b_btn_->setFixedHeight(22);
  set_b_btn_->setStyleSheet(set_a_btn_->styleSheet());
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
  summary_label_->setStyleSheet(QStringLiteral(
      "QLabel { background: #19110d; color: #bfb09e; border: 1px solid #443022; "
      "border-radius: 6px; padding: 6px 8px; font-size: 11px; }"));
  root->addWidget(summary_label_);

  results_layout_ = new QVBoxLayout();
  results_layout_->setContentsMargins(0, 2, 0, 0);
  results_layout_->setSpacing(8);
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
