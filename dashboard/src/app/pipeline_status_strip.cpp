#include "app/pipeline_status_strip.hpp"

#include <QHBoxLayout>
#include <QJsonObject>
#include <QProgressBar>
#include <QPushButton>

#include <algorithm>
#include <cmath>

#include "app/job_list_panel.hpp"
#include "net/api_client.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard {

namespace {

// The server reads every job's file to answer GET /jobs, and nothing else in the app asks for
// it on a timer. So it is asked for on the first refresh and on every sixth after it, twice a
// minute at the window's pace, and at every refresh only while someone works on the queue.
constexpr int kQueueEvery = 6;

}  // namespace

PipelineStatusStrip::PipelineStatusStrip(QWidget* parent) : QFrame(parent) {
  setObjectName(QStringLiteral("pipelineStatusStrip"));
  setAccessibleName(tr("Jobs in progress"));
  auto* lay = new QHBoxLayout(this);
  ui::theme_gaps(this, lay, "space_md", {"space_xl", "space_xs"});

  summary_label_ = new ElidedLabel(this);
  summary_label_->setObjectName(QStringLiteral("pipelineStripSummary"));
  lay->addWidget(summary_label_, 1);

  progress_bar_ = new QProgressBar(this);
  progress_bar_->setObjectName(QStringLiteral("pipelineStripProgress"));
  progress_bar_->setRange(0, 100);
  progress_bar_->setTextVisible(false);
  const auto size_bar = [this] {
    progress_bar_->setFixedSize(ui::theme_px(this, QStringLiteral("row_height")) * 5,
                                ui::theme_px(this, QStringLiteral("space_xl")));
  };
  size_bar();
  ui::follow_theme(progress_bar_, QStringLiteral("stripBarWidth"), size_bar);
  lay->addWidget(progress_bar_);

  stop_btn_ = new QPushButton(this);
  stop_btn_->setObjectName(QStringLiteral("pipelineStripCancelBtn"));
  lay->addWidget(stop_btn_);

  list_btn_ = new QPushButton(this);
  list_btn_->setObjectName(QStringLiteral("pipelineStripListBtn"));
  list_btn_->setToolTip(tr("Every job and run in progress, and what waits for review"));
  lay->addWidget(list_btn_);

  open_btn_ = new QPushButton(this);
  open_btn_->setObjectName(QStringLiteral("pipelineStripOpenBtn"));
  open_btn_->hide();
  lay->addWidget(open_btn_);

  connect(stop_btn_, &QPushButton::clicked, this, [this] {
    if (active_job_count(rows_) > 0) stop(QString::fromStdString(rows_.front().stop_path));
  });
  connect(list_btn_, &QPushButton::clicked, this, [this] { show_list(); });
  connect(open_btn_, &QPushButton::clicked, this, [this] {
    if (!rows_.empty()) emit open_screen_requested(QString::fromStdString(rows_.front().screen));
  });
  hide();
}

void PipelineStatusStrip::refresh() {
  if (!api_) return;
  // Worked on: the list is open, or the Job Queue screen is.
  const bool worked_on = (panel_ && panel_->isVisible()) || queue_watched_;
  if (worked_on || queue_due_ <= 0) {
    ask_review_queue();
    queue_due_ = kQueueEvery;
  }
  --queue_due_;
  if (poll_in_flight_) return;
  poll_in_flight_ = true;
  api_->get_json(QStringLiteral("/jobs/pipeline?limit=20&summary=1"), this, [this](const ApiResponse& res) {
    poll_in_flight_ = false;
    if (res.ok) apply_pipeline_jobs_json(res.raw_body.toStdString());
  });
}

void PipelineStatusStrip::set_review_queue_watched(bool watched) {
  if (queue_watched_ == watched) return;
  queue_watched_ = watched;
  if (watched) ask_review_queue();
}

// The generation jobs that wait for review. The reply holds every job.
void PipelineStatusStrip::ask_review_queue() {
  if (!api_ || queue_in_flight_) return;
  queue_in_flight_ = true;
  api_->get_json(QStringLiteral("/jobs"), this, [this](const ApiResponse& res) {
    queue_in_flight_ = false;
    if (res.ok) apply_generation_jobs_json(res.raw_body.toStdString());
  });
}

void PipelineStatusStrip::apply_pipeline_jobs_json(const std::string& raw_body) {
  pipeline_ = pipeline_job_rows(raw_body);
  rebuild();
}

void PipelineStatusStrip::apply_workbench_runs_json(const std::string& raw_body) {
  workbench_ = workbench_run_rows(raw_body);
  rebuild();
}

void PipelineStatusStrip::apply_generation_jobs_json(const std::string& raw_body) {
  generation_ = generation_queue_rows(raw_body);
  rebuild();
}

QString PipelineStatusStrip::summary_text() const { return summary_label_->full_text(); }

void PipelineStatusStrip::rebuild() {
  rows_ = job_list_rows(pipeline_, workbench_, generation_);
  // A stop asked for here shows at once; the server's list says so only when asked again.
  std::set<std::string> still_asked;
  for (JobListRow& row : rows_) {
    if (stops_asked_.count(row.stop_path) == 0) continue;
    still_asked.insert(row.stop_path);
    row.stopping = true;
  }
  stops_asked_ = still_asked;  // a row that is gone has stopped

  const int active = active_job_count(rows_);
  const bool working = active > 0;
  summary_label_->set_full_text(QString::fromStdString(job_strip_summary(rows_)));
  stop_btn_->setVisible(working);
  list_btn_->setVisible(working);
  open_btn_->setVisible(!working && !rows_.empty());
  if (!working) {
    // Only what waits for review: nothing to stop and a list of one row, so the one button
    // goes straight to the screen that shows it.
    progress_bar_->hide();
    if (!rows_.empty()) open_btn_->setText(JobListPanel::open_text(rows_.front().screen));
  } else {
    const JobListRow& first = rows_.front();  // work in progress comes before the review queue
    progress_bar_->setVisible(first.progress >= 0.0);
    progress_bar_->setValue(static_cast<int>(std::lround(std::max(first.progress, 0.0) * 100.0)));
    stop_btn_->setText(QString::fromStdString(stop_button_text(first)));
    stop_btn_->setEnabled(!first.stopping);
    stop_btn_->setAccessibleName(QString::fromStdString(first.stop_label + " " + first.title));
    // The caret says it opens upwards, as the header's task button says it opens.
    list_btn_->setText(active == 1 ? tr("1 job ▴") : tr("%1 jobs ▴").arg(active));
    list_btn_->setAccessibleName(active == 1 ? tr("1 job in progress: show the list")
                                             : tr("%1 jobs in progress: show the list").arg(active));
  }
  // Shown last: the strip is never laid out with the buttons of the state it has just left.
  setVisible(!rows_.empty());
  if (panel_) {
    // Built again, or a line that now needs more room: the list is put back where it hangs.
    // Otherwise it stays as it is, so nothing moves under the pointer.
    const bool rebuilt = panel_->set_rows(rows_);
    if (panel_->isVisible() && (rebuilt || panel_->sizeHint().width() > panel_->width())) place_list();
  }
  emit jobs_changed(active);
}

void PipelineStatusStrip::stop(const QString& stop_path) {
  if (!api_ || stop_path.isEmpty()) return;
  const std::string path = stop_path.toStdString();
  stops_asked_.insert(path);
  rebuild();
  api_->post_json(stop_path, QJsonObject{}, this, [this, path](const ApiResponse& res) {
    if (res.ok) {
      refresh();
      return;
    }
    stops_asked_.erase(path);  // refused: the button works again
    rebuild();
  });
}

void PipelineStatusStrip::show_list(QWidget* anchor) {
  if (!panel_) {
    panel_ = new JobListPanel(this);
    connect(panel_, &JobListPanel::stop_requested, this, &PipelineStatusStrip::stop);
    connect(panel_, &JobListPanel::open_requested, this, &PipelineStatusStrip::open_screen_requested);
  }
  anchor_ = anchor;
  panel_->set_rows(rows_);
  place_list();
  panel_->show();
  // Showing it is what gives its text the theme's fonts, and so its real size: once more.
  place_list();
  // The keyboard is on the list, not on a button: Tab goes to the first one, Esc closes, and
  // a key meant for the window does not cancel a job.
  panel_->setFocus(Qt::PopupFocusReason);
  ask_review_queue();
}

// Above what it hangs from, right edges together, and never outside the window.
void PipelineStatusStrip::place_list() {
  const QWidget* top = window();
  const QRect frame(top->mapToGlobal(QPoint(0, 0)), top->size());
  const int gap = ui::theme_px(this, QStringLiteral("space_sm"));
  const int widest = std::max(1, frame.width() - 2 * gap);
  panel_->setMinimumWidth(std::min(widest, ui::theme_px(this, QStringLiteral("row_height")) * 16));
  panel_->resize(panel_->sizeHint().boundedTo(QSize(widest, frame.height())));

  // The strip's own button: the list button, or the open button while that one is put away.
  const QWidget* own = !isVisible() ? nullptr : (list_btn_->isVisible() ? list_btn_ : open_btn_);
  const QWidget* from = anchor_ && anchor_->isVisible() ? anchor_.data() : own;
  const QPoint corner = from ? from->mapToGlobal(QPoint(from->width(), 0)) : frame.bottomRight();
  const int left = frame.left() + gap;
  const int x = std::max(left, std::min(corner.x(), frame.right() - gap) - panel_->width());
  const int y = std::max(frame.top() + gap, corner.y() - panel_->height() - gap);
  panel_->move(x, y);
}

}  // namespace rp::dashboard
