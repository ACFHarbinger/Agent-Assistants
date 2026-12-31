#include "bench_review_screen.hpp"

#include <QAbstractItemView>
#include <QColor>
#include <QFile>
#include <QFileDialog>
#include <QFontDatabase>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QPainter>
#include <QPaintEvent>
#include <QPen>
#include <QPolygonF>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

#include "core/json/json_lite.hpp"
#include "ui/frame/layout_store.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::bench_review {

namespace {

QString qs(const std::string& s) { return QString::fromStdString(s); }

QString outcome_badge_text(LockOutcome outcome, int picked, int planted) {
  switch (outcome) {
    case LockOutcome::ExactLineHit:
      return QStringLiteral("Exact Hit — Line #%1").arg(planted);
    case LockOutcome::HunkHit:
      return QStringLiteral("Hunk Hit — Picked #%1 (Planted #%2)").arg(picked).arg(planted);
    case LockOutcome::Missed:
      return QStringLiteral("Missed — Picked #%1 (Planted #%2)").arg(picked).arg(planted);
  }
  return QStringLiteral("Missed");
}

const char* outcome_pill_tone(LockOutcome outcome) {
  switch (outcome) {
    case LockOutcome::ExactLineHit:
      return "ok";
    case LockOutcome::HunkHit:
      return "info";
    case LockOutcome::Missed:
      return "error";
  }
  return "muted";
}

QString outcome_short_tag(LockOutcome outcome) {
  switch (outcome) {
    case LockOutcome::ExactLineHit:
      return QStringLiteral("HIT");
    case LockOutcome::HunkHit:
      return QStringLiteral("HUNK");
    case LockOutcome::Missed:
      return QStringLiteral("MISS");
  }
  return QStringLiteral("MISS");
}

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
QString encode_query(const QString& path, const std::vector<std::pair<QString, QString>>& pairs) {
  QUrl url(path);
  QString query;
  for (size_t i = 0; i < pairs.size(); ++i) {
    if (i) query += QLatin1Char('&');
    query += QString::fromUtf8(QUrl::toPercentEncoding(pairs[i].first));
    query += QLatin1Char('=');
    query += QString::fromUtf8(QUrl::toPercentEncoding(pairs[i].second));
  }
  url.setQuery(query);
  return url.toString(QUrl::FullyEncoded);
}
#endif

}  // namespace

class TrendChart : public QWidget {
 public:
  explicit TrendChart(QWidget* parent = nullptr) : QWidget(parent) {
    setMinimumHeight(140);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  }

  void set_series(const std::vector<TrendPoint>& dev, const std::vector<TrendPoint>& ev) {
    dev_ = dev;
    eval_ = ev;
    update();
  }

 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.fillRect(rect(), ui::theme_color(this, QStringLiteral("surface_alt")));
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setFont(ui::theme_font(this, QStringLiteral("fs_caption")));
    const QColor ok_col = ui::theme_color(this, QStringLiteral("ok"));
    const QColor info_col = ui::theme_color(this, QStringLiteral("info"));
    const QColor muted_col = ui::theme_color(this, QStringLiteral("muted"));
    draw_line(p, dev_, ok_col);
    draw_line(p, eval_, info_col);
    const int pad = ui::theme_px(this, QStringLiteral("space_md"));
    const int top_y = pad + ui::theme_px(this, QStringLiteral("fs_caption"));
    p.setPen(muted_col);
    p.drawText(pad, top_y, QStringLiteral("DEV"));
    p.setPen(info_col);
    p.drawText(pad * 6, top_y, QStringLiteral("EVAL"));
  }

 private:
  void draw_line(QPainter& p, const std::vector<TrendPoint>& pts, const QColor& color) {
    if (pts.size() < 2) return;
    double lo = pts[0].value, hi = pts[0].value;
    for (const auto& pt : pts) {
      lo = std::min(lo, pt.value);
      hi = std::max(hi, pt.value);
    }
    if (hi - lo < 1e-9) {
      hi += 0.01;
      lo -= 0.01;
    }
    const int n = static_cast<int>(pts.size());
    const int margin = ui::theme_px(this, QStringLiteral("space_xl"));
    const int top_margin = ui::theme_px(this, QStringLiteral("space_xxxl"));
    const QRect r = rect().adjusted(margin, top_margin, -margin, -margin);
    QPolygonF poly;
    for (int i = 0; i < n; ++i) {
      const double x = r.left() + (r.width() * i) / static_cast<double>(n - 1);
      const double y = r.bottom() - (pts[static_cast<size_t>(i)].value - lo) / (hi - lo) * r.height();
      poly << QPointF(x, y);
    }
    p.setPen(QPen(color, 2));
    p.drawPolyline(poly);
  }

  std::vector<TrendPoint> dev_;
  std::vector<TrendPoint> eval_;
};

BenchReviewWidget::BenchReviewWidget(QWidget* parent) : QWidget(parent) {
  build_ui();
  restore_drill_state();
  populate_drill_combo();
  render_current_drill();
}

void BenchReviewWidget::build_ui() {
  auto* root = new QVBoxLayout(this);
  ui::theme_gaps(this, root, "space_md", {"space_md"});

  auto* mode_bar = new QFrame(this);
  ui::set_style_property(mode_bar, "bar", QStringLiteral("compact"));
  auto* mode_layout = new QHBoxLayout(mode_bar);
  ui::theme_gaps(mode_bar, mode_layout, "space_sm", {"space_md", "space_xs"});

  auto* mode_label = new QLabel(QStringLiteral("Bench Review"), mode_bar);
  ui::set_text_role(mode_label, "section");
  mode_layout->addWidget(mode_label);

  runs_mode_btn_ = new QPushButton(QStringLiteral("Run Benchmarks"), mode_bar);
  runs_mode_btn_->setCheckable(true);
  ui::set_style_property(runs_mode_btn_, "role", QStringLiteral("toggle"));

  drill_mode_btn_ = new QPushButton(QStringLiteral("Bug-Spotting Drill"), mode_bar);
  drill_mode_btn_->setCheckable(true);
  ui::set_style_property(drill_mode_btn_, "role", QStringLiteral("toggle"));

  mode_group_ = new QButtonGroup(this);
  mode_group_->setExclusive(true);
  mode_group_->addButton(runs_mode_btn_, static_cast<int>(Mode::Runs));
  mode_group_->addButton(drill_mode_btn_, static_cast<int>(Mode::BugSpot));

  mode_layout->addWidget(runs_mode_btn_);
  mode_layout->addWidget(drill_mode_btn_);
  mode_layout->addStretch();
  root->addWidget(mode_bar);

  mode_stack_ = new QStackedWidget(this);
  mode_stack_->addWidget(build_runs_page());
  mode_stack_->addWidget(build_bug_spot_page());
  root->addWidget(mode_stack_, 1);

  connect(mode_group_, &QButtonGroup::idClicked, this, [this](int id) {
    mode_stack_->setCurrentIndex(id);
  });
  set_mode(Mode::Runs);
}

QWidget* BenchReviewWidget::build_runs_page() {
  auto* page = new QWidget(this);
  auto* layout = new QVBoxLayout(page);
  ui::theme_gaps(page, layout, "space_md", {"0"});

  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(page);
  layout->addWidget(status_strip_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload(); });

  auto* top = new QHBoxLayout();
  ui::theme_gaps(page, top, "space_sm");
  metric_ = new QComboBox(page);
  base_ = new QComboBox(page);
  auto* reload_btn = new QPushButton(QStringLiteral("Reload"), page);
  connect(reload_btn, &QPushButton::clicked, this, [this] { reload(); });
  connect(metric_, &QComboBox::currentTextChanged, this, [this](const QString&) { request_trends(); });
  connect(base_, &QComboBox::currentTextChanged, this, [this](const QString&) { request_deltas(); });
  top->addWidget(new QLabel(QStringLiteral("Metric"), page));
  top->addWidget(metric_);
  top->addWidget(new QLabel(QStringLiteral("Base"), page));
  top->addWidget(base_);
  top->addWidget(reload_btn);
  top->addStretch();
  layout->addLayout(top);

  auto* split = new QSplitter(Qt::Horizontal, page);
  run_table_ = new QTableWidget(0, 5, page);
  run_table_->setHorizontalHeaderLabels(
      {QStringLiteral("Run"), QStringLiteral("DEV"), QStringLiteral("EVAL"),
       QStringLiteral("Sheets"), QStringLiteral("Base")});
  run_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  run_table_->setSelectionMode(QAbstractItemView::SingleSelection);
  run_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  run_table_->horizontalHeader()->setStretchLastSection(true);
  connect(run_table_, &QTableWidget::itemSelectionChanged, this, [this] { on_run_selected(); });
  split->addWidget(run_table_);

  tabs_ = new QTabWidget(page);
  auto* trend_page = new QWidget(tabs_);
  auto* trend_layout = new QVBoxLayout(trend_page);
  ui::theme_gaps(trend_page, trend_layout, "space_sm", {"space_sm"});
  chart_ = new TrendChart(trend_page);
  trend_table_ = new QTableWidget(0, 4, trend_page);
  trend_table_->setHorizontalHeaderLabels(
      {QStringLiteral("Run"), QStringLiteral("Split"), QStringLiteral("Value"), QStringLiteral("Order")});
  trend_table_->horizontalHeader()->setStretchLastSection(true);
  trend_layout->addWidget(chart_);
  trend_layout->addWidget(trend_table_);
  tabs_->addTab(trend_page, QStringLiteral("Trends"));

  delta_table_ = new QTableWidget(0, 6, tabs_);
  delta_table_->setHorizontalHeaderLabels(
      {QStringLiteral("Split"), QStringLiteral("Shot"), QStringLiteral("File"), QStringLiteral("Run"),
       QStringLiteral("Base"), QStringLiteral("Δ dino_cos")});
  delta_table_->horizontalHeader()->setStretchLastSection(true);
  tabs_->addTab(delta_table_, QStringLiteral("dino_cos deltas"));

  auto* sheet_page = new QWidget(tabs_);
  auto* sheet_layout = new QHBoxLayout(sheet_page);
  ui::theme_gaps(sheet_page, sheet_layout, "space_sm", {"space_sm"});
  sheet_list_ = new QListWidget(sheet_page);
  sheet_view_ = new QLabel(sheet_page);
  sheet_view_->setAlignment(Qt::AlignCenter);
  sheet_view_->setMinimumSize(320, 180);
  ui::set_style_property(sheet_view_, "imageWell", QStringLiteral("empty"));
  sheet_view_->setText(QStringLiteral("Select a sheet"));
  connect(sheet_list_, &QListWidget::currentTextChanged, this,
          [this](const QString& file) { if (!file.isEmpty()) request_sheet(file); });
  sheet_layout->addWidget(sheet_list_, 1);
  sheet_layout->addWidget(sheet_view_, 3);
  tabs_->addTab(sheet_page, QStringLiteral("Sheets"));

  split->addWidget(tabs_);
  split->setStretchFactor(0, 1);
  split->setStretchFactor(1, 2);
  layout->addWidget(split);
  return page;
}

QWidget* BenchReviewWidget::build_bug_spot_page() {
  auto* page = new QWidget(this);
  auto* root = new QVBoxLayout(page);
  ui::theme_gaps(page, root, "space_md", {"0"});

  // Top drill toolbar: selector, custom JSON loader, score pill
  auto* top_bar = new QFrame(page);
  ui::set_style_property(top_bar, "bar", QStringLiteral("compact"));
  auto* top_layout = new QHBoxLayout(top_bar);
  ui::theme_gaps(top_bar, top_layout, "space_sm", {"space_md", "space_xs"});

  auto* drill_lbl = new QLabel(QStringLiteral("Drill"), top_bar);
  ui::set_text_role(drill_lbl, "section");
  drill_combo_ = new QComboBox(top_bar);
  drill_combo_->setMinimumWidth(240);
  drill_combo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

  auto* load_json_btn = new QPushButton(QStringLiteral("Load Drill JSON…"), top_bar);
  ui::set_style_property(load_json_btn, "role", QStringLiteral("secondary"));

  score_pill_ = new QLabel(top_bar);
  ui::set_chip_tone(score_pill_, "muted");

  top_layout->addWidget(drill_lbl);
  top_layout->addWidget(drill_combo_, 1);
  top_layout->addWidget(load_json_btn);
  top_layout->addWidget(score_pill_);
  root->addWidget(top_bar);

  drill_load_status_ = new QLabel(page);
  drill_load_status_->setWordWrap(true);
  drill_load_status_->hide();
  root->addWidget(drill_load_status_);

  // Main splitter: left = diff context + unified diff table, right = scrollable attempt & reveal
  drill_split_ = new QSplitter(Qt::Horizontal, page);
  drill_split_->setChildrenCollapsible(false);

  // Left pane: Diff context card + line-by-line diff table
  auto* left_pane = new QWidget(drill_split_);
  auto* left_layout = new QVBoxLayout(left_pane);
  ui::theme_gaps(left_pane, left_layout, "space_sm", {"0"});

  auto* context_card = new QFrame(left_pane);
  ui::set_style_property(context_card, "card", true);
  auto* context_layout = new QVBoxLayout(context_card);
  ui::theme_gaps(context_card, context_layout, "space_xs", {"space_md", "space_sm"});

  drill_title_label_ = new QLabel(context_card);
  ui::set_text_role(drill_title_label_, "title");
  ui::set_on_surface(drill_title_label_);
  drill_title_label_->setWordWrap(true);

  drill_meta_label_ = new QLabel(context_card);
  ui::set_caption(drill_meta_label_, "secondary");
  ui::set_on_surface(drill_meta_label_);
  drill_meta_label_->setWordWrap(true);

  drill_summary_label_ = new QLabel(context_card);
  ui::set_label_tone(drill_summary_label_, "secondary");
  ui::set_on_surface(drill_summary_label_);
  drill_summary_label_->setWordWrap(true);

  context_layout->addWidget(drill_title_label_);
  context_layout->addWidget(drill_meta_label_);
  context_layout->addWidget(drill_summary_label_);
  left_layout->addWidget(context_card);

  diff_table_ = new QTableWidget(0, 3, left_pane);
  diff_table_->setHorizontalHeaderLabels(
      {QStringLiteral("Diff #"), QStringLiteral("File #"), QStringLiteral("Unified Diff")});
  diff_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  diff_table_->setSelectionMode(QAbstractItemView::SingleSelection);
  diff_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  diff_table_->verticalHeader()->setVisible(false);
  diff_table_->setWordWrap(false);
  diff_table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
  diff_table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  diff_table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
  diff_table_->horizontalHeader()->setStretchLastSection(true);
  diff_table_->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
  diff_table_->setMinimumWidth(340);
  left_layout->addWidget(diff_table_, 1);

  // Right pane inside QScrollArea so 1280x800 never clips buttons or reveal columns
  auto* right_scroll = new QScrollArea(drill_split_);
  right_scroll->setWidgetResizable(true);
  right_scroll->setFrameShape(QFrame::NoFrame);
  right_scroll->setMinimumWidth(320);

  auto* right_host = new QWidget(right_scroll);
  auto* right_layout = new QVBoxLayout(right_host);
  ui::theme_gaps(right_host, right_layout, "space_md", {"0"});

  // Card 1: Cross's inspection & lock action
  auto* attempt_card = new QFrame(right_host);
  ui::set_style_property(attempt_card, "card", true);
  auto* attempt_layout = new QVBoxLayout(attempt_card);
  ui::theme_gaps(attempt_card, attempt_layout, "space_sm", {"space_md", "space_sm"});

  auto* attempt_heading = new QLabel(QStringLiteral("Your Inspection"), attempt_card);
  ui::set_text_role(attempt_heading, "section");
  ui::set_on_surface(attempt_heading);
  attempt_layout->addWidget(attempt_heading);

  auto* line_row = new QHBoxLayout();
  ui::theme_gaps(attempt_card, line_row, "space_sm");
  auto* line_lbl = new QLabel(QStringLiteral("Suspect diff line #"), attempt_card);
  ui::set_on_surface(line_lbl);
  suspect_line_spin_ = new QSpinBox(attempt_card);
  suspect_line_spin_->setMinimum(1);
  suspect_line_spin_->setMaximum(1);
  suspect_preview_label_ = new QLabel(attempt_card);
  ui::set_caption(suspect_preview_label_, "muted");
  ui::set_on_surface(suspect_preview_label_);
  suspect_preview_label_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  line_row->addWidget(line_lbl);
  line_row->addWidget(suspect_line_spin_);
  line_row->addWidget(suspect_preview_label_, 1);
  attempt_layout->addLayout(line_row);

  auto* diag_lbl = new QLabel(QStringLiteral("Diagnosis & fix note (required to reveal)"), attempt_card);
  ui::set_caption(diag_lbl, "secondary");
  ui::set_on_surface(diag_lbl);
  attempt_layout->addWidget(diag_lbl);

  diagnosis_edit_ = new QPlainTextEdit(attempt_card);
  diagnosis_edit_->setPlaceholderText(
      QStringLiteral("Identify the bug on the suspect line, why it fails, and how to fix it..."));
  diagnosis_edit_->setMinimumHeight(96);
  diagnosis_edit_->setMaximumHeight(160);
  attempt_layout->addWidget(diagnosis_edit_);

  attempt_hint_label_ = new QLabel(attempt_card);
  ui::set_caption(attempt_hint_label_, "muted");
  ui::set_on_surface(attempt_hint_label_);
  attempt_hint_label_->setWordWrap(true);
  attempt_layout->addWidget(attempt_hint_label_);

  auto* action_row = new QHBoxLayout();
  ui::theme_gaps(attempt_card, action_row, "space_sm");
  lock_btn_ = new QPushButton(QStringLiteral("Lock Attempt && Reveal"), attempt_card);
  ui::set_style_property(lock_btn_, "role", QStringLiteral("primary"));
  reset_btn_ = new QPushButton(QStringLiteral("Reset"), attempt_card);
  ui::set_style_property(reset_btn_, "role", QStringLiteral("secondary"));
  next_btn_ = new QPushButton(QStringLiteral("Next Drill"), attempt_card);
  ui::set_style_property(next_btn_, "role", QStringLiteral("secondary"));
  action_row->addWidget(lock_btn_);
  action_row->addWidget(reset_btn_);
  action_row->addWidget(next_btn_);
  action_row->addStretch();
  attempt_layout->addLayout(action_row);

  right_layout->addWidget(attempt_card);

  // Card 2: Reveal & comparison (strictly hidden until locked)
  auto* reveal_card = new QFrame(right_host);
  ui::set_style_property(reveal_card, "card", true);
  auto* reveal_layout = new QVBoxLayout(reveal_card);
  ui::theme_gaps(reveal_card, reveal_layout, "space_sm", {"space_md", "space_sm"});

  auto* reveal_header = new QHBoxLayout();
  ui::theme_gaps(reveal_card, reveal_header, "space_sm");
  auto* reveal_heading = new QLabel(QStringLiteral("Planted Defect Reveal"), reveal_card);
  ui::set_text_role(reveal_heading, "section");
  ui::set_on_surface(reveal_heading);
  reveal_status_pill_ = new QLabel(reveal_card);
  reveal_header->addWidget(reveal_heading);
  reveal_header->addStretch();
  reveal_header->addWidget(reveal_status_pill_);
  reveal_layout->addLayout(reveal_header);

  reveal_locked_notice_ = new QLabel(
      QStringLiteral("Locked: pick a suspect diff line and write your diagnosis above to unlock."),
      reveal_card);
  ui::set_label_tone(reveal_locked_notice_, "muted");
  ui::set_on_surface(reveal_locked_notice_);
  reveal_locked_notice_->setWordWrap(true);
  reveal_layout->addWidget(reveal_locked_notice_);

  reveal_compare_row_ = new QWidget(reveal_card);
  auto* compare_layout = new QHBoxLayout(reveal_compare_row_);
  ui::theme_gaps(reveal_compare_row_, compare_layout, "space_sm", {"0"});

  reveal_yours_label_ = new QLabel(reveal_compare_row_);
  ui::set_boxed_tone(reveal_yours_label_, "secondary");
  reveal_yours_label_->setWordWrap(true);
  reveal_yours_label_->setAlignment(Qt::AlignTop | Qt::AlignLeft);

  reveal_agent_label_ = new QLabel(reveal_compare_row_);
  ui::set_boxed_tone(reveal_agent_label_, "info");
  reveal_agent_label_->setWordWrap(true);
  reveal_agent_label_->setAlignment(Qt::AlignTop | Qt::AlignLeft);

  compare_layout->addWidget(reveal_yours_label_, 1);
  compare_layout->addWidget(reveal_agent_label_, 1);
  reveal_compare_row_->hide();
  reveal_layout->addWidget(reveal_compare_row_);

  right_layout->addWidget(reveal_card);
  right_layout->addStretch();
  right_scroll->setWidget(right_host);

  drill_split_->addWidget(left_pane);
  drill_split_->addWidget(right_scroll);
  drill_split_->setStretchFactor(0, 3);
  drill_split_->setStretchFactor(1, 2);
  root->addWidget(drill_split_, 1);

  connect(drill_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this,
          [this](int) { render_current_drill(); });
  connect(load_json_btn, &QPushButton::clicked, this,
          [this] { on_load_custom_json_clicked(); });
  connect(diff_table_, &QTableWidget::currentCellChanged, this,
          [this](int row, int, int, int) {
            if (row < 0 || row >= static_cast<int>(current_diff_lines_.size())) return;
            const QSignalBlocker block(suspect_line_spin_);
            suspect_line_spin_->setValue(current_diff_lines_[static_cast<size_t>(row)].line_number);
            update_selected_line_preview();
            update_lock_button_state();
          });
  connect(suspect_line_spin_, qOverload<int>(&QSpinBox::valueChanged), this, [this](int line) {
    const int row = line - 1;
    if (row >= 0 && row < diff_table_->rowCount()) {
      const QSignalBlocker block(diff_table_);
      diff_table_->selectRow(row);
    }
    update_selected_line_preview();
    update_lock_button_state();
  });
  connect(diagnosis_edit_, &QPlainTextEdit::textChanged, this, [this] { update_lock_button_state(); });
  connect(lock_btn_, &QPushButton::clicked, this, [this] { lock_current_attempt(); });
  connect(reset_btn_, &QPushButton::clicked, this, [this] { reset_current_drill(); });
  connect(next_btn_, &QPushButton::clicked, this, [this] {
    if (drill_combo_->count() <= 1) return;
    const int next = (drill_combo_->currentIndex() + 1) % drill_combo_->count();
    drill_combo_->setCurrentIndex(next);
  });

  return page;
}

BenchReviewWidget::Mode BenchReviewWidget::mode() const {
  return mode_stack_->currentIndex() == static_cast<int>(Mode::BugSpot) ? Mode::BugSpot : Mode::Runs;
}

void BenchReviewWidget::set_mode(Mode m) {
  const int idx = static_cast<int>(m);
  mode_stack_->setCurrentIndex(idx);
  if (auto* btn = mode_group_->button(idx)) btn->setChecked(true);
}

void BenchReviewWidget::set_api(ApiClient* api) { api_ = api; }

void BenchReviewWidget::reload() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  status_strip_->set_loading(QStringLiteral("Loading runs…"));
  ++in_flight_;
  api_->get_json(QStringLiteral("/bench-review/runs"), [this](const ApiResponse& resp) {
    if (!resp.ok) {
      in_flight_ = 0;
      status_strip_->set_error(resp.error.isEmpty() ? QStringLiteral("Cannot reach the control server")
                                                    : resp.error);
      return;
    }
    json_lite::Value root;
    if (!json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
      status_strip_->set_error(QStringLiteral("Invalid runs JSON"));
      return;
    }
    RunList list;
    if (!parse_run_list(root, list)) {
      status_strip_->set_error(QStringLiteral("Unexpected runs payload"));
      return;
    }
    if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
    set_runs(list);
    if (list.runs.empty()) {
      status_strip_->set_empty(QStringLiteral("No scored runs"),
                               QStringLiteral("Style-lab folders live under temp/ref-frames/runs/."));
    }
  });
#endif
}

void BenchReviewWidget::set_runs(const RunList& list) {
  runs_ = list;
  const QString keep_metric = metric_->currentText();
  const QString keep_base = base_->currentText();
  metric_->blockSignals(true);
  base_->blockSignals(true);
  metric_->clear();
  base_->clear();
  if (runs_.metrics.empty()) {
    metric_->addItem(QStringLiteral("composite_score"));
    metric_->addItem(QStringLiteral("dino_cos"));
  } else {
    for (const auto& m : runs_.metrics) metric_->addItem(qs(m));
  }
  const int mi = metric_->findText(keep_metric);
  if (mi >= 0) metric_->setCurrentIndex(mi);
  base_->addItem(QString());
  for (const auto& row : runs_.runs) base_->addItem(qs(row.name));
  const int bi = base_->findText(keep_base);
  if (bi >= 0) base_->setCurrentIndex(bi);
  metric_->blockSignals(false);
  base_->blockSignals(false);
  fill_run_table();
  request_trends();
  if (run_table_->rowCount() > 0 && run_table_->selectedItems().isEmpty()) {
    run_table_->selectRow(0);
  }
}

void BenchReviewWidget::fill_run_table() {
  run_table_->setRowCount(static_cast<int>(runs_.runs.size()));
  for (int i = 0; i < static_cast<int>(runs_.runs.size()); ++i) {
    const auto& row = runs_.runs[static_cast<size_t>(i)];
    auto* name = new QTableWidgetItem(qs(row.name));
    name->setData(Qt::UserRole, qs(row.name));
    run_table_->setItem(i, 0, name);
    run_table_->setItem(i, 1, new QTableWidgetItem(qs(format_score(row.dev.get("composite_score")))));
    run_table_->setItem(i, 2, new QTableWidgetItem(qs(format_score(row.eval.get("composite_score")))));
    run_table_->setItem(i, 3, new QTableWidgetItem(QString::number(row.n_sheets)));
    run_table_->setItem(i, 4, new QTableWidgetItem(qs(row.base)));
  }
}

void BenchReviewWidget::set_trends(const TrendSeries& series) {
  trends_ = series;
  chart_->set_series(trends_.dev, trends_.eval);
  fill_trend_table();
}

void BenchReviewWidget::fill_trend_table() {
  const int n = static_cast<int>(trends_.dev.size() + trends_.eval.size());
  trend_table_->setRowCount(n);
  int r = 0;
  auto add = [&](const std::vector<TrendPoint>& pts, const QString& split) {
    for (size_t i = 0; i < pts.size(); ++i) {
      trend_table_->setItem(r, 0, new QTableWidgetItem(qs(pts[i].name)));
      trend_table_->setItem(r, 1, new QTableWidgetItem(split));
      trend_table_->setItem(r, 2, new QTableWidgetItem(qs(format_score(pts[i].value))));
      trend_table_->setItem(r, 3, new QTableWidgetItem(QString::number(static_cast<int>(i) + 1)));
      ++r;
    }
  };
  add(trends_.dev, QStringLiteral("dev"));
  add(trends_.eval, QStringLiteral("eval"));
}

void BenchReviewWidget::set_deltas(const DeltaTable& table) {
  deltas_ = table;
  fill_delta_table();
}

void BenchReviewWidget::fill_delta_table() {
  const int n = static_cast<int>(deltas_.dev.size() + deltas_.eval.size());
  delta_table_->setRowCount(n);
  int r = 0;
  auto add = [&](const std::vector<DeltaRow>& rows, const QString& split) {
    for (const auto& row : rows) {
      delta_table_->setItem(r, 0, new QTableWidgetItem(split));
      delta_table_->setItem(r, 1, new QTableWidgetItem(qs(row.shot)));
      delta_table_->setItem(r, 2, new QTableWidgetItem(qs(row.file)));
      delta_table_->setItem(r, 3, new QTableWidgetItem(qs(format_score(row.run))));
      delta_table_->setItem(r, 4, new QTableWidgetItem(qs(format_score(row.base))));
      delta_table_->setItem(r, 5, new QTableWidgetItem(qs(format_delta(row.delta))));
      ++r;
    }
  };
  add(deltas_.dev, QStringLiteral("dev"));
  add(deltas_.eval, QStringLiteral("eval"));
}

void BenchReviewWidget::fill_sheet_list() {
  sheet_list_->clear();
  for (const auto& item : sheets_.sheets) sheet_list_->addItem(qs(item.file));
  if (sheet_list_->count() == 0) {
    sheet_view_->setPixmap(QPixmap());
    sheet_view_->setText(QStringLiteral("No comparison sheets in this run"));
  }
}

QString BenchReviewWidget::selected_run() const {
  const auto items = run_table_->selectedItems();
  if (items.isEmpty()) return {};
  const auto* cell = run_table_->item(items.first()->row(), 0);
  return cell ? cell->data(Qt::UserRole).toString() : QString();
}

QString BenchReviewWidget::selected_base() const { return base_->currentText(); }

QString BenchReviewWidget::selected_metric() const {
  const QString m = metric_->currentText();
  return m.isEmpty() ? QStringLiteral("composite_score") : m;
}

void BenchReviewWidget::on_run_selected() {
  const QString run = selected_run();
  if (run.isEmpty()) return;
  if (selected_base().isEmpty()) {
    for (const auto& row : runs_.runs) {
      if (qs(row.name) == run && !row.base.empty()) {
        const int i = base_->findText(qs(row.base));
        if (i >= 0) {
          base_->setCurrentIndex(i);
          break;
        }
      }
    }
  }
  request_deltas();
  request_sheets();
}

void BenchReviewWidget::request_trends() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const QString path = encode_query(QStringLiteral("/bench-review/trends"),
                                    {{QStringLiteral("metric"), selected_metric()},
                                     {QStringLiteral("split"), QStringLiteral("both")}});
  api_->get_json(path, [this](const ApiResponse& resp) {
    if (!resp.ok) return;
    json_lite::Value root;
    if (!json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) return;
    TrendSeries series;
    if (parse_trends(root, series)) set_trends(series);
  });
#endif
}

void BenchReviewWidget::request_deltas() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const QString run = selected_run();
  const QString base = selected_base();
  if (run.isEmpty() || base.isEmpty() || run == base) {
    set_deltas({});
    return;
  }
  const QString path = encode_query(QStringLiteral("/bench-review/deltas"),
                                    {{QStringLiteral("run"), run}, {QStringLiteral("base"), base}});
  api_->get_json(path, [this](const ApiResponse& resp) {
    if (!resp.ok) return;
    json_lite::Value root;
    if (!json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) return;
    DeltaTable table;
    if (parse_deltas(root, table)) set_deltas(table);
  });
#endif
}

void BenchReviewWidget::request_sheets() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const QString run = selected_run();
  if (run.isEmpty()) {
    sheets_ = {};
    fill_sheet_list();
    return;
  }
  const QString path = encode_query(QStringLiteral("/bench-review/sheets"), {{QStringLiteral("run"), run}});
  api_->get_json(path, [this](const ApiResponse& resp) {
    if (!resp.ok) return;
    json_lite::Value root;
    if (!json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) return;
    SheetList list;
    if (parse_sheets(root, list)) {
      sheets_ = list;
      fill_sheet_list();
    }
  });
#endif
}

void BenchReviewWidget::request_sheet(const QString& file) {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const QString run = selected_run();
  if (run.isEmpty() || file.isEmpty()) return;
  const QString path = encode_query(QStringLiteral("/bench-review/sheet"),
                                    {{QStringLiteral("run"), run}, {QStringLiteral("file"), file}});
  api_->get_bytes(path, [this](const ApiResponse& resp) {
    if (!resp.ok) {
      sheet_view_->setPixmap(QPixmap());
      sheet_view_->setText(QStringLiteral("Sheet failed to load"));
      return;
    }
    QPixmap pm;
    if (!pm.loadFromData(resp.raw_body)) {
      sheet_view_->setText(QStringLiteral("Not an image"));
      return;
    }
    sheet_view_->setPixmap(pm.scaled(sheet_view_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
  });
#else
  (void)file;
#endif
}

// ---------------------------------------------------------------------------
// Bug-Spotting Drill UI
// ---------------------------------------------------------------------------

int BenchReviewWidget::drill_count() const {
  return static_cast<int>(drill_session_.drills().size());
}

QString BenchReviewWidget::current_drill_id() const {
  const int idx = drill_combo_->currentIndex();
  if (idx < 0 || idx >= drill_combo_->count()) return {};
  return drill_combo_->itemData(idx).toString();
}

void BenchReviewWidget::select_drill(int index) {
  if (index < 0 || index >= drill_combo_->count()) return;
  drill_combo_->setCurrentIndex(index);
}

void BenchReviewWidget::set_suspect_line(int line) {
  suspect_line_spin_->setValue(line);
}

int BenchReviewWidget::suspect_line() const {
  return suspect_line_spin_->value();
}

void BenchReviewWidget::set_diagnosis_text(const QString& text) {
  diagnosis_edit_->setPlainText(text);
}

QString BenchReviewWidget::diagnosis_text() const {
  return diagnosis_edit_->toPlainText();
}

bool BenchReviewWidget::lock_current_attempt() {
  const QString id = current_drill_id();
  if (id.isEmpty()) return false;
  const bool ok = drill_session_.lock_attempt(
      id.toStdString(), suspect_line_spin_->value(), diagnosis_edit_->toPlainText().toStdString());
  if (!ok) {
    attempt_hint_label_->setText(
        QStringLiteral("Enter a non-empty diagnosis and valid diff line before locking."));
    ui::set_label_tone(attempt_hint_label_, "warn");
    return false;
  }
  save_drill_state();
  const int idx = drill_combo_->currentIndex();
  populate_drill_combo();
  if (idx >= 0 && idx < drill_combo_->count()) {
    const QSignalBlocker block(drill_combo_);
    drill_combo_->setCurrentIndex(idx);
  }
  render_current_drill();
  return true;
}

void BenchReviewWidget::reset_current_drill() {
  const QString id = current_drill_id();
  if (id.isEmpty()) return;
  drill_session_.reset_attempt(id.toStdString());
  save_drill_state();
  const int idx = drill_combo_->currentIndex();
  populate_drill_combo();
  if (idx >= 0 && idx < drill_combo_->count()) {
    const QSignalBlocker block(drill_combo_);
    drill_combo_->setCurrentIndex(idx);
  }
  render_current_drill();
}

bool BenchReviewWidget::is_reveal_visible() const {
  return reveal_compare_row_->isVisible();
}

QString BenchReviewWidget::reveal_verdict_text() const {
  return reveal_status_pill_->text();
}

QString BenchReviewWidget::reveal_agent_text() const {
  return reveal_agent_label_->text();
}

QString BenchReviewWidget::reveal_yours_text() const {
  return reveal_yours_label_->text();
}

QString BenchReviewWidget::score_summary_text() const {
  return score_pill_->text();
}

bool BenchReviewWidget::load_drills_from_json(const QString& json_text, QString* error_out) {
  json_lite::Value root;
  if (!json_lite::parse(json_text.toStdString(), root)) {
    if (error_out) *error_out = QStringLiteral("Invalid JSON syntax");
    return false;
  }
  std::vector<BugSpotDrill> loaded;
  std::string err;
  if (!parse_bug_spot_drills(root, loaded, err)) {
    if (error_out) *error_out = qs(err);
    return false;
  }
  const int first_new_index = static_cast<int>(drill_session_.drills().size());
  drill_session_.append_drills(loaded);
  populate_drill_combo();
  const int target = std::min(first_new_index, drill_combo_->count() - 1);
  if (target >= 0) drill_combo_->setCurrentIndex(target);
  render_current_drill();
  return true;
}

bool BenchReviewWidget::load_drills_from_file(const QString& path, QString* error_out) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) {
    if (error_out) *error_out = QStringLiteral("Cannot open %1").arg(path);
    return false;
  }
  return load_drills_from_json(QString::fromUtf8(f.readAll()), error_out);
}

void BenchReviewWidget::populate_drill_combo() {
  const QString prev_id = current_drill_id();
  const QSignalBlocker block(drill_combo_);
  drill_combo_->clear();
  const auto& drills = drill_session_.drills();
  int restore_idx = 0;
  for (int i = 0; i < static_cast<int>(drills.size()); ++i) {
    const auto& d = drills[static_cast<size_t>(i)];
    const auto att = drill_session_.attempt_for(d.id);
    const QString status = att && att->locked ? outcome_short_tag(att->outcome)
                                              : QStringLiteral("OPEN");
    const QString label = QStringLiteral("%1. [%2] %3")
                              .arg(i + 1)
                              .arg(status, qs(d.title));
    drill_combo_->addItem(label, qs(d.id));
    if (!prev_id.isEmpty() && qs(d.id) == prev_id) restore_idx = i;
  }
  if (drill_combo_->count() > 0) drill_combo_->setCurrentIndex(restore_idx);
  update_score_pill();
}

void BenchReviewWidget::render_current_drill() {
  update_score_pill();
  const QString id = current_drill_id();
  const BugSpotDrill* drill = drill_session_.find_drill(id.toStdString());
  if (!drill) {
    current_diff_lines_.clear();
    diff_table_->setRowCount(0);
    drill_title_label_->setText(QStringLiteral("No drills loaded"));
    drill_meta_label_->clear();
    drill_summary_label_->clear();
    reveal_yours_label_->clear();
    reveal_agent_label_->clear();
    reveal_compare_row_->hide();
    reveal_locked_notice_->show();
    return;
  }

  const auto attempt = drill_session_.attempt_for(drill->id);
  const DrillReveal reveal = drill_session_.reveal_for(drill->id);
  const bool locked = attempt && attempt->locked && reveal.available;

  drill_title_label_->setText(qs(drill->title));
  // HARD HITL RULE: hide category before lock so it never hints the bug class.
  if (locked) {
    drill_meta_label_->setText(QStringLiteral("File: %1  •  Agent: %2  •  Category: %3")
                                   .arg(qs(drill->file_path), qs(drill->agent_name), qs(reveal.category)));
  } else {
    drill_meta_label_->setText(QStringLiteral("File: %1  •  Agent: %2")
                                   .arg(qs(drill->file_path), qs(drill->agent_name)));
  }
  drill_summary_label_->setText(qs(drill->summary));

  current_diff_lines_ = parse_unified_diff(drill->unified_diff);
  render_diff_table(*drill, attempt);

  const int max_line = std::max(1, static_cast<int>(current_diff_lines_.size()));
  {
    const QSignalBlocker block_spin(suspect_line_spin_);
    suspect_line_spin_->setRange(1, max_line);
    if (locked) {
      suspect_line_spin_->setValue(attempt->suspect_line);
    } else {
      const int default_row = std::min(2, max_line);
      suspect_line_spin_->setValue(default_row);
    }
  }
  {
    const QSignalBlocker block_table(diff_table_);
    const int target_row = std::clamp(suspect_line_spin_->value() - 1, 0,
                                      std::max(0, diff_table_->rowCount() - 1));
    if (diff_table_->rowCount() > 0) diff_table_->selectRow(target_row);
  }
  {
    const QSignalBlocker block_edit(diagnosis_edit_);
    if (locked) diagnosis_edit_->setPlainText(qs(attempt->diagnosis));
    else diagnosis_edit_->clear();
  }

  suspect_line_spin_->setEnabled(!locked);
  diagnosis_edit_->setReadOnly(locked);
  reset_btn_->setEnabled(locked);

  if (locked) {
    ui::set_chip_tone(reveal_status_pill_, outcome_pill_tone(reveal.outcome));
    reveal_status_pill_->setText(
        outcome_badge_text(reveal.outcome, attempt->suspect_line, reveal.planted_line));
    reveal_locked_notice_->hide();
    reveal_yours_label_->setText(
        QStringLiteral("Your Attempt (Diff #%1)\n\n%2")
            .arg(attempt->suspect_line)
            .arg(qs(attempt->diagnosis)));
    QString agent_text = QStringLiteral("Agent Planted Bug (Diff #%1, Hunk #%2–#%3)\nCategory: %4\n\n%5")
                             .arg(reveal.planted_line)
                             .arg(reveal.hunk_start_line)
                             .arg(reveal.hunk_end_line)
                             .arg(qs(reveal.category), qs(reveal.explanation));
    if (!reveal.fix_hint.empty()) {
      agent_text += QStringLiteral("\n\nFix: %1").arg(qs(reveal.fix_hint));
    }
    reveal_agent_label_->setText(agent_text);
    reveal_compare_row_->show();
  } else {
    ui::set_chip_tone(reveal_status_pill_, "muted");
    reveal_status_pill_->setText(QStringLiteral("Locked"));
    // HARD HITL RULE: clear reveal strings completely while unlocked.
    reveal_yours_label_->clear();
    reveal_agent_label_->clear();
    reveal_compare_row_->hide();
    reveal_locked_notice_->show();
  }

  update_selected_line_preview();
  update_lock_button_state();
}

void BenchReviewWidget::render_diff_table(const BugSpotDrill& drill,
                                          const std::optional<DrillAttempt>& attempt) {
  const bool locked = attempt && attempt->locked;
  const QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
  diff_table_->setRowCount(static_cast<int>(current_diff_lines_.size()));
  for (int i = 0; i < static_cast<int>(current_diff_lines_.size()); ++i) {
    const auto& dl = current_diff_lines_[static_cast<size_t>(i)];

    QString diff_num = QString::number(dl.line_number);
    if (locked) {
      if (dl.line_number == drill.planted_line && dl.line_number == attempt->suspect_line) {
        diff_num += QStringLiteral(" [HIT]");
      } else if (dl.line_number == drill.planted_line) {
        diff_num += QStringLiteral(" [BUG]");
      } else if (dl.line_number == attempt->suspect_line) {
        diff_num += QStringLiteral(" [YOU]");
      }
    }

    auto* num_item = new QTableWidgetItem(diff_num);
    auto* file_item = new QTableWidgetItem(
        dl.new_line ? QString::number(*dl.new_line) : QStringLiteral("—"));
    auto* code_item = new QTableWidgetItem(qs(dl.text));
    num_item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    file_item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    code_item->setFont(mono);
    num_item->setFont(mono);
    file_item->setFont(mono);

    const char* tone = "";
    const char* tint = "";
    if (dl.kind == '+') {
      tone = "ok";
      tint = "ok";
    } else if (dl.kind == '-') {
      tone = "error";
      tint = "error";
    } else if (dl.kind == '@') {
      tone = "info";
      tint = "info";
    }

    if (*tone) {
      ui::set_item_tone(diff_table_, code_item, tone);
      ui::set_item_tone(diff_table_, num_item, tone);
      ui::set_item_tone(diff_table_, file_item, tone);
    }
    if (*tint) {
      ui::set_item_tint(diff_table_, code_item, tint);
      ui::set_item_tint(diff_table_, num_item, tint);
      ui::set_item_tint(diff_table_, file_item, tint);
    }
    if (locked && dl.line_number == drill.planted_line) {
      ui::set_item_tone(diff_table_, num_item, "warn");
      ui::set_item_tint(diff_table_, num_item, "warn");
    }

    diff_table_->setItem(i, 0, num_item);
    diff_table_->setItem(i, 1, file_item);
    diff_table_->setItem(i, 2, code_item);
  }
}

void BenchReviewWidget::update_selected_line_preview() {
  const int line = suspect_line_spin_->value();
  if (line < 1 || line > static_cast<int>(current_diff_lines_.size())) {
    suspect_preview_label_->clear();
    return;
  }
  const QString text = qs(current_diff_lines_[static_cast<size_t>(line - 1)].text).trimmed();
  suspect_preview_label_->setText(
      text.isEmpty() ? QStringLiteral("(blank)") : text.left(56));
}

void BenchReviewWidget::update_lock_button_state() {
  const QString id = current_drill_id();
  const auto att = drill_session_.attempt_for(id.toStdString());
  if (att && att->locked) {
    lock_btn_->setEnabled(false);
    attempt_hint_label_->setText(QStringLiteral("Attempt locked. Reset to re-attempt this drill."));
    ui::set_label_tone(attempt_hint_label_, "muted");
    return;
  }
  const bool ready = drill_session_.can_lock(
      id.toStdString(), suspect_line_spin_->value(), diagnosis_edit_->toPlainText().toStdString());
  lock_btn_->setEnabled(ready);
  if (ready) {
    attempt_hint_label_->setText(
        QStringLiteral("Ready: locking reveals the planted line and agent explanation."));
    ui::set_label_tone(attempt_hint_label_, "info");
  } else {
    attempt_hint_label_->setText(
        QStringLiteral("Select a suspect line and write your diagnosis to enable Lock Attempt & Reveal."));
    ui::set_label_tone(attempt_hint_label_, "muted");
  }
}

void BenchReviewWidget::update_score_pill() {
  const DrillScore s = drill_session_.score();
  score_pill_->setText(
      QStringLiteral("Score: %1 / %2 hits (%3 exact)")
          .arg(s.total_hits())
          .arg(s.attempts)
          .arg(s.exact_hits));
  if (s.attempts == 0) ui::set_chip_tone(score_pill_, "muted");
  else if (s.total_hits() == s.attempts) ui::set_chip_tone(score_pill_, "ok");
  else if (s.total_hits() > 0) ui::set_chip_tone(score_pill_, "info");
  else ui::set_chip_tone(score_pill_, "warn");
}

void BenchReviewWidget::on_load_custom_json_clicked() {
  const QString path = QFileDialog::getOpenFileName(
      this, QStringLiteral("Load Bug-Spotting Drill JSON"), QString(),
      QStringLiteral("JSON files (*.json);;All files (*)"));
  if (path.isEmpty()) return;
  QString err;
  if (!load_drills_from_file(path, &err)) {
    drill_load_status_->setText(QStringLiteral("Failed to load drill JSON: %1").arg(err));
    ui::set_boxed_tone(drill_load_status_, "error");
    drill_load_status_->show();
    return;
  }
  drill_load_status_->setText(QStringLiteral("Loaded custom drills from %1").arg(path));
  ui::set_boxed_tone(drill_load_status_, "ok");
  drill_load_status_->show();
}

void BenchReviewWidget::save_drill_state() {
  rp::dashboard::common::LayoutStore::save_filter_string(
      "bench-review", "bug_spot_state", qs(drill_session_.serialize_state()));
}

void BenchReviewWidget::restore_drill_state() {
  const QString saved = rp::dashboard::common::LayoutStore::load_filter_string(
      "bench-review", "bug_spot_state");
  if (!saved.isEmpty()) {
    drill_session_.restore_state(saved.toStdString());
  }
}

BenchReviewScreen::BenchReviewScreen(QWidget* parent) { widget_ = new BenchReviewWidget(parent); }

rp::dashboard::ScreenDescriptor BenchReviewScreen::descriptor() const {
  return {"bench-review", "Bench Review", "Creation & Pipeline",
          "Style-lab run benchmarks and HITL bug-spotting diff drills"};
}

void BenchReviewScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  widget_->set_api(ctx.api);
}

void BenchReviewScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  auto find_param = [&](std::string_view key) -> std::string {
    const auto it = request.params.find(std::string(key));
    return it == request.params.end() ? std::string() : it->second;
  };
  const std::string tab = find_param("tab");
  const std::string mode = find_param("mode");
  if (tab == "bug-spot" || tab == "drill" || mode == "bug-spot" || mode == "drill") {
    widget_->set_mode(BenchReviewWidget::Mode::BugSpot);
    return;
  }
  if (tab == "runs" || mode == "runs") {
    widget_->set_mode(BenchReviewWidget::Mode::Runs);
  }
  widget_->reload();
}

}  // namespace rp::dashboard::bench_review
