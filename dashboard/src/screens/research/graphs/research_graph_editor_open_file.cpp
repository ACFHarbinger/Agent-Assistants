#include "screens/research/graphs/research_graph_editor.hpp"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QFormLayout>
#include <QGraphicsItem>
#include <QGraphicsPathItem>
#include <QGraphicsScene>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsSimpleTextItem>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QListWidget>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QRegularExpressionValidator>
#include <QSaveFile>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QStyleOptionGraphicsItem>
#include <QTabWidget>
#include <QThread>
#include <QToolBar>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <climits>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include "core/server_config.hpp"
#include "research_graph_editor_detail.hpp"





namespace rp::dashboard::research_graphs {
using namespace detail_research_graph_editor;


bool ResearchGraphEditor::open_file(const QString& path, QString* error) {
  std::string text;
  QString err;
  if (!read_text_file(path, &text, &err)) {
    set_status(err, true);
    if (error) *error = err;
    return false;
  }
  Workflow wf;
  std::string perr;
  if (!parse_workflow(text, &wf, &perr)) {
    err = QStringLiteral("%1: %2").arg(QFileInfo(path).fileName(), qs(perr));
    set_status(err, true);
    if (error) *error = err;
    return false;
  }
  workflow_ = std::move(wf);
  workflow_.apply_categories(info_available_ ? &info_ : nullptr);
  loaded_ = true;
  opened_path_ = QFileInfo(path).absoluteFilePath();
  selected_id_.clear();
  file_label_->setText(QFileInfo(path).fileName());
  file_label_->setToolTip(opened_path_);
  save_action_->setEnabled(true);
  rebuild_scene();
  rebuild_form();
  refresh_issues();
  refresh_changes();
  fit_to_view();
  set_status(tr("Opened %1 — %2 nodes, %3 links")
                 .arg(QFileInfo(path).fileName(), QString::number(workflow_.nodes().size()),
                      QString::number(workflow_.edges().size())));
  emit workflow_loaded(opened_path_);
  return true;
}

bool ResearchGraphEditor::save_as(const QString& path, QString* error) {
  auto fail = [&](const QString& m) {
    set_status(m, true);
    if (error) *error = m;
    return false;
  };
  if (!loaded_) return fail(tr("No workflow open"));
  if (path.trimmed().isEmpty()) return fail(tr("No file name given"));
  const QFileInfo target(path);
  const QFileInfo opened(opened_path_);
  const bool same = target.absoluteFilePath() == opened.absoluteFilePath() ||
                    (target.exists() && target.canonicalFilePath() == opened.canonicalFilePath());
  if (same) return fail(tr("Save As never overwrites the opened file; choose a new name."));
  issues_ = validate(workflow_, info_available_ ? &info_ : nullptr);
  refresh_issues();
  if (has_errors(issues_)) {
    if (tabs_) tabs_->setCurrentIndex(0);
    return fail(tr("Not saved: validation has errors (see Issues)."));
  }
  QSaveFile out(target.absoluteFilePath());
  if (!out.open(QIODevice::WriteOnly)) return fail(tr("Cannot write %1: %2").arg(path, out.errorString()));
  const std::string text = workflow_.serialize();
  out.write(text.data(), static_cast<qint64>(text.size()));
  if (!out.commit()) return fail(tr("Cannot write %1: %2").arg(path, out.errorString()));
  const auto changes = diff_against_original(workflow_);
  set_status(tr("Saved %1 (%2 change(s) vs the opened file)").arg(target.fileName(), QString::number(changes.size())));
  emit workflow_saved(target.absoluteFilePath());
  return true;
}

void ResearchGraphEditor::on_open() {
  const QString start = opened_path_.isEmpty() ? workflows_dir_ : QFileInfo(opened_path_).absolutePath();
  const QString path = QFileDialog::getOpenFileName(this, tr("Open ComfyUI API-format workflow"), start,
                                                    tr("ComfyUI workflow (*.json);;All files (*)"));
  if (!path.isEmpty()) open_file(path);
}

void ResearchGraphEditor::on_save_as() {
  if (!loaded_) return;
  const QFileInfo fi(opened_path_);
  const QString suggest = fi.absolutePath() + QStringLiteral("/") + fi.completeBaseName() +
                          QStringLiteral(".edited.json");
  const QString path = QFileDialog::getSaveFileName(this, tr("Save workflow as (API format)"), suggest,
                                                    tr("ComfyUI workflow (*.json)"));
  if (!path.isEmpty()) save_as(path);
}

QStringList ResearchGraphEditor::validate_now() {
  QStringList out;
  if (!loaded_) return out;
  issues_ = validate(workflow_, info_available_ ? &info_ : nullptr);
  refresh_issues();
  for (const auto& i : issues_) out << qs(format_issue(i));
  int errors = 0, warnings = 0;
  for (const auto& i : issues_) (i.severity == Severity::Error ? errors : warnings)++;
  if (issues_.empty()) {
    set_status(info_available_ ? tr("Valid (checked against object_info)") : tr("Valid (structure only; no type info)"));
  } else {
    set_status(tr("%1 error(s), %2 warning(s)").arg(errors).arg(warnings), errors > 0);
  }
  return out;
}

QStringList ResearchGraphEditor::change_summary() const {
  QStringList out;
  if (!loaded_) return out;
  for (const auto& c : diff_against_original(workflow_)) out << qs(format_change(c));
  return out;
}

// --- scene -----------------------------------------------------------------
void ResearchGraphEditor::rebuild_scene() {
  const QSignalBlocker block(scene_);
  scene_->clear();
  node_items_.clear();
  if (!loaded_) return;
  const auto layout = layout_workflow(workflow_, layout_params());
  std::map<std::string, GraphNodeItem*> items;
  for (const auto& nl : layout) {
    auto* item = new GraphNodeItem(&workflow_, &info_, nl.id, nl);
    scene_->addItem(item);
    items[nl.id] = item;
    node_items_.append(item);
  }
  for (const auto& e : workflow_.edges()) {
    auto f = items.find(e.from_node);
    auto t = items.find(e.to_node);
    if (f == items.end() || t == items.end()) continue;
    const GraphNode* src = workflow_.node(e.from_node);
    QString label = QStringLiteral("[%1]").arg(e.from_output);
    if (const ClassSpec* spec = info_available_ && src ? info_.find(src->class_type) : nullptr) {
      const auto k = static_cast<size_t>(e.from_output);
      if (e.from_output >= 0 && k < spec->outputs.size()) {
        const std::string& nm = k < spec->output_names.size() && !spec->output_names[k].empty()
                                    ? spec->output_names[k]
                                    : spec->outputs[k];
        label = QStringLiteral("[%1] %2").arg(e.from_output).arg(qs(nm));
      }
    }
    auto* edge = new GraphEdgeItem(f->second, e.from_output, t->second, e.to_input,
                                   category_color(src ? src->category : NodeCategory::Other), label);
    scene_->addItem(edge);
    f->second->add_edge(edge);
    t->second->add_edge(edge);
  }
  scene_->setSceneRect(scene_->itemsBoundingRect().adjusted(-200, -200, 200, 200));
  if (!selected_id_.isEmpty()) {
    for (auto* it : node_items_) {
      if (qs(it->id()) == selected_id_) it->setSelected(true);
    }
  }
}

void ResearchGraphEditor::fit_to_view() {
  if (!view_ || !scene_) return;
  const QRectF r = scene_->itemsBoundingRect();
  if (r.isEmpty()) return;
  view_->resetTransform();
  view_->fitInView(r.adjusted(-30, -30, 30, 30), Qt::KeepAspectRatio);
  if (view_->transform().m11() > 1.4) {
    view_->resetTransform();
    view_->scale(1.4, 1.4);
    view_->centerOn(r.center());
  }
}

bool ResearchGraphEditor::select_node(const QString& id) {
  for (auto* it : node_items_) {
    if (qs(it->id()) == id) {
      scene_->clearSelection();
      it->setSelected(true);
      view_->ensureVisible(it, 40, 40);
      return true;
    }
  }
  return false;
}

void ResearchGraphEditor::on_selection_changed() {
  QString id;
  const auto sel = scene_->selectedItems();
  for (auto* item : sel) {
    if (auto* n = dynamic_cast<GraphNodeItem*>(item)) {
      id = qs(n->id());
      break;
    }
  }
  if (id == selected_id_) return;
  selected_id_ = id;
  rebuild_form();
}

// --- form ------------------------------------------------------------------
void ResearchGraphEditor::rebuild_form() {
  rebuilding_form_ = true;
  auto* host = new QWidget;
  auto* outer = new QVBoxLayout(host);
  outer->setContentsMargins(10, 10, 10, 10);
  const GraphNode* node = loaded_ && !selected_id_.isEmpty() ? workflow_.node(ss(selected_id_)) : nullptr;
  if (!node) {
    auto* hint = new QLabel(loaded_ ? tr("Select a node to edit its literal inputs.")
                                    : tr("Open an API-format workflow JSON to view its graph."),
                            host);
    hint->setWordWrap(true);
    outer->addWidget(hint);
    outer->addStretch(1);
    form_scroll_->setWidget(host);
    rebuilding_form_ = false;
    return;
  }
  const ClassSpec* spec = info_available_ ? info_.find(node->class_type) : nullptr;
  auto* head = new QLabel(host);
  head->setTextFormat(Qt::RichText);
  head->setWordWrap(true);
  head->setText(QStringLiteral("<b>#%1 %2</b><br><span style='color:%3'>%4</span> · %5")
                    .arg(qs(node->id).toHtmlEscaped(), qs(node->label()).toHtmlEscaped(),
                         category_color(node->category).name(), QString::fromLatin1(category_name(node->category)),
                         qs(node->class_type).toHtmlEscaped()));
  outer->addWidget(head);
  auto* form = new QFormLayout;
  form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
  outer->addLayout(form);

  const QString nid = qs(node->id);
  for (const auto& in : node->inputs) {
    const QString name = qs(in.name);
    const InputSpec* ispec = spec ? spec->input(in.name) : nullptr;
    QWidget* editor = nullptr;
    if (in.is_link) {
      const GraphNode* src = workflow_.node(in.link_node);
      auto* l = new QLabel(qs("→ node " + in.link_node + "[" + std::to_string(in.link_output) + "]" +
                              (src ? "  " + src->label() : std::string("  (missing)"))),
                           host);
      l->setObjectName(QStringLiteral("link:") + name);
      l->setStyleSheet(QStringLiteral("color: #b8a894;"));
      editor = l;
    } else if (in.type == LiteralType::Bool) {
      auto* cb = new QCheckBox(host);
      cb->setChecked(in.display == "true");
      connect(cb, &QCheckBox::toggled, this, [this, nid, name](bool on) {
        commit_literal(nid, name, on ? QStringLiteral("true") : QStringLiteral("false"));
      });
      editor = cb;
    } else if (in.type == LiteralType::Int) {
      long long v = 0;
      const bool spec_fits = !ispec || ((!ispec->has_min || ispec->min >= INT_MIN) && ispec->has_max && ispec->max <= INT_MAX);
      const bool seedish = in.name.find("seed") != std::string::npos;
      if (fits_int(in.display, &v) && spec_fits && !seedish) {
        auto* sb = new QSpinBox(host);
        sb->setRange(ispec && ispec->has_min ? static_cast<int>(ispec->min) : INT_MIN,
                     ispec && ispec->has_max ? static_cast<int>(ispec->max) : INT_MAX);
        if (ispec && ispec->step >= 1) sb->setSingleStep(static_cast<int>(ispec->step));
        sb->setKeyboardTracking(false);
        sb->setValue(static_cast<int>(v));
        connect(sb, qOverload<int>(&QSpinBox::valueChanged), this,
                [this, nid, name](int value) { commit_literal(nid, name, QString::number(value)); });
        editor = sb;
      } else {
        auto* le = new QLineEdit(qs(in.display), host);
        le->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[-+]?\\d+")), le));
        connect(le, &QLineEdit::editingFinished, this,
                [this, nid, name, le] { commit_literal(nid, name, le->text()); });
        editor = le;
      }
    } else if (in.type == LiteralType::Float) {
      auto* sb = new QDoubleSpinBox(host);
      sb->setLocale(QLocale::c());  // JSON numbers use '.', whatever the desktop locale
      sb->setDecimals(decimals_of(in.display));
      sb->setRange(ispec && ispec->has_min ? ispec->min : -1e12, ispec && ispec->has_max ? ispec->max : 1e12);
      sb->setSingleStep(ispec && ispec->step > 0 ? ispec->step : 0.05);
      sb->setKeyboardTracking(false);
      sb->setValue(QString::fromStdString(in.display).toDouble());
      connect(sb, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
              [this, nid, name](double value) { commit_literal(nid, name, QString::number(value, 'g', 15)); });
      editor = sb;
    } else if (in.type == LiteralType::String && ispec && !ispec->choices.empty()) {
      auto* combo = new QComboBox(host);
      const QString cur = qs(in.display);
      bool found = false;
      for (const auto& c : ispec->choices) {
        combo->addItem(qs(c), qs(c));
        if (c == in.display) found = true;
      }
      if (!found) combo->insertItem(0, cur + tr("  (not installed)"), cur);
      combo->setCurrentIndex(combo->findData(cur));
      connect(combo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this, nid, name, combo](int idx) {
        if (idx >= 0) commit_literal(nid, name, combo->itemData(idx).toString());
      });
      editor = combo;
    } else if (in.type == LiteralType::String &&
               ((ispec && ispec->multiline) || in.display.find('\n') != std::string::npos || in.display.size() > 48 ||
                in.name == "text")) {
      auto* te = new QPlainTextEdit(qs(in.display), host);
      te->setMinimumHeight(80);
      te->setMaximumHeight(160);
      connect(te, &QPlainTextEdit::textChanged, this,
              [this, nid, name, te] { commit_literal(nid, name, te->toPlainText()); });
      editor = te;
    } else {
      auto* le = new QLineEdit(qs(in.display), host);
      if (in.type != LiteralType::String) le->setToolTip(tr("JSON value"));
      connect(le, &QLineEdit::editingFinished, this, [this, nid, name, le] { commit_literal(nid, name, le->text()); });
      editor = le;
    }
    if (editor->objectName().isEmpty()) editor->setObjectName(QStringLiteral("input:") + name);
    QString tip = in.is_link ? tr("link") : QString::fromLatin1(literal_type_name(in.type));
    if (ispec && !ispec->type.empty()) tip += QStringLiteral(" · ") + qs(ispec->type);
    editor->setToolTip(editor->toolTip().isEmpty() ? tip : editor->toolTip() + QStringLiteral(" · ") + tip);
    form->addRow(name, editor);
  }
  if (!spec && !info_available_) {
    auto* note = new QLabel(tr("No type info: values are edited as plain text, keeping each value's JSON type."), host);
    note->setWordWrap(true);
    note->setStyleSheet(QStringLiteral("color: #9c8e80;"));
    outer->addWidget(note);
  } else if (!spec) {
    auto* note = new QLabel(tr("This class is not in object_info (not installed on that ComfyUI)."), host);
    note->setWordWrap(true);
    note->setStyleSheet(QStringLiteral("color: #ff7a66;"));
    outer->addWidget(note);
  }
  outer->addStretch(1);
  form_scroll_->setWidget(host);
  rebuilding_form_ = false;
}

bool ResearchGraphEditor::commit_literal(const QString& node_id, const QString& input, const QString& text) {
  if (rebuilding_form_ || !loaded_) return false;
  std::string err;
  if (!workflow_.set_literal(ss(node_id), ss(input), ss(text), &err)) {
    set_status(qs(err), true);
    return false;
  }
  refresh_after_edit(node_id);
  return true;
}

void ResearchGraphEditor::refresh_after_edit(const QString& node_id) {
  for (auto* it : node_items_) {
    if (qs(it->id()) == node_id) it->update();
  }
  refresh_issues();
  refresh_changes();
  const int n = changes_list_ ? changes_list_->count() : 0;
  set_status(n == 0 ? tr("No changes vs the opened file") : tr("%1 change(s) vs the opened file").arg(n),
             has_errors(issues_));
  emit workflow_changed();
}

void ResearchGraphEditor::refresh_issues() {
  issues_list_->clear();
  if (!loaded_) return;
  issues_ = validate(workflow_, info_available_ ? &info_ : nullptr);
  std::set<std::string> bad;
  for (const auto& i : issues_) {
    auto* item = new QListWidgetItem(qs(format_issue(i)), issues_list_);
    item->setData(Qt::UserRole, qs(i.node_id));
    item->setForeground(i.severity == Severity::Error ? QColor(0xff, 0x7a, 0x66) : QColor(0xe0, 0xb8, 0x50));
    if (i.severity == Severity::Error) bad.insert(i.node_id);
  }
  if (issues_.empty()) {
    auto* item = new QListWidgetItem(info_available_ ? tr("No issues (checked against object_info).")
                                                     : tr("No structural issues. No type info: class and "
                                                          "output checks need ComfyUI."),
                                     issues_list_);
    item->setFlags(Qt::ItemIsEnabled);
  }
  for (auto* it : node_items_) it->set_has_error(bad.count(it->id()) > 0);
  tabs_->setTabText(0, issues_.empty() ? tr("Issues") : tr("Issues (%1)").arg(issues_.size()));
}

void ResearchGraphEditor::refresh_changes() {
  changes_list_->clear();
  if (!loaded_) return;
  const auto changes = diff_against_original(workflow_);
  for (const auto& c : changes) {
    auto* item = new QListWidgetItem(qs(format_change(c)), changes_list_);
    item->setData(Qt::UserRole, qs(c.node_id));
  }
  tabs_->setTabText(1, changes.empty() ? tr("Changes") : tr("Changes (%1)").arg(changes.size()));
}

// --- object_info ------------------------------------------------------------
void ResearchGraphEditor::reload_object_info() {
  const int gen = ++info_generation_;
  if (reply_) reply_->abort();
  const QString url = object_info_base_url() + QStringLiteral("/object_info");
  set_info_status(tr("Fetching object_info…"));
  QNetworkRequest req{QUrl(url)};
  req.setTransferTimeout(kObjectInfoTimeoutMs);
  QNetworkReply* reply = nam_->get(req);
  reply_ = reply;
  connect(reply, &QNetworkReply::finished, this, [this, reply, gen, url] {
    reply->deleteLater();
    if (gen != info_generation_) return;
    if (reply->error() != QNetworkReply::NoError) {
      set_offline(reply->errorString());
      return;
    }
    const QByteArray bytes = reply->readAll();
    // Parse the (multi-megabyte) object_info off the UI thread.
    auto parsed = std::make_shared<ObjectInfo>();
    auto ok = std::make_shared<bool>(false);
    QThread* worker = QThread::create([bytes, parsed, ok] {
      std::string err;
      *ok = parse_object_info(bytes.toStdString(), parsed.get(), &err);
    });
    workers_.append(worker);
    connect(worker, &QThread::finished, this, [this, worker, parsed, ok, gen, url] {
      workers_.removeAll(worker);
      worker->deleteLater();
      if (gen != info_generation_) return;
      if (!*ok || parsed->empty()) {
        set_offline(tr("object_info unreadable"));
        return;
      }
      apply_object_info(parsed, url);
    });
    worker->start();
  });
}

bool ResearchGraphEditor::set_object_info_json(const QByteArray& json, QString* error) {
  auto parsed = std::make_shared<ObjectInfo>();
  std::string err;
  if (!parse_object_info(json.toStdString(), parsed.get(), &err)) {
    if (error) *error = qs(err);
    return false;
  }
  ++info_generation_;
  apply_object_info(parsed, tr("supplied JSON"));
  return true;
}

}  // namespace rp::dashboard::research_graphs
