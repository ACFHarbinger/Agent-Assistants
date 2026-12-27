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
#include "ui/theme/theme_metrics.hpp"





namespace rp::dashboard::research_graphs {
using namespace detail_research_graph_editor;



// ---------------------------------------------------------------------------
// Editor
// ---------------------------------------------------------------------------
ResearchGraphEditor::ResearchGraphEditor(QWidget* parent, bool fetch_object_info) : QWidget(parent) {
  setObjectName(QStringLiteral("researchGraphEditor"));
  workflows_dir_ = default_workflows_dir();
  nam_ = new QNetworkAccessManager(this);
  build_ui();
  if (fetch_object_info) {
    reload_object_info();
  } else {
    set_info_status(kOfflineText);
  }
}

ResearchGraphEditor::~ResearchGraphEditor() {
  // Children die after this body; a selected item emits selectionChanged
  // when the scene clears, and form editors must not commit into a dying
  // editor.
  rebuilding_form_ = true;
  loaded_ = false;
  if (scene_) {
    QObject::disconnect(scene_, nullptr, this, nullptr);
    delete scene_;
    scene_ = nullptr;
  }
  ++info_generation_;
  if (reply_) reply_->abort();
  for (QThread* t : workers_) {
    t->wait();
    delete t;
  }
  workers_.clear();
}

QString ResearchGraphEditor::default_workflows_dir() const {
  std::filesystem::path exe;
  if (QCoreApplication::instance()) exe = ss(QCoreApplication::applicationFilePath());
  std::error_code ec;
  const auto root = resolve_host_root(resolve_repo_root(std::filesystem::current_path(ec), exe));
  if (!root.empty()) {
    // Where the host keeps its workflows since it moved them, then where a host that has not keeps them.
    const std::filesystem::path places[] = {root / "generation" / "output" / "workflows",
                                            root / "pipeline" / "data" / "comfyui" / "workflows"};
    for (const auto& dir : places) {
      if (std::filesystem::is_directory(dir, ec)) return qs(dir.string());
    }
  }
  return QDir::homePath();
}

QString ResearchGraphEditor::object_info_base_url() const {
  QString base = qEnvironmentVariable("COMFYUI_URL").trimmed();
  if (base.isEmpty()) base = QStringLiteral("http://127.0.0.1:8188");
  while (base.endsWith('/')) base.chop(1);
  return base;
}

void ResearchGraphEditor::build_ui() {
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  auto* bar = new QToolBar(this);
  bar->setObjectName(QStringLiteral("researchGraphToolbar"));
  bar->setToolButtonStyle(Qt::ToolButtonTextOnly);
  auto* open = bar->addAction(tr("Open…"));
  open->setObjectName(QStringLiteral("actionOpen"));
  open->setShortcut(QKeySequence::Open);
  open->setShortcutContext(Qt::WidgetWithChildrenShortcut);
  save_action_ = bar->addAction(tr("Save As…"));
  save_action_->setObjectName(QStringLiteral("actionSaveAs"));
  save_action_->setShortcut(QKeySequence::SaveAs);
  save_action_->setShortcutContext(Qt::WidgetWithChildrenShortcut);
  save_action_->setEnabled(false);
  bar->addSeparator();
  auto* validate = bar->addAction(tr("Validate"));
  validate->setObjectName(QStringLiteral("actionValidate"));
  auto* reload = bar->addAction(tr("Reload object_info"));
  reload->setObjectName(QStringLiteral("actionReloadObjectInfo"));
  auto* fit = bar->addAction(tr("Fit"));
  fit->setObjectName(QStringLiteral("actionFit"));
  fit->setShortcut(QKeySequence(Qt::Key_F));
  fit->setShortcutContext(Qt::WidgetWithChildrenShortcut);
  addActions({open, save_action_, fit});
  bar->addSeparator();
  file_label_ = new QLabel(tr("No workflow open"), bar);
  file_label_->setObjectName(QStringLiteral("researchGraphFile"));
  file_label_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  bar->addWidget(file_label_);
  root->addWidget(bar);

  connect(open, &QAction::triggered, this, &ResearchGraphEditor::on_open);
  connect(save_action_, &QAction::triggered, this, &ResearchGraphEditor::on_save_as);
  connect(validate, &QAction::triggered, this, [this] {
    validate_now();
    if (tabs_) tabs_->setCurrentIndex(0);
    if (!loaded_) set_status(tr("Nothing to validate"));
  });
  connect(reload, &QAction::triggered, this, &ResearchGraphEditor::reload_object_info);
  connect(fit, &QAction::triggered, this, &ResearchGraphEditor::fit_to_view);

  auto* split = new QSplitter(Qt::Horizontal, this);
  scene_ = new QGraphicsScene(this);
  view_ = new GraphCanvasView(scene_, split);
  split->addWidget(view_);
  connect(scene_, &QGraphicsScene::selectionChanged, this, &ResearchGraphEditor::on_selection_changed);

  auto* side = new QSplitter(Qt::Vertical, split);
  form_scroll_ = new QScrollArea(side);
  form_scroll_->setObjectName(QStringLiteral("researchGraphForm"));
  form_scroll_->setWidgetResizable(true);
  side->addWidget(form_scroll_);
  tabs_ = new QTabWidget(side);
  issues_list_ = new QListWidget(tabs_);
  issues_list_->setObjectName(QStringLiteral("researchGraphIssues"));
  changes_list_ = new QListWidget(tabs_);
  changes_list_->setObjectName(QStringLiteral("researchGraphChanges"));
  tabs_->addTab(issues_list_, tr("Issues"));
  tabs_->addTab(changes_list_, tr("Changes"));
  side->addWidget(tabs_);
  side->setStretchFactor(0, 3);
  side->setStretchFactor(1, 2);
  side->setSizes({520, 240});
  side->setMinimumWidth(300);
  side->setMaximumWidth(560);
  split->addWidget(side);
  split->setStretchFactor(0, 1);
  split->setStretchFactor(1, 0);
  split->setCollapsible(0, false);
  split->setSizes({900, 380});
  root->addWidget(split, 1);

  auto jump = [this](QListWidgetItem* item) {
    const QString id = item ? item->data(Qt::UserRole).toString() : QString();
    if (!id.isEmpty()) select_node(id);
  };
  connect(issues_list_, &QListWidget::itemActivated, this, jump);
  connect(changes_list_, &QListWidget::itemActivated, this, jump);

  // Legend + status line.
  auto* foot = new QWidget(this);
  auto* fl = new QHBoxLayout(foot);
  ui::theme_gaps(foot, fl, nullptr, {"space_md", "3"});
  QString legend;
  for (NodeCategory c : {NodeCategory::Loader, NodeCategory::Conditioning, NodeCategory::Sampling,
                         NodeCategory::LatentImage, NodeCategory::Adapter, NodeCategory::Output}) {
    legend += QStringLiteral("<span style='color:%1'>■</span> %2&nbsp;&nbsp;")
                  .arg(category_color(c).name(), QString::fromLatin1(category_name(c)));
  }
  auto* legend_label = new QLabel(legend, foot);
  legend_label->setTextFormat(Qt::RichText);
  fl->addWidget(legend_label);
  fl->addStretch(1);
  status_label_ = new QLabel(foot);
  status_label_->setObjectName(QStringLiteral("researchGraphStatus"));
  fl->addWidget(status_label_);
  info_label_ = new QLabel(foot);
  info_label_->setObjectName(QStringLiteral("researchGraphObjectInfo"));
  fl->addWidget(info_label_);
  root->addWidget(foot);

  rebuild_form();
  set_status(tr("Open an API-format workflow (Save (API Format) in ComfyUI)."));
}

QWidget* ResearchGraphEditor::form_widget() const { return form_scroll_ ? form_scroll_->widget() : nullptr; }

QString ResearchGraphEditor::status_text() const { return status_label_ ? status_label_->text() : QString(); }
QString ResearchGraphEditor::object_info_status_text() const { return info_label_ ? info_label_->text() : QString(); }

void ResearchGraphEditor::set_status(const QString& text, bool error) {
  if (!status_label_) return;
  status_label_->setText(text);
  ui::set_label_tone(status_label_, error ? "error" : "");
}

void ResearchGraphEditor::set_info_status(const QString& text) {
  if (info_label_) info_label_->setText(text);
}

// --- files -----------------------------------------------------------------
bool ResearchGraphEditor::open_json(const QByteArray& bytes, const QString& display_name) {
  Workflow wf;
  std::string perr;
  if (!parse_workflow(bytes.toStdString(), &wf, &perr)) {
    set_status(QStringLiteral("%1: %2").arg(display_name, qs(perr)), true);
    return false;
  }
  workflow_ = std::move(wf);
  workflow_.apply_categories(info_available_ ? &info_ : nullptr);
  loaded_ = true;
  // No file behind it: Save As suggests <workflows dir>/<display name>.edited.json.
  opened_path_ = QDir(workflows_dir_).filePath(QFileInfo(display_name).fileName());
  selected_id_.clear();
  file_label_->setText(display_name);
  file_label_->setToolTip(tr("Loaded from the control server; not saved yet"));
  save_action_->setEnabled(true);
  rebuild_scene();
  rebuild_form();
  refresh_issues();
  refresh_changes();
  fit_to_view();
  set_status(tr("Opened %1 — %2 nodes").arg(display_name, QString::number(workflow_.nodes().size())));
  return true;
}

}  // namespace rp::dashboard::research_graphs
