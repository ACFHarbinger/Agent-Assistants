// Memory: the widget layout and its detail, links and graph tabs.

#include "ca_memory_screen.hpp"

#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QSplitter>
#include <QVBoxLayout>

#include <cstdlib>

#include "net/api_client.hpp"
#include "ca_memory_screen_detail.hpp"

namespace rp::dashboard::agents {

using detail_ca_memory_screen::qs;

namespace {

QLabel* card_title(QWidget* parent, const QString& text) {
  auto* label = new QLabel(text, parent);
  QFont f = label->font();
  f.setBold(true);
  label->setFont(f);
  return label;
}

QLabel* muted(QWidget* parent, const QString& text) {
  auto* label = new QLabel(text, parent);
  label->setObjectName("mutedLabel");
  label->setWordWrap(true);
  return label;
}

}  // namespace

void CaMemoryWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { refresh(); });
  layout->addWidget(status_strip_);

  // --- Search bar ------------------------------------------------------------
  auto* bar = new QHBoxLayout();
  search_edit_ = new QLineEdit(this);
  search_edit_->setObjectName("caMemorySearchEdit");
  search_edit_->setPlaceholderText(QStringLiteral("Search memories (empty lists them)"));
  search_edit_->setClearButtonEnabled(true);
  connect(search_edit_, &QLineEdit::returnPressed, this, [this] { refresh(); });
  bar->addWidget(search_edit_, 1);
  mode_box_ = new QComboBox(this);
  mode_box_->setObjectName("caMemoryModeBox");
  mode_box_->addItem(QStringLiteral("Plain"), static_cast<int>(memory::SearchMode::kPlain));
  mode_box_->addItem(QStringLiteral("Semantic"), static_cast<int>(memory::SearchMode::kSemantic));
  mode_box_->addItem(QStringLiteral("Hybrid"), static_cast<int>(memory::SearchMode::kHybrid));
  mode_box_->setToolTip(QStringLiteral("Plain: words in title, body and tags. Semantic: nearest "
                                       "vectors. Hybrid: both, ranked together."));
  bar->addWidget(mode_box_);
  tier_box_ = new QComboBox(this);
  tier_box_->setObjectName("caMemoryTierBox");
  tier_box_->addItem(QStringLiteral("Any tier"), QString());
  for (const auto& tier : memory::tiers()) tier_box_->addItem(qs(tier), qs(tier));
  bar->addWidget(tier_box_);
  scope_box_ = new QComboBox(this);
  scope_box_->setObjectName("caMemoryScopeBox");
  scope_box_->addItem(QStringLiteral("Any scope"), QString());
  for (const auto& scope : memory::scopes()) scope_box_->addItem(qs(scope), qs(scope));
  bar->addWidget(scope_box_);
  stale_check_ = new QCheckBox(QStringLiteral("Include stale"), this);
  stale_check_->setObjectName("caMemoryStaleCheck");
  stale_check_->setToolTip(QStringLiteral("Applies to the list (empty search)"));
  bar->addWidget(stale_check_);
  search_btn_ = new QPushButton(QStringLiteral("Search"), this);
  search_btn_->setObjectName("caMemorySearchButton");
  connect(search_btn_, &QPushButton::clicked, this, [this] { refresh(); });
  bar->addWidget(search_btn_);
  for (QComboBox* box : {mode_box_, tier_box_, scope_box_}) {
    connect(box, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { refresh(); });
  }
  connect(stale_check_, &QCheckBox::toggled, this, [this] { refresh(); });
  layout->addLayout(bar);

  auto* splitter = new QSplitter(Qt::Horizontal, this);
  splitter->setObjectName("caMemorySplitter");

  // --- Results -----------------------------------------------------------------
  auto* list_card = new QFrame(splitter);
  list_card->setObjectName("statCard");
  auto* list_layout = new QVBoxLayout(list_card);
  auto* list_head = new QHBoxLayout();
  list_head->addWidget(card_title(list_card, QStringLiteral("Memories")), 1);
  result_count_ = muted(list_card, QString());
  result_count_->setWordWrap(false);
  list_head->addWidget(result_count_);
  list_layout->addLayout(list_head);
  result_tree_ = new QTreeWidget(list_card);
  result_tree_->setObjectName("caMemoryResultTree");
  result_tree_->setRootIsDecorated(false);
  result_tree_->setUniformRowHeights(true);
  result_tree_->setColumnCount(5);
  result_tree_->setHeaderLabels({QStringLiteral("Title"), QStringLiteral("Tier"), QStringLiteral("Agent"),
                                 QStringLiteral("Score"), QStringLiteral("Updated")});
  result_tree_->header()->setStretchLastSection(false);
  result_tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
  for (int col = 1; col < 5; ++col) result_tree_->header()->setSectionResizeMode(col, QHeaderView::ResizeToContents);
  connect(result_tree_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) {
    if (item) select_memory(item->data(0, Qt::UserRole).toString());
  });
  list_layout->addWidget(result_tree_, 1);

  // --- Detail / Links / Graph --------------------------------------------------
  tabs_ = new QTabWidget(splitter);
  tabs_->setObjectName("caMemoryTabs");
  tabs_->addTab(build_detail_tab(), QStringLiteral("Detail"));
  tabs_->addTab(build_links_tab(), QStringLiteral("Links"));
  tabs_->addTab(build_graph_tab(), QStringLiteral("Graph"));

  splitter->addWidget(list_card);
  splitter->addWidget(tabs_);
  splitter->setStretchFactor(0, 1);
  splitter->setStretchFactor(1, 1);
  splitter->setSizes({470, 530});
  layout->addWidget(splitter, 1);
}

QWidget* CaMemoryWidget::build_detail_tab() {
  auto* page = new QFrame(this);
  page->setObjectName("statCard");
  auto* v = new QVBoxLayout(page);
  detail_title_ = card_title(page, QString());
  detail_title_->setObjectName("caMemoryDetailTitle");
  detail_title_->setWordWrap(true);
  v->addWidget(detail_title_);
  detail_fields_ = new QTreeWidget(page);
  detail_fields_->setObjectName("caMemoryDetailFields");
  detail_fields_->setRootIsDecorated(false);
  detail_fields_->setColumnCount(2);
  detail_fields_->setHeaderHidden(true);
  detail_fields_->setMaximumHeight(200);
  v->addWidget(detail_fields_);
  detail_body_ = new QPlainTextEdit(page);
  detail_body_->setObjectName("caMemoryDetailBody");
  detail_body_->setReadOnly(true);
  v->addWidget(detail_body_, 1);
  auto* actions = new QHBoxLayout();
  stale_btn_ = new QPushButton(QStringLiteral("Mark stale"), page);
  stale_btn_->setObjectName("caMemoryStaleButton");
  connect(stale_btn_, &QPushButton::clicked, this, [this] {
    const memory::Memory* m = find(current_id_);
    if (!m) return;
    action("POST", qs(memory::stale_path(m->id)), QByteArray::fromStdString(memory::stale_body(!m->stale)),
           m->stale ? QStringLiteral("Marked live") : QStringLiteral("Marked stale"));
  });
  actions->addWidget(stale_btn_);
  promote_box_ = new QComboBox(page);
  promote_box_->setObjectName("caMemoryPromoteBox");
  for (const auto& tier : memory::tiers()) promote_box_->addItem(qs(tier));
  promote_box_->setCurrentText(QStringLiteral("semantic"));
  actions->addWidget(promote_box_);
  promote_btn_ = new QPushButton(QStringLiteral("Promote"), page);
  promote_btn_->setObjectName("caMemoryPromoteButton");
  promote_btn_->setToolTip(QStringLiteral("Copy this memory into the chosen tier"));
  connect(promote_btn_, &QPushButton::clicked, this, [this] {
    if (current_id_.isEmpty()) return;
    action("POST", qs(memory::promote_path(current_id_.toStdString())),
           QByteArray::fromStdString(memory::promote_body(promote_box_->currentText().toStdString())),
           QStringLiteral("Promoted"));
  });
  actions->addWidget(promote_btn_);
  actions->addStretch(1);
  delete_btn_ = new QPushButton(QStringLiteral("Delete"), page);
  delete_btn_->setObjectName("caMemoryDeleteButton");
  connect(delete_btn_, &QPushButton::clicked, this, [this] {
    if (current_id_.isEmpty()) return;
    if (QMessageBox::question(this, QStringLiteral("Delete memory"),
                              QStringLiteral("Delete this memory and its links?")) != QMessageBox::Yes) {
      return;
    }
    const QString id = current_id_;
    current_id_.clear();
    action("DELETE", qs(memory::memory_path(id.toStdString())), {}, QStringLiteral("Deleted"));
  });
  actions->addWidget(delete_btn_);
  v->addLayout(actions);
  return page;
}

QWidget* CaMemoryWidget::build_links_tab() {
  auto* page = new QFrame(this);
  page->setObjectName("statCard");
  auto* v = new QVBoxLayout(page);
  v->addWidget(muted(page, QStringLiteral("Links touching this memory, either direction, newest first.")));
  link_tree_ = new QTreeWidget(page);
  link_tree_->setObjectName("caMemoryLinkTree");
  link_tree_->setRootIsDecorated(false);
  link_tree_->setColumnCount(5);
  link_tree_->setHeaderLabels({QStringLiteral("Dir"), QStringLiteral("Relation"), QStringLiteral("Other memory"),
                               QStringLiteral("By"), QStringLiteral("When")});
  link_tree_->header()->setSectionResizeMode(2, QHeaderView::Stretch);
  connect(link_tree_, &QTreeWidget::itemSelectionChanged, this,
          [this] { unlink_btn_->setEnabled(!link_tree_->selectedItems().isEmpty()); });
  connect(link_tree_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) {
    const QString other = item->data(2, Qt::UserRole).toString();
    if (!other.isEmpty()) select_memory(other);
  });
  v->addWidget(link_tree_, 1);
  auto* add_row = new QHBoxLayout();
  link_target_edit_ = new QLineEdit(page);
  link_target_edit_->setObjectName("caMemoryLinkTargetEdit");
  link_target_edit_->setPlaceholderText(QStringLiteral("Other memory id"));
  add_row->addWidget(link_target_edit_, 2);
  link_relation_edit_ = new QLineEdit(page);
  link_relation_edit_->setObjectName("caMemoryLinkRelationEdit");
  link_relation_edit_->setPlaceholderText(QStringLiteral("Relation (optional)"));
  link_relation_edit_->setToolTip(QStringLiteral("Free text, e.g. cites, builds_on, contradicts; empty means related"));
  add_row->addWidget(link_relation_edit_, 2);
  link_btn_ = new QPushButton(QStringLiteral("Link"), page);
  link_btn_->setObjectName("caMemoryLinkButton");
  connect(link_btn_, &QPushButton::clicked, this, [this] {
    const QString target = link_target_edit_->text().trimmed();
    if (current_id_.isEmpty() || target.isEmpty()) return;
    action("POST", QStringLiteral("/ca/memory/links"),
           QByteArray::fromStdString(memory::link_body(current_id_.toStdString(), target.toStdString(),
                                                       link_relation_edit_->text().trimmed().toStdString())),
           QStringLiteral("Linked"));
    link_target_edit_->clear();
    link_relation_edit_->clear();
  });
  add_row->addWidget(link_btn_);
  unlink_btn_ = new QPushButton(QStringLiteral("Unlink"), page);
  unlink_btn_->setObjectName("caMemoryUnlinkButton");
  unlink_btn_->setEnabled(false);
  connect(unlink_btn_, &QPushButton::clicked, this, [this] {
    QTreeWidgetItem* item = link_tree_->currentItem();
    if (!item) return;
    action("DELETE", qs(memory::unlink_path(item->data(0, Qt::UserRole).toString().toStdString())), {},
           QStringLiteral("Unlinked"));
  });
  add_row->addWidget(unlink_btn_);
  v->addLayout(add_row);
  return page;
}

QWidget* CaMemoryWidget::build_graph_tab() {
  auto* page = new QFrame(this);
  page->setObjectName("statCard");
  auto* v = new QVBoxLayout(page);
  auto* row = new QHBoxLayout();
  row->addWidget(new QLabel(QStringLiteral("Depth"), page));
  depth_spin_ = new QSpinBox(page);
  depth_spin_->setObjectName("caMemoryDepthSpin");
  depth_spin_->setRange(memory::kGraphDepthMin, memory::kGraphDepthMax);
  depth_spin_->setValue(memory::kGraphDepthMin);
  connect(depth_spin_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this] { load_graph(); });
  row->addWidget(depth_spin_);
  graph_reload_btn_ = new QPushButton(QStringLiteral("Reload"), page);
  graph_reload_btn_->setObjectName("caMemoryGraphReloadButton");
  connect(graph_reload_btn_, &QPushButton::clicked, this, [this] { load_graph(); });
  row->addWidget(graph_reload_btn_);
  graph_summary_ = muted(page, QString());
  graph_summary_->setObjectName("caMemoryGraphSummary");
  row->addWidget(graph_summary_, 1);
  v->addLayout(row);
  graph_view_ = new MemoryGraphView(page);
  connect(graph_view_, &MemoryGraphView::node_clicked, this, [this](const QString& id) {
    current_id_ = id;
    show_detail(find(id));
    load_links();
  });
  connect(graph_view_, &MemoryGraphView::node_double_clicked, this,
          [this](const QString& id) { select_memory(id); });
  v->addWidget(graph_view_, 1);
  v->addWidget(muted(page, QStringLiteral("Click a node for its detail; double-click to centre the graph on "
                                          "it. Drag to pan, Ctrl+wheel to zoom.")));
  return page;
}

}  // namespace rp::dashboard::agents
