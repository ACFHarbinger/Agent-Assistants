#include "bench_widgets.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <map>
#include "bench_annotate.hpp"
#include "bench_inspect.hpp"
#include "bench_web.hpp"
#include "screens/research/research_net.hpp"
#include "bench_widgets_detail.hpp"





namespace rp::dashboard::research::bench {
using namespace detail_bench_widgets;


void CompareView::refresh_pair_view() {
  if (mode_ == Mode::Grid || pair_index_ < 0 || pair_index_ >= static_cast<int>(pairs_.size())) return;
  const ABPair& p = pairs_[static_cast<size_t>(pair_index_)];
  right_->setVisible(mode_ != Mode::Flicker);
  if (mode_ == Mode::SideBySide) {
    if (!right_img_.isNull()) right_->set_image(right_img_, source_caption(right_src_, p));
    if (!left_img_.isNull()) left_->set_image(left_img_, source_caption(left_src_, p));
    diff_label_->setText(tr("Side by side: %1 vs %2").arg(source_caption(left_src_, p), source_caption(right_src_, p)));
  } else if (mode_ == Mode::Diff) {
    if (!left_img_.isNull()) left_->set_image(left_img_, source_caption(left_src_, p));
    compute_diff();
    diff_label_->setText(diff_.width ? tr("abs diff %1×%2: mean %3 · max %4 · p99 %5 · >2: %6% · >10: %7%")
                                           .arg(diff_.width).arg(diff_.height).arg(diff_.mean, 0, 'f', 2).arg(diff_.max)
                                           .arg(diff_.p99).arg(diff_.pct_over_2, 0, 'f', 1).arg(diff_.pct_over_10, 0, 'f', 1)
                                     : tr("abs diff: waiting for both images"));
  } else if (mode_ == Mode::Flicker) {
    diff_label_->setText(tr("Flicker every %1 ms: %2 ⇄ %3").arg(flicker_->interval())
                             .arg(source_caption(left_src_, p), source_caption(right_src_, p)));
  }
}

void CompareView::flicker_step() {
  if (pair_index_ < 0 || pair_index_ >= static_cast<int>(pairs_.size())) return;
  const ABPair& p = pairs_[static_cast<size_t>(pair_index_)];
  flicker_phase_ ^= 1;
  const QImage& img = flicker_phase_ ? right_img_ : left_img_;
  if (!img.isNull()) left_->set_image(img, source_caption(flicker_phase_ ? right_src_ : left_src_, p));
}

QString CompareView::status_text() const { return summary_->text(); }

// ------------------------------------------------------------------ launch dialog

BenchLaunchDialog::BenchLaunchDialog(ResearchClient* client, const std::vector<BenchRunRow>& runs, QWidget* parent)
    : QDialog(parent), client_(client) {
  setObjectName("benchLaunchDialog");
  setWindowTitle(tr("Launch benchmark (pipeline.benchmark run → score → sheet)"));
  auto* form = new QFormLayout(this);
  name_ = new QLineEdit(this);
  name_->setObjectName("benchName");
  name_->setPlaceholderText(tr("e.g. cfg45_steps24  → run _agent_<agent>_<name>"));
  agent_ = new QLineEdit("claude", this);
  agent_->setObjectName("benchAgent");
  config_ = new QComboBox(this);
  config_->setObjectName("benchConfig");
  base_ = new QComboBox(this);
  base_->setObjectName("benchBase");
  base_->addItem(tr("— none (root) —"), QString());
  for (const auto& r : runs) {
    if (r.kind == "benchmark") {
      base_->addItem(q(r.name), q(r.name));
      config_->addItem(tr("run: %1").arg(q(r.name)), QStringLiteral("run:%1").arg(q(r.name)));
    }
  }
  shots_ = new QLineEdit("all", this);
  seeds_ = new QLineEdit("101,202", this);
  seeds_->setObjectName("benchSeeds");
  split_ = new QComboBox(this);
  split_->addItems({"dev", "eval", "test"});
  tier_ = new QComboBox(this);
  tier_->addItems({"t1", "t2", "all"});
  suite_ = new QComboBox(this);
  suite_->addItem(tr("— none —"), QString());
  device_ = new QComboBox(this);
  device_->addItems({"cpu", "cuda", "none"});
  use_cfg_ = new QCheckBox(tr("override CFG"), this);
  cfg_ = new QDoubleSpinBox(this);
  cfg_->setRange(0.5, 30);
  cfg_->setValue(5.0);
  cfg_->setSingleStep(0.5);
  use_steps_ = new QCheckBox(tr("override steps"), this);
  steps_ = new QSpinBox(this);
  steps_->setRange(1, 150);
  steps_->setValue(28);
  auto* cfg_row = new QHBoxLayout();
  cfg_row->addWidget(use_cfg_);
  cfg_row->addWidget(cfg_);
  cfg_row->addWidget(use_steps_);
  cfg_row->addWidget(steps_);
  form->addRow(tr("Name"), name_);
  form->addRow(tr("Agent"), agent_);
  form->addRow(tr("Config"), config_);
  form->addRow(tr("Base run"), base_);
  form->addRow(tr("Shots"), shots_);
  form->addRow(tr("Seeds (≥2)"), seeds_);
  form->addRow(tr("Split / tier"), [&]() {
    auto* w = new QWidget(this);
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(0, 0, 0, 0);
    h->addWidget(split_);
    h->addWidget(tier_);
    return w;
  }());
  form->addRow(tr("OG suite"), suite_);
  form->addRow(tr("Score device"), device_);
  form->addRow(tr("Sampling"), cfg_row);
  auto* note = new QLabel(tr("Prompts are not editable here: a new prompt needs Cross's approval before it renders. "
                             "The job waits for a free GPU slot and gives it back after the renders."),
                          this);
  note->setWordWrap(true);
  ui::set_label_tone(note, "muted");
  form->addRow(note);
  error_ = new QLabel(this);
  error_->setObjectName("benchLaunchError");
  ui::set_label_tone(error_, "error");
  error_->setWordWrap(true);
  form->addRow(error_);
  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
  ok_ = buttons->button(QDialogButtonBox::Ok);
  ok_->setText(tr("Queue"));
  form->addRow(buttons);
  connect(buttons, &QDialogButtonBox::accepted, this, &BenchLaunchDialog::submit);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  client_->get("/research/bench/configs", this, [this](const HttpResult& r) {
    BenchConfigs cfgs;
    if (r.ok && parse_configs(r.body_str(), cfgs)) set_configs(cfgs);
  });
}

void BenchLaunchDialog::set_configs(const BenchConfigs& configs) {
  int at = 0;
  for (const auto& c : configs.configs) config_->insertItem(at++, q(c.name), q(c.name));
  for (const auto& s : configs.suites) suite_->addItem(q(s), q(s));
  if (!configs.splits.empty()) {
    const QString prev = split_->currentText();
    split_->clear();
    for (const auto& s : configs.splits) split_->addItem(q(s));
    if (const int i = split_->findText(prev); i >= 0) split_->setCurrentIndex(i);
  }
  if (!configs.tiers.empty()) {
    const QString prev = tier_->currentText();
    tier_->clear();
    for (const auto& t : configs.tiers) tier_->addItem(q(t));
    if (const int i = tier_->findText(prev); i >= 0) tier_->setCurrentIndex(i);
  }
  config_->setCurrentIndex(0);
}

BenchLaunchForm BenchLaunchDialog::form() const {
  BenchLaunchForm f;
  f.name = name_->text().trimmed().toStdString();
  const QString ag = agent_->text().trimmed();
  f.agent = ag.isEmpty() ? "claude" : ag.toStdString();
  f.config = config_->currentData().toString().toStdString();
  f.base = base_->currentData().toString().toStdString();
  f.shots = shots_->text().trimmed().toStdString();
  f.seeds = seeds_->text().toStdString();
  f.split = split_->currentText().toStdString();
  f.tier = tier_->currentText().toStdString();
  f.suite = suite_->currentData().toString().toStdString();
  f.score_device = device_->currentText().toStdString();
  if (use_cfg_->isChecked()) f.cfg = cfg_->value();
  if (use_steps_->isChecked()) f.steps = steps_->value();
  return f;
}

QString BenchLaunchDialog::error_text() const { return error_->text(); }

void BenchLaunchDialog::submit() {
  const BenchLaunchForm f = form();
  if (const std::string err = f.validate(); !err.empty()) {
    error_->setText(q(err));
    return;
  }
  ok_->setEnabled(false);
  error_->setText(tr("Queuing…"));
  client_->post("/research/runs", f.to_json(), this, [this, f](const HttpResult& r) {
    ok_->setEnabled(true);
    if (!r.ok) {
      error_->setText(tr("Refused (%1): %2").arg(r.status).arg(r.error.isEmpty() ? q(r.body_str()) : r.error));
      return;
    }
    error_->clear();
    emit launched(q(f.run_name()));
    accept();
  });
}

// ------------------------------------------------------------------ BenchLabWidget

BenchLabWidget::BenchLabWidget(ResearchClient* client, QWidget* parent) : QWidget(parent), client_(client) {
  setObjectName("benchLab");
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  tabs_ = new QTabWidget(this);
  tabs_->setObjectName("benchLabTabs");
  compare_ = new CompareView(client_, tabs_);
  tabs_->addTab(compare_, tr("Compare"));
  annotate_ = new AnnotateView(client_, tabs_);
  tabs_->addTab(annotate_, tr("Annotate"));
  inspect_ = new InspectView(client_, tabs_);
  tabs_->addTab(inspect_, tr("Inspect"));
  analytics_ = new WebPanel("analytics.html", tabs_);
  tabs_->addTab(analytics_, tr("Analytics"));
  lab_ = new WebPanel("lab.html", tabs_);
  tabs_->addTab(lab_, tr("Lab"));
  insights_ = new WebPanel("insights/index.html", tabs_);
  tabs_->addTab(insights_, tr("Insights"));
  root->addWidget(tabs_);
  connect(annotate_, &AnnotateView::status_message, this, &BenchLabWidget::status_message);
  connect(inspect_, &InspectView::status_message, this, &BenchLabWidget::status_message);
  // Annotate follows Compare's run A (unless it has unsaved work).
  connect(tabs_, &QTabWidget::currentChanged, this, [this](int) {
    for (WebPanel* web : {analytics_, lab_, insights_}) {
      if (tabs_->currentWidget() == web) {
        const rp::dashboard::ApiTarget target = client_->target();
        web->set_endpoint(QString::fromStdString(target.url.origin),
                          QString::fromStdString(target.auth.authorization_header));
        web->ensure_loaded();
      }
    }
    if (tabs_->currentWidget() == annotate_ && !annotate_->dirty() && !compare_->run_a().name.empty() &&
        annotate_->run() != q(compare_->run_a().name)) {
      annotate_->open_run(q(compare_->run_a().name));
    }
    if (tabs_->currentWidget() == inspect_ && !compare_->run_a().name.empty() &&
        inspect_->run() != q(compare_->run_a().name)) {
      inspect_->open_run(q(compare_->run_a().name));
    }
  });
  connect(compare_, &CompareView::status_message, this, &BenchLabWidget::status_message);
  connect(compare_, &CompareView::launch_requested, this, &BenchLabWidget::open_launch_dialog);
}

void BenchLabWidget::reload() { compare_->reload(); }

void BenchLabWidget::open_run(const QString& run_a, const QString& run_b) {
  tabs_->setCurrentWidget(compare_);
  compare_->open_run(run_a, run_b);
}

void BenchLabWidget::open_launch_dialog() {
  client_->get("/research/runs", this, [this](const HttpResult& r) {
    const auto rows = r.ok ? parse_run_rows(r.body_str()) : std::vector<BenchRunRow>{};
    if (dialog_) dialog_->deleteLater();
    dialog_ = new BenchLaunchDialog(client_, rows, this);
    connect(dialog_, &BenchLaunchDialog::launched, this, [this](const QString& run) {
      emit status_message(tr("Bench Lab: queued %1 (see Runs → Queue)").arg(run));
    });
    dialog_->open();
  });
}

}  // namespace rp::dashboard::research::bench
