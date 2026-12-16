#include "overview_screen.hpp"

#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLayout>
#include <QScrollArea>
#include <QShortcut>
#include <QStyle>
#include <QTime>

#include <algorithm>
#include <vector>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::overview {

namespace {

class FlowLayout final : public QLayout {
 public:
  explicit FlowLayout(int h_spacing = 6, int v_spacing = 6, QWidget* parent = nullptr)
      : QLayout(parent), h_space_(h_spacing), v_space_(v_spacing) {}

  ~FlowLayout() override {
    for (QLayoutItem* item : items_) delete item;
    items_.clear();
  }

  void addItem(QLayoutItem* item) override { items_.push_back(item); }
  Qt::Orientations expandingDirections() const override { return {}; }
  bool hasHeightForWidth() const override { return true; }

  int heightForWidth(int width) const override {
    return do_layout(QRect(0, 0, width, 0), true);
  }

  int count() const override { return static_cast<int>(items_.size()); }

  QLayoutItem* itemAt(int index) const override {
    if (index < 0 || index >= static_cast<int>(items_.size())) return nullptr;
    return items_[static_cast<size_t>(index)];
  }

  QLayoutItem* takeAt(int index) override {
    if (index < 0 || index >= static_cast<int>(items_.size())) return nullptr;
    QLayoutItem* item = items_[static_cast<size_t>(index)];
    items_.erase(items_.begin() + index);
    return item;
  }

  QSize minimumSize() const override {
    QSize size;
    for (const QLayoutItem* item : items_) {
      size = size.expandedTo(item->minimumSize());
    }
    const QMargins m = contentsMargins();
    size += QSize(m.left() + m.right(), m.top() + m.bottom());
    return size;
  }

  QSize sizeHint() const override { return minimumSize(); }

  void setGeometry(const QRect& rect) override {
    QLayout::setGeometry(rect);
    do_layout(rect, false);
  }

 private:
  int do_layout(const QRect& rect, bool test_only) const {
    const QMargins m = contentsMargins();
    const QRect effective = rect.adjusted(m.left(), m.top(), -m.right(), -m.bottom());
    int x = effective.x();
    int y = effective.y();
    int line_height = 0;

    for (QLayoutItem* item : items_) {
      const QSize hint = item->sizeHint();
      int next_x = x + hint.width() + h_space_;
      if (next_x - h_space_ > effective.right() && line_height > 0) {
        x = effective.x();
        y += line_height + v_space_;
        next_x = x + hint.width() + h_space_;
        line_height = 0;
      }
      if (!test_only) {
        item->setGeometry(QRect(QPoint(x, y), hint));
      }
      x = next_x;
      line_height = std::max(line_height, hint.height());
    }
    return y + line_height - rect.y() + m.bottom();
  }

  std::vector<QLayoutItem*> items_;
  int h_space_ = 6;
  int v_space_ = 6;
};

rp::dashboard::NavigationRequest parse_local_nav_uri(const std::string& raw) {
  rp::dashboard::NavigationRequest req;
  std::string s = raw;
  if (s.rfind("#/", 0) == 0) s.erase(0, 2);
  else if (!s.empty() && s[0] == '/') s.erase(0, 1);
  const size_t qpos = s.find('?');
  req.screen_id = (qpos == std::string::npos) ? s : s.substr(0, qpos);
  if (qpos != std::string::npos) {
    const std::string qs = s.substr(qpos + 1);
    size_t start = 0;
    while (start <= qs.size()) {
      size_t amp = qs.find('&', start);
      const std::string part =
          (amp == std::string::npos) ? qs.substr(start) : qs.substr(start, amp - start);
      if (!part.empty()) {
        size_t eq = part.find('=');
        if (eq == std::string::npos) req.params[part] = "";
        else req.params[part.substr(0, eq)] = part.substr(eq + 1);
      }
      if (amp == std::string::npos) break;
      start = amp + 1;
    }
  }
  return req;
}

}  // namespace

OverviewWidget::OverviewWidget(QWidget* parent) : QWidget(parent) {
  build_ui();
  render_data();
}

void OverviewWidget::build_ui() {
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);

  auto* scroll = new QScrollArea(this);
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  auto* host = new QWidget(scroll);
  auto* root = new QVBoxLayout(host);
  root->setContentsMargins(10, 10, 10, 10);
  root->setSpacing(10);

  auto* top = new QHBoxLayout();
  auto* subtitle = new QLabel("Home — pipeline health, review counters, and where to go next", host);
  subtitle->setObjectName("mutedLabel");
  subtitle->setWordWrap(true);
  top->addWidget(subtitle, 1);
  last_updated_label_ = new QLabel("Last updated: —", host);
  last_updated_label_->setObjectName("mutedLabel");
  top->addWidget(last_updated_label_);
  refresh_btn_ = new QPushButton("Refresh", host);
  refresh_btn_->setToolTip("Refresh overview (F5 / Ctrl+R)");
  top->addWidget(refresh_btn_);
  root->addLayout(top);

  keyboard_hint_ = new QLabel(QString::fromStdString(home_keyboard_hint()), host);
  keyboard_hint_->setObjectName("mutedLabel");
  keyboard_hint_->setWordWrap(true);
  root->addWidget(keyboard_hint_);

  auto* jumps = new FlowLayout(6, 6);
  jumps->setContentsMargins(0, 0, 0, 0);
  for (const auto& j : default_quick_jumps()) {
    auto* jb = new QPushButton(QString::fromStdString(j.label), host);
    const std::string uri = j.route_uri;
    connect(jb, &QPushButton::clicked, this, [this, uri]() { emit_nav(uri); });
    jumps->addWidget(jb);
    ++jump_count_;
  }
  root->addLayout(jumps);

  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  {
      auto* top_lay = qobject_cast<QVBoxLayout*>(layout());
      if (top_lay) top_lay->insertWidget(0, status_strip_);
  }
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload(); });
  error_label_ = new QLabel(host);
  error_label_->setStyleSheet("color: #eb3b5a;");
  error_label_->setWordWrap(true);
  error_label_->hide();
  root->addWidget(error_label_);

  // 8 summary stat cards (clickable), 4 per row so the last row is full.
  auto* stat_grid = new QGridLayout();
  stat_grid->setSpacing(10);
  auto make_stat = [&](int col, const QString& label, const QString& sub,
                       const std::string& route, QLabel*& out_val) -> QPushButton* {
    auto* btn = new QPushButton(host);
    btn->setObjectName("statCard");
    btn->setFlat(false);
    btn->setMinimumHeight(84);
    btn->setCursor(Qt::PointingHandCursor);
    auto* vl = new QVBoxLayout(btn);
    vl->setContentsMargins(12, 8, 12, 8);
    vl->setSpacing(2);
    auto* l1 = new QLabel(label, btn);
    l1->setObjectName("statCaption");
    l1->setWordWrap(true);
    out_val = new QLabel("0", btn);
    out_val->setObjectName("statValue");
    auto* l2 = new QLabel(sub, btn);
    l2->setObjectName("statSub");
    l2->setWordWrap(true);
    vl->addWidget(l1);
    vl->addWidget(out_val);
    vl->addWidget(l2);
    connect(btn, &QPushButton::clicked, this, [this, route]() { emit_nav(route); });
    stat_grid->addWidget(btn, col / 4, col % 4);
    return btn;
  };

  pending_card_ = make_stat(0, "Pending jobs", "Awaiting human review", "#/jobs", stat_pending_);
  ready_card_ = make_stat(1, "Ready for batch", "Probed & command ready", "#/jobs", stat_ready_);
  make_stat(2, "Kept assets", "Approved by overseer", "#/jobs", stat_kept_);
  make_stat(3, "Rejected", "Filtered out", "#/jobs", stat_rejected_);
  make_stat(4, "Curation sets", "Inbox / kept / rejected", "#/review", stat_sets_);
  make_stat(5, "Scratch drafts", "Unqueued prompt ideas", "#/library", stat_drafts_);
  make_stat(6, "Prompt files", "Checked-in recipes", "#/library", stat_prompts_);
  make_stat(7, "Workflows", "ComfyUI graphs on disk", "#/jobs", stat_workflows_);
  root->addLayout(stat_grid);

  // Two-column body: Pipeline checklist + Review queue bars.
  auto* cols = new QHBoxLayout();
  cols->setSpacing(10);

  auto* pipe_box = new QGroupBox("Pipeline", host);
  pipeline_layout_ = new QVBoxLayout(pipe_box);
  pipeline_layout_->setSpacing(6);
  cols->addWidget(pipe_box, 1);

  auto* queue_box = new QGroupBox("Review queue", host);
  auto* ql = new QVBoxLayout(queue_box);
  ql->setSpacing(8);
  queue_summary_label_ = new QLabel(queue_box);
  queue_summary_label_->setWordWrap(true);
  assets_summary_label_ = new QLabel(queue_box);
  assets_summary_label_->setWordWrap(true);
  ql->addWidget(queue_summary_label_);
  ql->addWidget(assets_summary_label_);

  auto make_bar = [&](const QString& label, QProgressBar*& out_bar) {
    auto* row = new QHBoxLayout();
    auto* lbl = new QLabel(label, queue_box);
    lbl->setFixedWidth(72);
    out_bar = new QProgressBar(queue_box);
    out_bar->setRange(0, 100);
    out_bar->setTextVisible(true);
    row->addWidget(lbl);
    row->addWidget(out_bar, 1);
    ql->addLayout(row);
  };
  make_bar("Pending", bar_pending_);
  make_bar("Ready", bar_ready_);
  make_bar("Kept", bar_kept_);
  make_bar("Rejected", bar_rejected_);

  auto* note = new QLabel(
      "Generation stays your run. Probe records a command. It does not start ComfyUI, "
      "and a model does not approve an image.",
      queue_box);
  note->setWordWrap(true);
  note->setObjectName("mutedLabel");
  ql->addWidget(note);
  models_label_ = new QLabel(queue_box);
  models_label_->setObjectName("mutedLabel");
  models_label_->setWordWrap(true);
  ql->addWidget(models_label_);
  ql->addStretch(1);

  cols->addWidget(queue_box, 1);
  root->addLayout(cols, 1);

  scroll->setWidget(host);
  outer->addWidget(scroll);

  auto* f5_sc = new QShortcut(QKeySequence(Qt::Key_F5), this);
  f5_sc->setContext(Qt::WidgetWithChildrenShortcut);
  connect(f5_sc, &QShortcut::activated, this, &OverviewWidget::reload);

  auto* ctrl_r_sc = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_R), this);
  ctrl_r_sc->setContext(Qt::WidgetWithChildrenShortcut);
  connect(ctrl_r_sc, &QShortcut::activated, this, &OverviewWidget::reload);

  connect(refresh_btn_, &QPushButton::clicked, this, &OverviewWidget::reload);
}

void OverviewWidget::set_navigate_callback(std::function<void(const std::string&)> cb) {
  navigate_cb_ = std::move(cb);
}

void OverviewWidget::emit_nav(const std::string& uri) {
  if (navigate_cb_) navigate_cb_(uri);
  emit navigate_requested(QString::fromStdString(uri));
}

void OverviewWidget::set_overview_data(const OverviewData& data) {
  data_ = data;
  error_label_->hide();
  if (last_updated_label_) {
    last_updated_label_->setText(
        QString("Last updated: %1").arg(QTime::currentTime().toString("HH:mm:ss")));
  }
  render_data();
  emit overview_loaded(data_.jobs.total(), static_cast<int>(data_.pipeline.size()));
}

void OverviewWidget::reload() {
  status_strip_->set_loading(QStringLiteral("Loading the overview…"));
  ++in_flight_;
  error_label_->hide();
  refresh_btn_->setEnabled(false);
  api_.get("/overview", [this](const rp::dashboard::ApiResponse& reply) {
    refresh_btn_->setEnabled(true);
    const QByteArray& body = reply.raw_body;
    const int status = reply.status;
    if (reply.ok) {
      OverviewData parsed;
      std::string err;
      if (parse_overview_json(std::string_view(body.constData(), body.size()), parsed, &err)) {
        set_overview_data(parsed);
        if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
      } else {
        in_flight_ = 0;
        status_strip_->set_error(QString::fromStdString(err));
        error_label_->setText(QString::fromStdString(err));
        error_label_->show();
        emit error_occurred(QString::fromStdString(err));
      }
    } else {
      const QString msg = status > 0 ? QString("HTTP %1: %2").arg(status).arg(reply.transport_error)
                                     : reply.transport_error;
      in_flight_ = 0;
      status_strip_->set_error(msg);
      error_label_->setText(msg);
      error_label_->show();
      emit error_occurred(msg);
    }
  });
}

QString OverviewWidget::keyboard_hint_text() const {
  return keyboard_hint_ ? keyboard_hint_->text() : QString();
}

QString OverviewWidget::last_updated_text() const {
  return last_updated_label_ ? last_updated_label_->text() : QString();
}

bool OverviewWidget::is_pending_card_emphasized() const {
  return pending_card_ && pending_card_->property("actionableActive").toBool();
}

bool OverviewWidget::is_ready_card_emphasized() const {
  return ready_card_ && ready_card_->property("actionableActive").toBool();
}

OverviewScreen::OverviewScreen(QWidget* parent) : widget_(new OverviewWidget(parent)) {}

rp::dashboard::ScreenDescriptor OverviewScreen::descriptor() const {
  return {"overview", "Overview", "Command & Telemetry",
          "Home: pipeline health, review counters, and where to go next"};
}

void OverviewScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  widget_->set_api_client(ctx.api);
  if (ctx.navigate) {
    widget_->set_navigate_callback([nav = ctx.navigate](const std::string& uri) {
      nav(parse_local_nav_uri(uri));
    });
  }
}

void OverviewScreen::on_activated(const rp::dashboard::NavigationRequest&) { widget_->reload(); }

std::vector<rp::dashboard::ScreenCommand> OverviewScreen::commands() {
  if (!widget_) return {};
  return {
      {"overview.refresh", "Refresh Overview", "Overview", "F5", "reload stats pipeline health",
       [this]() { if (widget_) widget_->reload(); }},
      {"overview.jump.tasks", "Go to Tasks", "Overview", "", "home jump tasks",
       [this]() { if (widget_) widget_->jump_to("#/tasks"); }},
      {"overview.jump.jobs", "Go to Job Queue", "Overview", "", "home jump jobs queue",
       [this]() { if (widget_) widget_->jump_to("#/jobs"); }},
  };
}

}  // namespace rp::dashboard::overview
