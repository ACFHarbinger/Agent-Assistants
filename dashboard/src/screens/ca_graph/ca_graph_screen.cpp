#include "ca_graph_screen.hpp"

#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QSignalBlocker>
#include <QSplitter>
#include <QVBoxLayout>

#include <cstdlib>

#include "net/api_client.hpp"

namespace rp::dashboard::agents {

namespace {

QString qs(const std::string& text) { return QString::fromStdString(text); }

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

QString error_text(const rp::dashboard::ApiResponse& res) {
  if (!res.error.isEmpty()) return res.error;
  if (!res.transport_error.isEmpty()) return res.transport_error;
  return QStringLiteral("HTTP %1").arg(res.status);
}

void add_field(QTreeWidget* tree, const QString& key, const QString& value) {
  auto* item = new QTreeWidgetItem(tree);
  item->setText(0, key);
  item->setText(1, value.isEmpty() ? QStringLiteral("-") : value);
}

}  // namespace

CaGraphWidget::CaGraphWidget(QWidget* parent) : QWidget(parent), link_(this) {
  build_ui();
  show_detail(nullptr);
}

void CaGraphWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { refresh(); });
  layout->addWidget(status_strip_);

  auto* bar = new QHBoxLayout();
  search_edit_ = new QLineEdit(this);
  search_edit_->setObjectName("caGraphSearchEdit");
  search_edit_->setPlaceholderText(QStringLiteral("Search notes (empty lists them)"));
  search_edit_->setClearButtonEnabled(true);
  connect(search_edit_, &QLineEdit::returnPressed, this, [this] { refresh(); });
  bar->addWidget(search_edit_, 1);
  mode_box_ = new QComboBox(this);
  mode_box_->setObjectName("caGraphModeBox");
  mode_box_->addItem(QStringLiteral("Plain"), static_cast<int>(knowledge::SearchMode::kPlain));
  mode_box_->addItem(QStringLiteral("Semantic"), static_cast<int>(knowledge::SearchMode::kSemantic));
  mode_box_->setToolTip(QStringLiteral(
      "Plain: Cozo FTS over title and body. Semantic: nearest 384-d vectors in the knowledge store."));
  bar->addWidget(mode_box_);
  search_btn_ = new QPushButton(QStringLiteral("Search"), this);
  search_btn_->setObjectName("caGraphSearchButton");
  connect(search_btn_, &QPushButton::clicked, this, [this] { refresh(); });
  bar->addWidget(search_btn_);
  connect(mode_box_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { refresh(); });
  layout->addLayout(bar);

  auto* splitter = new QSplitter(Qt::Horizontal, this);
  splitter->setObjectName("caGraphSplitter");

  auto* list_card = new QFrame(splitter);
  list_card->setObjectName("statCard");
  auto* list_layout = new QVBoxLayout(list_card);
  auto* list_head = new QHBoxLayout();
  list_head->addWidget(card_title(list_card, QStringLiteral("Notes")), 1);
  result_count_ = muted(list_card, QString());
  result_count_->setWordWrap(false);
  list_head->addWidget(result_count_);
  list_layout->addLayout(list_head);
  result_tree_ = new QTreeWidget(list_card);
  result_tree_->setObjectName("caGraphResultTree");
  result_tree_->setRootIsDecorated(false);
  result_tree_->setUniformRowHeights(true);
  result_tree_->setColumnCount(3);
  result_tree_->setHeaderLabels({QStringLiteral("Title"), QStringLiteral("Type"), QStringLiteral("Score")});
  result_tree_->header()->setStretchLastSection(false);
  result_tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
  result_tree_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  result_tree_->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
  connect(result_tree_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) {
    if (item) select_note(item->data(0, Qt::UserRole).toString());
  });
  list_layout->addWidget(result_tree_, 1);

  auto* right = new QSplitter(Qt::Vertical, splitter);
  right->setObjectName("caGraphRight");
  auto* detail = new QFrame(right);
  detail->setObjectName("statCard");
  auto* detail_layout = new QVBoxLayout(detail);
  detail_title_ = card_title(detail, QString());
  detail_title_->setObjectName("caGraphDetailTitle");
  detail_title_->setWordWrap(true);
  detail_layout->addWidget(detail_title_);
  detail_fields_ = new QTreeWidget(detail);
  detail_fields_->setObjectName("caGraphDetailFields");
  detail_fields_->setRootIsDecorated(false);
  detail_fields_->setColumnCount(2);
  detail_fields_->setHeaderHidden(true);
  detail_fields_->setMaximumHeight(140);
  detail_layout->addWidget(detail_fields_);
  detail_body_ = new QPlainTextEdit(detail);
  detail_body_->setObjectName("caGraphDetailBody");
  detail_body_->setReadOnly(true);
  detail_layout->addWidget(detail_body_, 1);

  auto* graph_card = new QFrame(right);
  graph_card->setObjectName("statCard");
  auto* graph_layout = new QVBoxLayout(graph_card);
  auto* row = new QHBoxLayout();
  row->addWidget(new QLabel(QStringLiteral("Depth"), graph_card));
  depth_spin_ = new QSpinBox(graph_card);
  depth_spin_->setObjectName("caGraphDepthSpin");
  depth_spin_->setRange(knowledge::kGraphDepthMin, knowledge::kGraphDepthMax);
  depth_spin_->setValue(knowledge::kGraphDepthMin);
  connect(depth_spin_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this] { load_graph(); });
  row->addWidget(depth_spin_);
  graph_reload_btn_ = new QPushButton(QStringLiteral("Reload"), graph_card);
  graph_reload_btn_->setObjectName("caGraphReloadButton");
  connect(graph_reload_btn_, &QPushButton::clicked, this, [this] { load_graph(); });
  row->addWidget(graph_reload_btn_);
  graph_summary_ = muted(graph_card, QString());
  graph_summary_->setObjectName("caGraphSummary");
  row->addWidget(graph_summary_, 1);
  graph_layout->addLayout(row);
  graph_view_ = new MemoryGraphView(graph_card);
  connect(graph_view_, &MemoryGraphView::node_clicked, this, [this](const QString& id) { select_note(id); });
  connect(graph_view_, &MemoryGraphView::node_double_clicked, this,
          [this](const QString& id) { select_note(id); });
  graph_layout->addWidget(graph_view_, 1);
  graph_layout->addWidget(muted(graph_card, QStringLiteral(
      "Neighbourhood of the selected note. Click a node to inspect it. Drag to pan, Ctrl+wheel to zoom.")));

  right->addWidget(detail);
  right->addWidget(graph_card);
  right->setStretchFactor(0, 1);
  right->setStretchFactor(1, 2);
  splitter->addWidget(list_card);
  splitter->addWidget(right);
  splitter->setStretchFactor(0, 1);
  splitter->setStretchFactor(1, 2);
  splitter->setSizes({380, 720});
  layout->addWidget(splitter, 1);
}

void CaGraphWidget::set_api(rp::dashboard::ApiClient* api) {
  link_.use(api);
  api_set_ = api != nullptr;
}

bool CaGraphWidget::online() { return api_set_ && link_.has_shared(); }

knowledge::SearchMode CaGraphWidget::search_mode() const {
  return static_cast<knowledge::SearchMode>(mode_box_->currentData().toInt());
}

void CaGraphWidget::refresh() {
  if (!online()) return;
  const std::string query = search_edit_->text().trimmed().toStdString();
  const knowledge::SearchMode mode = search_mode();
  const int serial = ++search_serial_;
  status_strip_->set_loading(query.empty() ? QStringLiteral("Loading notes...")
                                           : QStringLiteral("Searching..."));
  link_.get(qs(knowledge::search_path(mode, query)),
            [this, serial](const rp::dashboard::ApiResponse& res) {
              if (serial != search_serial_) return;
              if (!res.ok) return show_error(error_text(res));
              std::vector<knowledge::Note> found;
              std::string error;
              if (!knowledge::parse_notes(res.raw_body.toStdString(), found, &error)) {
                return show_error(qs(error));
              }
              show_results(found);
            });
}

void CaGraphWidget::select_note(const QString& note_id) {
  current_id_ = note_id;
  const knowledge::Note* found = find(note_id);
  const bool needs_body = !found || found->body.empty();
  if (found && !needs_body) {
    show_detail(found);
  } else if (found) {
    show_detail(found);
    detail_body_->setPlainText(QStringLiteral("Loading note…"));
  } else {
    show_detail(nullptr);
  }
  if (needs_body && online()) {
    const int serial = ++note_serial_;
    link_.get(qs(knowledge::note_path(note_id.toStdString())),
              [this, note_id, serial](const rp::dashboard::ApiResponse& res) {
                if (serial != note_serial_ || current_id_ != note_id) return;
                if (!res.ok) return show_error(error_text(res));
                knowledge::Note note;
                std::string error;
                if (!knowledge::parse_note(res.raw_body.toStdString(), note, &error)) {
                  return show_error(qs(error.empty() ? "note reply is not a note" : error));
                }
                graph_nodes_.push_back(note);
                show_detail(&graph_nodes_.back());
              });
  } else if (needs_body && found) {
    detail_body_->setPlainText(QStringLiteral("Note body is not loaded."));
  }
  load_graph();
}

void CaGraphWidget::load_graph() {
  if (current_id_.isEmpty()) {
    ++graph_serial_;  // drop a graph reply still out for a note that is no longer selected
    graph_view_->clear_graph(QStringLiteral("Select a note to see its graph."));
    graph_summary_->clear();
    return;
  }
  if (!online()) return;
  const QString note_id = current_id_;
  const int serial = ++graph_serial_;
  const int depth = depth_spin_->value();
  link_.get(qs(knowledge::graph_path(note_id.toStdString(), depth)),
            [this, note_id, serial](const rp::dashboard::ApiResponse& res) {
              if (serial != graph_serial_ || current_id_ != note_id) return;
              if (!res.ok) return show_error(error_text(res));
              knowledge::Graph graph;
              std::string error;
              if (!knowledge::parse_graph(res.raw_body.toStdString(), graph, &error)) {
                return show_error(qs(error));
              }
              show_graph(graph);
            });
}

void CaGraphWidget::show_results(const std::vector<knowledge::Note>& results) {
  results_ = results;
  result_tree_->clear();
  bool scored = false;
  for (const knowledge::Note& note : results_) {
    auto* item = new QTreeWidgetItem(result_tree_);
    item->setText(0, qs(knowledge::note_label(note)));
    item->setText(1, qs(note.node_type.empty() ? "note" : note.node_type));
    item->setText(2, qs(knowledge::score_text(note)));
    item->setData(0, Qt::UserRole, qs(note.id));
    scored = scored || note.has_score;
  }
  result_tree_->setColumnHidden(2, !scored);
  result_count_->setText(QStringLiteral("%1 shown").arg(results_.size()));
  if (results_.empty()) {
    status_strip_->set_empty(
        QStringLiteral("No notes found"),
        search_edit_->text().isEmpty()
            ? QStringLiteral("Create notes through POST /ca/knowledge/notes.")
            : QStringLiteral("Try the other search mode or a different query."));
  } else {
    status_strip_->clear();
  }
}

void CaGraphWidget::show_graph(const knowledge::Graph& graph) {
  graph_nodes_ = graph.nodes;
  graph_view_->set_graph(knowledge::to_memory_graph(graph));
  graph_view_->set_selected(current_id_);
  graph_summary_->setText(qs(knowledge::graph_summary(graph)));
}

void CaGraphWidget::show_detail(const knowledge::Note* found) {
  detail_fields_->clear();
  if (!found) {
    detail_title_->setText(QStringLiteral("No note selected"));
    detail_body_->clear();
    return;
  }
  detail_title_->setText(qs(found->title.empty() ? found->id : found->title));
  add_field(detail_fields_, QStringLiteral("id"), qs(found->id));
  add_field(detail_fields_, QStringLiteral("type"), qs(found->node_type.empty() ? "note" : found->node_type));
  add_field(detail_fields_, QStringLiteral("path"), qs(found->path));
  add_field(detail_fields_, QStringLiteral("supertags"), qs(knowledge::tags_text(*found)));
  detail_body_->setPlainText(qs(found->body));
}

void CaGraphWidget::show_error(const QString& text) { status_strip_->set_error(text); }

const knowledge::Note* CaGraphWidget::find(const QString& note_id) const {
  const std::string id = note_id.toStdString();
  for (const knowledge::Note& note : results_) {
    if (note.id == id) return &note;
  }
  for (const knowledge::Note& note : graph_nodes_) {
    if (note.id == id) return &note;
  }
  return nullptr;
}

CaGraphScreen::CaGraphScreen(QWidget* parent) { widget_ = new CaGraphWidget(parent); }

rp::dashboard::ScreenDescriptor CaGraphScreen::descriptor() const {
  return {"ca-graph", "Graph", "Agents",
          "Knowledge graph: notes, typed links, hyperedges and semantic neighbours"};
}

void CaGraphScreen::attach(const rp::dashboard::ScreenContext& ctx) { widget_->set_api(ctx.api); }

void CaGraphScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  const auto param = [&request](const char* key) -> std::string {
    const auto it = request.params.find(key);
    return it == request.params.end() ? std::string() : it->second;
  };
  if (const std::string query = param("query"); !query.empty()) {
    widget_->search_edit()->setText(QString::fromStdString(query));
  }
  if (const std::string mode = param("mode"); mode == "semantic") {
    QSignalBlocker block(widget_->mode_box());
    widget_->mode_box()->setCurrentIndex(1);
  }
  if (const std::string depth = param("depth"); !depth.empty()) {
    QSignalBlocker block(widget_->depth_spin());
    widget_->depth_spin()->setValue(knowledge::clamp_depth(std::atoi(depth.c_str())));
  }
  widget_->refresh();
  if (const std::string id = param("note"); !id.empty()) widget_->select_note(QString::fromStdString(id));
}

std::vector<rp::dashboard::ScreenCommand> CaGraphScreen::commands() {
  return {{"ca-graph.refresh", "Refresh knowledge graph", "Graph", "", "knowledge notes search reload",
           [w = widget_]() { w->refresh(); }},
          {"ca-graph.graph", "Reload neighbourhood", "Graph", "", "knowledge graph neighbours",
           [w = widget_]() { w->load_graph(); }}};
}

}  // namespace rp::dashboard::agents
