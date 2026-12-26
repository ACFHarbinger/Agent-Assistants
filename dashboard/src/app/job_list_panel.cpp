#include "app/job_list_panel.hpp"

#include <QEvent>
#include <QGridLayout>
#include <QProgressBar>
#include <QPushButton>
#include <QResizeEvent>
#include <QSizePolicy>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

#include "core/nav_registry.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard {

ElidedLabel::ElidedLabel(QWidget* parent) : QLabel(parent) { setTextFormat(Qt::PlainText); }

void ElidedLabel::set_full_text(const QString& text) {
  if (text == full_) return;
  full_ = text;
  updateGeometry();
  fit();
}

// The room the whole text needs: a pixel more than its rounded width. Qt's eliding measures in
// fractions of a pixel, and cuts a line that is given exactly the rounded width.
int ElidedLabel::text_width() const { return fontMetrics().horizontalAdvance(full_) + 1; }

QSize ElidedLabel::sizeHint() const {
  ensurePolished();  // the theme sets the font
  const QMargins around = contentsMargins();
  return {text_width() + around.left() + around.right(), fontMetrics().height() + around.top() + around.bottom()};
}

QSize ElidedLabel::minimumSizeHint() const { return {0, sizeHint().height()}; }

void ElidedLabel::resizeEvent(QResizeEvent* event) {
  QLabel::resizeEvent(event);
  fit();
}

void ElidedLabel::changeEvent(QEvent* event) {
  QLabel::changeEvent(event);
  if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) fit();
}

void ElidedLabel::fit() {
  const QString shown = fontMetrics().elidedText(full_, Qt::ElideRight, contentsRect().width());
  if (shown != text()) setText(shown);
  setToolTip(shown == full_ ? QString() : full_);
}

// "Open Extract": the button names the screen as the sidebar does.
QString JobListPanel::open_text(const std::string& screen_id) {
  for (const ScreenDescriptor& screen : default_screen_descriptors()) {
    if (screen.id == screen_id) return tr("Open %1").arg(QString::fromStdString(screen.label));
  }
  return tr("Open screen");
}

namespace {

const char kStop[] = "jobListRowStop";
const char kOpen[] = "jobListRowOpen";

// Which job or run a row is, wherever it stands in the list.
std::string key_of(const JobListRow& row) {
  return std::to_string(static_cast<int>(row.source)) + ":" + row.id;
}

// The same jobs in the same order: the widgets can stay. Which buttons a row has follows from
// which job it is, so the jobs are all that is compared.
bool same_jobs(const std::vector<JobListRow>& a, const std::vector<JobListRow>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (key_of(a[i]) != key_of(b[i])) return false;
  }
  return true;
}

}  // namespace

JobListPanel::JobListPanel(QWidget* parent) : QFrame(parent, Qt::Popup) {
  setObjectName(QStringLiteral("jobListPanel"));
  setAccessibleName(tr("Jobs"));
  auto* column = new QVBoxLayout(this);
  ui::theme_gaps(this, column, "space_lg", {"space_xl"});

  auto* heading = new QLabel(tr("Jobs"), this);
  heading->setObjectName(QStringLiteral("jobListHeading"));
  ui::set_on_surface(heading);
  ui::set_text_role(heading, "section");
  column->addWidget(heading);

  empty_ = new QLabel(tr("Nothing is running."), this);
  empty_->setObjectName(QStringLiteral("jobListEmpty"));
  ui::set_on_surface(empty_);
  ui::set_label_tone(empty_, "muted");
  column->addWidget(empty_);

  grid_ = new QGridLayout();
  grid_->setColumnStretch(0, 1);
  ui::theme_grid_gaps(this, grid_, "space_lg", "space_lg");
  column->addLayout(grid_);
}

bool JobListPanel::set_rows(const std::vector<JobListRow>& rows) {
  const bool rebuilt = !same_jobs(rows_, rows);
  if (rebuilt) build(rows);
  rows_ = rows;
  empty_->setVisible(rows_.empty());
  for (size_t i = 0; i < rows_.size(); ++i) {
    const JobListRow& row = rows_[i];
    const RowWidgets& w = widgets_[i];
    w.title->setText(QString::fromStdString(row.title));
    w.status->set_full_text(QString::fromStdString(job_row_status(row)));
    w.bar->setVisible(row.progress >= 0.0);
    w.bar->setValue(static_cast<int>(std::lround(std::max(row.progress, 0.0) * 100.0)));
    if (w.stop != nullptr) {
      w.stop->setText(QString::fromStdString(stop_button_text(row)));
      w.stop->setEnabled(!row.stopping);
      w.stop->setAccessibleName(QString::fromStdString(row.stop_label + " " + row.title));
    }
  }
  // A changed line tells its own row's layout at once; the row tells the list's layout only
  // when its own is redone, a turn of the event loop later. The list is measured before
  // that, so both are redone here. A layout nothing changed in returns at once.
  for (const RowWidgets& w : widgets_) w.words->layout()->activate();
  layout()->activate();
  return rebuilt;
}

void JobListPanel::build(const std::vector<JobListRow>& rows) {
  // Where the keyboard is in the list, to put it back on the same job's button.
  std::string focus_key;
  bool on_stop = false;
  const QWidget* held = focusWidget();
  for (size_t i = 0; held != nullptr && i < widgets_.size() && i < rows_.size(); ++i) {
    if (held != widgets_[i].stop && held != widgets_[i].open) continue;
    focus_key = key_of(rows_[i]);
    on_stop = held == widgets_[i].stop;
  }
  for (const RowWidgets& old : widgets_) {
    for (QWidget* gone : {static_cast<QWidget*>(old.words), static_cast<QWidget*>(old.stop),
                          static_cast<QWidget*>(old.open)}) {
      if (gone == nullptr) continue;
      grid_->removeWidget(gone);
      gone->hide();
      gone->deleteLater();  // a click on one of these buttons may be what brought us here
    }
  }
  widgets_.clear();
  QPushButton* focus_to = nullptr;
  for (const JobListRow& row : rows) {
    const RowWidgets made = build_row(row, static_cast<int>(widgets_.size()));
    widgets_.push_back(made);
    if (focus_key.empty() || key_of(row) != focus_key) continue;
    // A Stop that is already under way is greyed out and cannot hold the keyboard.
    if (!(on_stop && row.stopping)) focus_to = on_stop ? made.stop : made.open;
  }
  // A widget made under a parent that is showing stays hidden until the next turn of the
  // event loop, without the theme's fonts. Whoever places the list measures it before that,
  // and a hidden widget cannot be given the keyboard: so they are shown here.
  if (isVisible()) {
    for (const RowWidgets& made : widgets_) {
      made.words->show();
      if (made.stop != nullptr) made.stop->show();
      if (made.open != nullptr) made.open->show();
    }
  }
  if (focus_key.empty()) return;
  // Back on the same job's button. If that job is gone the list itself takes the keyboard:
  // never another job's Stop, which a key already on its way down would press.
  if (focus_to != nullptr) {
    focus_to->setFocus(Qt::OtherFocusReason);
  } else {
    setFocus(Qt::OtherFocusReason);
  }
}

JobListPanel::RowWidgets JobListPanel::build_row(const JobListRow& row, int at_row) {
  RowWidgets made;
  // The title, the status line and the progress under them share the room the buttons leave.
  made.words = new QFrame(this);
  made.words->setObjectName(QStringLiteral("jobListRow"));
  auto* words = new QVBoxLayout(made.words);
  ui::theme_gaps(made.words, words, "space_xs", {"0"});
  made.title = new QLabel(made.words);
  made.title->setObjectName(QStringLiteral("jobListRowTitle"));
  made.title->setTextFormat(Qt::PlainText);
  ui::set_on_surface(made.title);
  ui::set_text_role(made.title, "section");
  made.status = new ElidedLabel(made.words);
  made.status->setObjectName(QStringLiteral("jobListRowStatus"));
  ui::set_on_surface(made.status);
  ui::set_caption(made.status);
  made.bar = new QProgressBar(made.words);
  made.bar->setObjectName(QStringLiteral("jobListRowProgress"));
  made.bar->setRange(0, 100);
  made.bar->setTextVisible(false);
  // A row is as tall with no progress as with it: the rows under it do not jump when the
  // first percent arrives.
  QSizePolicy keep = made.bar->sizePolicy();
  keep.setRetainSizeWhenHidden(true);
  made.bar->setSizePolicy(keep);
  QProgressBar* bar = made.bar;
  const auto size_bar = [bar] { bar->setFixedHeight(ui::theme_px(bar, QStringLiteral("space_md"))); };
  size_bar();
  ui::follow_theme(bar, QStringLiteral("rowBarHeight"), size_bar);
  words->addWidget(made.title);
  words->addWidget(made.status);
  words->addWidget(made.bar);
  grid_->addWidget(made.words, at_row, 0);

  if (!row.stop_path.empty()) {
    made.stop = new QPushButton(this);
    made.stop->setObjectName(QString::fromLatin1(kStop));
    const QString path = QString::fromStdString(row.stop_path);
    connect(made.stop, &QPushButton::clicked, this, [this, path] { emit stop_requested(path); });
    grid_->addWidget(made.stop, at_row, 1, Qt::AlignVCenter);
  }
  if (!row.screen.empty()) {
    made.open = new QPushButton(JobListPanel::open_text(row.screen), this);
    made.open->setObjectName(QString::fromLatin1(kOpen));
    const QString screen = QString::fromStdString(row.screen);
    connect(made.open, &QPushButton::clicked, this, [this, screen] {
      close();
      emit open_requested(screen);
    });
    grid_->addWidget(made.open, at_row, 2, Qt::AlignVCenter);
  }
  return made;
}

const JobListPanel::RowWidgets* JobListPanel::at(int row) const {
  if (row < 0 || row >= static_cast<int>(widgets_.size())) return nullptr;
  return &widgets_[static_cast<size_t>(row)];
}

QPushButton* JobListPanel::stop_button(int row) const { return at(row) ? at(row)->stop : nullptr; }
QPushButton* JobListPanel::open_button(int row) const { return at(row) ? at(row)->open : nullptr; }
QProgressBar* JobListPanel::progress_bar(int row) const { return at(row) ? at(row)->bar : nullptr; }

QString JobListPanel::row_text(int row) const {
  if (row < 0 || row >= static_cast<int>(widgets_.size())) return {};
  const RowWidgets& shown = widgets_[static_cast<size_t>(row)];
  return shown.title->text() + QStringLiteral(" · ") + shown.status->full_text();
}

}  // namespace rp::dashboard
