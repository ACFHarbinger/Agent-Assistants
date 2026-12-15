#include "research_runs_panel.hpp"

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QUrl>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include "ui/frame/layout_store.hpp"
#include "ui/frame/screen_status_strip.hpp"
#include "research_insights_panels.hpp"
#include "research_net.hpp"
#include "research_runs_panel_detail.hpp"





namespace rp::dashboard::research {
using namespace detail_research_runs_panel;



// ---------------------------------------------------------------------------
// LaunchDialog
// ---------------------------------------------------------------------------

LaunchDialog::LaunchDialog(QWidget* parent) : QDialog(parent) {
  setWindowTitle(tr("Launch experiment"));
  setObjectName("researchLaunchDialog");
  auto* root = new QVBoxLayout(this);
  auto* intro = new QLabel(
      tr("Runs one atomic change on the base's seeds with the lab helper, then scores the full "
         "set. One job per GPU slot; a job waits for a free slot."),
      this);
  intro->setWordWrap(true);
  intro->setStyleSheet("color: #8f9bb3;");
  root->addWidget(intro);

  auto* form = new QFormLayout();
  base_ = new QComboBox(this);
  base_->setEditable(true);
  base_->setMinimumWidth(320);
  form->addRow(tr("Base run"), base_);

  auto* shots_host = new QWidget(this);
  auto* shots_grid = new QGridLayout(shots_host);
  shots_grid->setContentsMargins(0, 0, 0, 0);
  all_shots_ = new QCheckBox(tr("All shots (full re-render)"), shots_host);
  all_shots_->setChecked(true);
  shots_grid->addWidget(all_shots_, 0, 0, 1, 4);
  int i = 0;
  for (const auto& s : dev_shots()) {
    auto* box = new QCheckBox(qs(s), shots_host);
    box->setEnabled(false);
    shots_grid->addWidget(box, 1 + i / 4, i % 4);
    shot_boxes_.push_back(box);
    connect(box, &QCheckBox::toggled, this, [this]() { update_preview(); });
    ++i;
  }
  connect(all_shots_, &QCheckBox::toggled, this, [this](bool all) {
    for (auto* b : shot_boxes_) b->setEnabled(!all);
    update_preview();
  });
  form->addRow(tr("Shots"), shots_host);

  edit_ = new QPlainTextEdit(this);
  edit_->setPlaceholderText(
      tr("Python edit on the base config, e.g.  w['cfg']=3.0\n"
         "Names: d (config), w (workflow_defaults), add_pos, add_neg, rep"));
  edit_->setMaximumHeight(110);
  QFont mono("monospace");
  mono.setStyleHint(QFont::Monospace);
  edit_->setFont(mono);
  form->addRow(tr("Edit"), edit_);

  sweep_ = new QCheckBox(tr("Sweep: run the edit once per value, with {v} replaced"), this);
  sweep_->setObjectName("researchSweepToggle");
  form->addRow(QString(), sweep_);
  values_row_ = new QWidget(this);
  auto* values_layout = new QHBoxLayout(values_row_);
  values_layout->setContentsMargins(0, 0, 0, 0);
  values_layout->addWidget(new QLabel(tr("Values"), values_row_));
  values_ = new QLineEdit(values_row_);
  values_->setObjectName("researchSweepValues");
  values_->setPlaceholderText(tr("3.0, 3.5, 4.0   (up to %1; jobs are named <name>_1, _2, …)").arg(kSweepMax));
  values_layout->addWidget(values_, 1);
  values_row_->hide();
  form->addRow(QString(), values_row_);
  connect(sweep_, &QCheckBox::toggled, this, [this](bool on) {
    values_row_->setVisible(on);
    edit_->setPlaceholderText(on ? tr("Edit template with {v}, e.g.  w['cfg']={v}")
                                 : tr("Python edit on the base config, e.g.  w['cfg']=3.0\n"
                                      "Names: d (config), w (workflow_defaults), add_pos, add_neg, rep"));
    launch_->setText(on ? tr("Queue sweep") : tr("Launch"));
    update_preview();
  });
  connect(values_, &QLineEdit::textChanged, this, [this]() { update_preview(); });
  connect(edit_, &QPlainTextEdit::textChanged, this, [this]() {
    if (sweep_->isChecked()) update_preview();
  });

  rebase_ = new QCheckBox(tr("Rebase: when the base came from another slot, re-render it on this "
                             "job's slot first and compare against that"),
                          this);
  rebase_->setObjectName("researchLaunchRebase");
  rebase_->setToolTip(tr("exp.py --rebase. Without it a run on another slot is compared with images from a "
                         "different render state and carries a slot warning."));
  form->addRow(QString(), rebase_);
  extra_ = new QCheckBox(tr("Extra diagnostics: also score CSD, DreamSim, Gram, face-crop DINO and lineart edges"),
                         this);
  extra_->setObjectName("researchLaunchExtra");
  extra_->setToolTip(tr("exp.py --extra. Slower: scores the run and its base once more on the same slot."));
  form->addRow(QString(), extra_);

  name_ = new QLineEdit(this);
  name_->setPlaceholderText(tr("short experiment name, e.g. g_cfg30b"));
  form->addRow(tr("Name"), name_);
  agent_ = new QLineEdit(QStringLiteral("claude"), this);
  form->addRow(tr("Agent"), agent_);
  root->addLayout(form);

  preview_ = new QLabel(this);
  preview_->setStyleSheet("color: #8f9bb3;");
  preview_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  root->addWidget(preview_);
  error_ = new QLabel(this);
  error_->setObjectName("researchLaunchError");
  error_->setWordWrap(true);
  error_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  error_->setStyleSheet(
      "color: #eb3b5a; font-weight: bold; border: 1px solid #eb3b5a; border-radius: 4px; "
      "padding: 6px;");
  error_->hide();
  root->addWidget(error_);

  auto* buttons = new QDialogButtonBox(this);
  launch_ = buttons->addButton(tr("Launch"), QDialogButtonBox::AcceptRole);
  buttons->addButton(QDialogButtonBox::Cancel);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  connect(launch_, &QPushButton::clicked, this, [this]() { submit(); });
  root->addWidget(buttons);

  connect(name_, &QLineEdit::textChanged, this, [this]() { update_preview(); });
  connect(agent_, &QLineEdit::textChanged, this, [this]() { update_preview(); });
  update_preview();
}

void LaunchDialog::set_runs(const std::vector<std::string>& run_names, const QString& preferred) {
  existing_ = run_names;
  const QString prev = base_->currentText();
  base_->clear();
  for (const auto& n : run_names) base_->addItem(qs(n));
  const QString want = preferred.isEmpty() ? prev : preferred;
  if (!want.isEmpty()) base_->setCurrentText(want);
}

void LaunchDialog::set_form(const LaunchForm& f) {
  name_->setText(qs(f.name));
  if (!f.agent.empty()) agent_->setText(qs(f.agent));
  if (!f.base.empty()) base_->setCurrentText(qs(f.base));
  const std::string shots = normalize_shots(f.shots);
  all_shots_->setChecked(shots == "all");
  for (auto* b : shot_boxes_) {
    b->setChecked(shots != "all" &&
                  ("," + shots + ",").find("," + b->text().toStdString() + ",") != std::string::npos);
  }
  edit_->setPlainText(qs(f.edit));
  rebase_->setChecked(f.rebase);
  extra_->setChecked(f.extra);
  update_preview();
}

LaunchForm LaunchDialog::form() const {
  LaunchForm f;
  f.name = name_->text().trimmed().toStdString();
  f.agent = agent_->text().trimmed().toStdString();
  f.base = base_->currentText().trimmed().toStdString();
  if (all_shots_->isChecked()) {
    f.shots = "all";
  } else {
    std::string s;
    for (auto* b : shot_boxes_) {
      if (!b->isChecked()) continue;
      if (!s.empty()) s += ",";
      s += b->text().toStdString();
    }
    f.shots = s;
  }
  f.edit = edit_->toPlainText().trimmed().toStdString();
  f.rebase = rebase_ && rebase_->isChecked();
  f.extra = extra_ && extra_->isChecked();
  return f;
}

void LaunchDialog::update_preview() {
  const LaunchForm f = form();
  if (sweep_ && sweep_->isChecked()) {
    const auto values = sweep_values();
    if (f.name.empty() || values.empty()) {
      preview_->setText(tr("Sweep: one job per value, named <name>_1, <name>_2, …"));
      return;
    }
    const auto jobs = expand_sweep(f, values);
    QStringList lines;
    lines << tr("Queues %n job(s), one at a time:", nullptr, static_cast<int>(jobs.size()));
    for (size_t i = 0; i < jobs.size() && i < 4; ++i) {
      lines << QStringLiteral("  %1   %2").arg(qs(launch_run_dir(jobs[i])), qs(jobs[i].edit).simplified());
    }
    if (jobs.size() > 4) lines << QStringLiteral("  …");
    preview_->setText(lines.join("\n"));
    return;
  }
  preview_->setText(f.name.empty() ? tr("Output: temp/ref-frames/runs/<run dir>")
                                   : tr("Output: temp/ref-frames/runs/%1/").arg(qs(launch_run_dir(f))));
}

void LaunchDialog::set_sweep(bool on) { sweep_->setChecked(on); }
bool LaunchDialog::is_sweep() const { return sweep_->isChecked(); }
void LaunchDialog::set_sweep_values(const QString& values) { values_->setText(values); }
std::vector<std::string> LaunchDialog::sweep_values() const {
  return split_sweep_values(values_->text().toStdString());
}
QString LaunchDialog::preview_text() const { return preview_->text(); }

void LaunchDialog::show_error(const QString& text) {
  error_->setText(text);
  error_->setVisible(!text.isEmpty());
}

QString LaunchDialog::error_text() const { return error_->isVisible() ? error_->text() : QString(); }

void LaunchDialog::set_busy(bool busy) {
  launch_->setEnabled(!busy);
  const bool sweep = sweep_ && sweep_->isChecked();
  launch_->setText(busy ? tr("Launching…") : (sweep ? tr("Queue sweep") : tr("Launch")));
}

void LaunchDialog::submit() {
  LaunchForm f = form();
  if (!all_shots_->isChecked() && f.shots.empty()) {
    show_error(tr("Tick at least one shot, or All shots."));
    return;
  }
  if (sweep_->isChecked()) {
    const auto values = sweep_values();
    const std::string err = validate_sweep(f, values, existing_);
    if (!err.empty()) {
      show_error(qs(err));
      return;
    }
    show_error(QString());
    if (on_submit_sweep) on_submit_sweep(f, values);
    return;
  }
  const std::string err = validate_launch(f, existing_);
  if (!err.empty()) {
    show_error(qs(err));
    return;
  }
  show_error(QString());
  if (on_submit) on_submit(f);
}

// ---------------------------------------------------------------------------
// RunsPanel
// ---------------------------------------------------------------------------

RunsPanel::RunsPanel(ResearchClient* client, QWidget* parent) : QWidget(parent), client_(client) {
  build_ui();
}

}  // namespace rp::dashboard::research
