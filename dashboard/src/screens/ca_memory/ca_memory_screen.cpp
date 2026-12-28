// Memory: list and search on the left; detail, links and graph on the right.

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

CaMemoryWidget::CaMemoryWidget(QWidget* parent) : QWidget(parent), link_(this) {
  build_ui();
  show_detail(nullptr);
}

void CaMemoryWidget::set_api(rp::dashboard::ApiClient* api) {
  link_.use(api);
  api_set_ = api != nullptr;
}

bool CaMemoryWidget::online() { return api_set_ && link_.has_shared(); }

memory::Filters CaMemoryWidget::filters() const {
  return {tier_box_->currentData().toString().toStdString(), scope_box_->currentData().toString().toStdString(),
          stale_check_->isChecked()};
}

memory::SearchMode CaMemoryWidget::search_mode() const {
  return static_cast<memory::SearchMode>(mode_box_->currentData().toInt());
}

void CaMemoryWidget::refresh() {
  if (!online()) return;
  const std::string query = search_edit_->text().trimmed().toStdString();
  const memory::Filters f = filters();
  const memory::SearchMode mode = search_mode();
  const int serial = ++search_serial_;
  status_strip_->set_loading(query.empty() ? QStringLiteral("Loading memories...")
                                           : QStringLiteral("Searching..."));
  link_.get(qs(memory::search_path(mode, query, f)),
            [this, serial, mode, query, f](const rp::dashboard::ApiResponse& res) {
              if (serial != search_serial_) return;  // a newer search is on its way
              if (!res.ok) return show_error(error_text(res));
              std::vector<memory::Memory> found;
              std::string error;
              if (!memory::parse_memories(res.raw_body.toStdString(), found, &error)) return show_error(qs(error));
              if (!query.empty() && mode == memory::SearchMode::kPlain) found = memory::filter_plain(found, f);
              status_strip_->clear();
              show_results(found);
            });
}

void CaMemoryWidget::show_results(const std::vector<memory::Memory>& results) {
  results_ = results;
  QSignalBlocker block(result_tree_);
  result_tree_->clear();
  QTreeWidgetItem* current = nullptr;
  for (const memory::Memory& m : results_) {
    auto* item = new QTreeWidgetItem(result_tree_);
    item->setText(0, qs(memory::memory_label(m)));
    item->setText(1, qs(m.tier) + (m.stale ? QStringLiteral(" (stale)") : QString()));
    item->setText(2, qs(m.agent_id.empty() ? std::string("-") : m.agent_id));
    item->setText(3, qs(memory::score_text(m)));
    item->setText(4, qs(m.updated_at.substr(0, 10)));
    item->setToolTip(0, qs(m.body.substr(0, 400)));
    item->setData(0, Qt::UserRole, qs(m.id));
    if (qs(m.id) == current_id_) current = item;
  }
  if (current) result_tree_->setCurrentItem(current);
  bool scored = false;
  for (const memory::Memory& m : results_) scored = scored || m.has_score;
  result_tree_->setColumnHidden(3, !scored);
  result_count_->setText(QStringLiteral("%1 shown").arg(results_.size()));
  if (results_.empty()) {
    status_strip_->set_empty(QStringLiteral("No memories found"),
                             search_edit_->text().isEmpty()
                                 ? QStringLiteral("Agents write memories with `ca memory write` or the memory routes.")
                                 : QStringLiteral("Try another search mode or clear the filters."));
  }
  if (const memory::Memory* m = find(current_id_)) show_detail(m);
}

const memory::Memory* CaMemoryWidget::find(const QString& memory_id) const {
  if (memory_id.isEmpty()) return nullptr;
  for (const auto& m : results_) {
    if (qs(m.id) == memory_id) return &m;
  }
  for (const auto& m : graph_nodes_) {
    if (qs(m.id) == memory_id) return &m;
  }
  return nullptr;
}

void CaMemoryWidget::select_memory(const QString& memory_id) {
  if (memory_id.isEmpty()) return;
  current_id_ = memory_id;
  show_detail(find(memory_id));
  graph_view_->set_selected(memory_id);
  load_links();
  load_graph();
}

void CaMemoryWidget::show_detail(const memory::Memory* m) {
  detail_fields_->clear();
  const bool have = m != nullptr;
  for (QPushButton* b : {stale_btn_, promote_btn_, delete_btn_}) b->setEnabled(have);
  promote_box_->setEnabled(have);
  link_btn_->setEnabled(!current_id_.isEmpty());
  if (!have) {
    detail_title_->setText(current_id_.isEmpty() ? QStringLiteral("No memory selected")
                                                 : QStringLiteral("Memory ") + current_id_);
    detail_body_->setPlainText(current_id_.isEmpty() ? QStringLiteral("Pick a memory from the list.")
                                                     : QString());
    return;
  }
  detail_title_->setText(qs(memory::memory_label(*m, 120)));
  add_field(detail_fields_, QStringLiteral("Id"), qs(m->id));
  add_field(detail_fields_, QStringLiteral("Tier"), qs(m->tier));
  add_field(detail_fields_, QStringLiteral("Scope"),
            qs(m->scope) + (m->workspace_path.empty() ? QString() : QStringLiteral("  ") + qs(m->workspace_path)));
  add_field(detail_fields_, QStringLiteral("Agent"), qs(m->agent_id));
  add_field(detail_fields_, QStringLiteral("Tags"), qs(memory::tags_text(*m)));
  add_field(detail_fields_, QStringLiteral("Created"), qs(m->created_at));
  add_field(detail_fields_, QStringLiteral("Updated"), qs(m->updated_at));
  add_field(detail_fields_, QStringLiteral("Stale"), m->stale ? QStringLiteral("yes") : QStringLiteral("no"));
  if (!m->tool.empty()) add_field(detail_fields_, QStringLiteral("Tool"), qs(m->tool));
  if (m->has_score) add_field(detail_fields_, QStringLiteral("Score"), qs(memory::score_text(*m)));
  detail_fields_->resizeColumnToContents(0);
  detail_body_->setPlainText(qs(m->body));
  stale_btn_->setText(m->stale ? QStringLiteral("Mark live") : QStringLiteral("Mark stale"));
}

void CaMemoryWidget::load_links() {
  if (!online() || current_id_.isEmpty()) return;
  const QString id = current_id_;
  link_.get(qs(memory::links_path(id.toStdString())), [this, id](const rp::dashboard::ApiResponse& res) {
    if (!res.ok) return show_error(QStringLiteral("Links: ") + error_text(res));
    std::vector<memory::Link> links;
    if (memory::parse_links(res.raw_body.toStdString(), links)) show_links(id, links);
  });
}

void CaMemoryWidget::show_links(const QString& memory_id, const std::vector<memory::Link>& links) {
  if (memory_id != current_id_) return;
  links_ = links;
  link_tree_->clear();
  for (const memory::Link& link : links_) {
    const std::string other = memory::other_end(link, memory_id.toStdString());
    const memory::Memory* known = find(qs(other));
    auto* item = new QTreeWidgetItem(link_tree_);
    item->setText(0, qs(memory::direction_arrow(link, memory_id.toStdString())));
    item->setText(1, qs(memory::relation_text(link)));
    item->setText(2, known ? qs(memory::memory_label(*known)) : qs(other));
    item->setText(3, qs(link.created_by));
    item->setText(4, qs(link.created_at.substr(0, 10)));
    item->setToolTip(2, qs(other));
    item->setData(0, Qt::UserRole, qs(link.id));
    item->setData(2, Qt::UserRole, qs(other));
  }
  for (int col : {0, 1, 3, 4}) link_tree_->resizeColumnToContents(col);
  unlink_btn_->setEnabled(false);
  tabs_->setTabText(kLinksTab, QStringLiteral("Links (%1)").arg(links_.size()));
}

void CaMemoryWidget::load_graph() {
  if (!online() || current_id_.isEmpty()) return;
  const QString id = current_id_;
  const int serial = ++graph_serial_;
  link_.get(qs(memory::graph_path(id.toStdString(), depth_spin_->value())),
            [this, id, serial](const rp::dashboard::ApiResponse& res) {
              // Drop a reply for a previous memory, including the first graph (no graph
              // loaded yet, so graph().memory_id is still empty).
              if (serial != graph_serial_ || id != current_id_) return;
              if (!res.ok) return show_error(QStringLiteral("Graph: ") + error_text(res));
              memory::Graph graph;
              std::string error;
              if (!memory::parse_graph(res.raw_body.toStdString(), graph, &error)) {
                return show_error(qs(error));
              }
              show_graph(graph);
            });
}

void CaMemoryWidget::show_graph(const memory::Graph& graph) {
  graph_nodes_ = graph.nodes;
  graph_view_->set_selected(current_id_);
  graph_view_->set_graph(graph);
  graph_summary_->setText(qs(memory::graph_summary(graph)));
  if (find(current_id_)) show_detail(find(current_id_));
  if (!links_.empty()) show_links(current_id_, links_);
}

void CaMemoryWidget::show_tab(Tab tab) { tabs_->setCurrentIndex(static_cast<int>(tab)); }

void CaMemoryWidget::show_error(const QString& text) { status_strip_->set_error(text); }

void CaMemoryWidget::action(const QByteArray& verb, const QString& path, const QByteArray& body,
                            const QString& done) {
  if (!online()) return;
  rp::dashboard::ApiRequest request;
  request.verb = verb;
  request.path = path;
  if (!body.isEmpty()) {
    request.body = body;
    request.content_type = "application/json";
  }
  link_.send(request, [this, done](const rp::dashboard::ApiResponse& res) {
    if (!res.ok) return show_error(done + QStringLiteral(" failed: ") + error_text(res));
    status_strip_->clear();
    refresh();
    if (!current_id_.isEmpty()) {
      load_links();
      load_graph();
    } else {
      show_detail(nullptr);
      graph_view_->clear_graph(QStringLiteral("Select a memory to see its graph."));
      link_tree_->clear();
    }
  });
}

// ---------------------------------------------------------------------------- screen

CaMemoryScreen::CaMemoryScreen(QWidget* parent) { widget_ = new CaMemoryWidget(parent); }

rp::dashboard::ScreenDescriptor CaMemoryScreen::descriptor() const {
  return {"ca-memory", "Memory", "Agents", "Agent memory: search, detail, links and the memory graph"};
}

void CaMemoryScreen::attach(const rp::dashboard::ScreenContext& ctx) { widget_->set_api(ctx.api); }

void CaMemoryScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  const auto param = [&request](const char* key) -> std::string {
    const auto it = request.params.find(key);
    return it == request.params.end() ? std::string() : it->second;
  };
  if (const std::string query = param("query"); !query.empty()) {
    widget_->search_edit()->setText(QString::fromStdString(query));
  }
  if (const std::string mode = param("mode"); !mode.empty()) {
    const int idx = mode == "semantic" ? 1 : mode == "hybrid" ? 2 : 0;
    QSignalBlocker block(widget_->mode_box());
    widget_->mode_box()->setCurrentIndex(idx);
  }
  if (const std::string depth = param("depth"); !depth.empty()) {
    QSignalBlocker block(widget_->depth_spin());
    widget_->depth_spin()->setValue(memory::clamp_depth(std::atoi(depth.c_str())));
  }
  widget_->refresh();
  if (const std::string id = param("memory"); !id.empty()) widget_->select_memory(QString::fromStdString(id));
  if (const std::string view = param("view"); !view.empty()) {
    widget_->show_tab(view == "graph"   ? CaMemoryWidget::kGraphTab
                      : view == "links" ? CaMemoryWidget::kLinksTab
                                        : CaMemoryWidget::kDetailTab);
  }
}

std::vector<rp::dashboard::ScreenCommand> CaMemoryScreen::commands() {
  return {{"ca-memory.refresh", "Refresh memories", "Memory", "", "memory search list reload",
           [w = widget_]() { w->refresh(); }},
          {"ca-memory.graph", "Show memory graph", "Memory", "", "memory graph links related",
           [w = widget_]() {
             w->show_tab(CaMemoryWidget::kGraphTab);
             w->load_graph();
           }}};
}

}  // namespace rp::dashboard::agents
