#include "ui/charts/hub_charts.hpp"

#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPen>
#include <QPushButton>
#include <QStyle>
#include <QTimer>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

#include "ui/charts/hub_charts_detail.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::ui {

using namespace detail_hub_charts;

namespace {

QColor status_event_color(const QString& status, const ChartColors& colors) {
  const QString lower = status.toLower();
  if (lower.contains(QStringLiteral("fail")) || lower.contains(QStringLiteral("error"))) {
    return colors.error;
  }
  if (lower.contains(QStringLiteral("pause")) || lower.contains(QStringLiteral("pend")) ||
      lower.contains(QStringLiteral("wait")) || lower.contains(QStringLiteral("wake"))) {
    return colors.warn;
  }
  if (lower.contains(QStringLiteral("complet")) || lower.contains(QStringLiteral("done")) ||
      lower == QStringLiteral("ok") || lower.contains(QStringLiteral("approv"))) {
    return colors.ok;
  }
  return colors.info;
}

}  // namespace

// ============================================================================ ActivityScrubberWidget

class ActivityScrubberWidget::TrackCanvas : public QWidget {
 public:
  explicit TrackCanvas(QWidget* parent, std::function<void(int)> on_pick)
      : QWidget(parent), on_pick_(std::move(on_pick)) {
    setMouseTracking(true);
    setMinimumHeight(44);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  }

  void set_state(const std::vector<ScrubberEvent>* events, int cursor, const QColor& accent) {
    events_ = events;
    cursor_ = cursor;
    accent_ = accent;
    update();
  }

  QSize sizeHint() const override { return {420, 46}; }

 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const ChartColors c = resolve_colors(this, accent_);
    const QRectF r = QRectF(rect()).adjusted(14.0, 6.0, -14.0, -6.0);
    const qreal mid_y = r.center().y();

    // Base track bar.
    p.setPen(Qt::NoPen);
    QColor track_bg = c.border;
    track_bg.setAlpha(180);
    p.setBrush(track_bg);
    p.drawRoundedRect(QRectF(r.left(), mid_y - 3.0, r.width(), 6.0), 3.0, 3.0);

    // Subtle quarter ticks.
    p.setPen(QPen(c.muted, 1.0));
    for (int i = 0; i <= 4; ++i) {
      const qreal tx = r.left() + r.width() * (static_cast<qreal>(i) / 4.0);
      p.drawLine(QPointF(tx, mid_y + 6.0), QPointF(tx, mid_y + 11.0));
    }

    if (!events_ || events_->empty()) {
      p.setPen(c.muted);
      p.drawText(r, Qt::AlignCenter, QStringLiteral("No timeline events in this window"));
      return;
    }

    // Active progress fill up to cursor.
    if (cursor_ >= 0 && cursor_ < static_cast<int>(events_->size())) {
      const qreal pos = std::clamp((*events_)[static_cast<size_t>(cursor_)].normalized_pos, 0.0, 1.0);
      p.setPen(Qt::NoPen);
      p.setBrush(c.accent);
      p.drawRoundedRect(QRectF(r.left(), mid_y - 3.0, r.width() * pos, 6.0), 3.0, 3.0);
    }

    // Event ticks.
    for (size_t i = 0; i < events_->size(); ++i) {
      const auto& ev = (*events_)[i];
      const qreal pos = std::clamp(ev.normalized_pos, 0.0, 1.0);
      const qreal x = r.left() + r.width() * pos;
      const QColor ev_col = status_event_color(ev.status, c);
      const bool active = (static_cast<int>(i) == cursor_);

      if (active) {
        QColor halo = ev_col;
        halo.setAlpha(70);
        p.setPen(Qt::NoPen);
        p.setBrush(halo);
        p.drawEllipse(QPointF(x, mid_y), 10.0, 10.0);

        p.setPen(QPen(c.text, 1.8));
        p.setBrush(ev_col);
        p.drawEllipse(QPointF(x, mid_y), 5.5, 5.5);
      } else {
        p.setPen(Qt::NoPen);
        p.setBrush(ev_col);
        p.drawRoundedRect(QRectF(x - 2.0, mid_y - 8.0, 4.0, 16.0), 2.0, 2.0);
      }
    }
  }

  void mousePressEvent(QMouseEvent* event) override {
    if (event->button() == Qt::LeftButton) {
      dragging_ = true;
      pick_at(event->position().x());
      event->accept();
      return;
    }
    QWidget::mousePressEvent(event);
  }

  void mouseMoveEvent(QMouseEvent* event) override {
    if (dragging_) {
      pick_at(event->position().x());
      event->accept();
      return;
    }
    const int idx = nearest_index(event->position().x());
    if (idx >= 0 && events_ && idx < static_cast<int>(events_->size())) {
      const auto& ev = (*events_)[static_cast<size_t>(idx)];
      QToolTip::showText(
          event->globalPosition().toPoint(),
          QStringLiteral("%1 · %2 [%3]\n%4").arg(ev.actor, ev.label, ev.status, ev.timestamp_text),
          this);
    }
  }

  void mouseReleaseEvent(QMouseEvent* event) override {
    dragging_ = false;
    QWidget::mouseReleaseEvent(event);
  }

 private:
  int nearest_index(qreal x) const {
    if (!events_ || events_->empty()) return -1;
    const QRectF r = QRectF(rect()).adjusted(14.0, 6.0, -14.0, -6.0);
    if (r.width() <= 0.0) return 0;
    const double target = std::clamp((x - r.left()) / r.width(), 0.0, 1.0);
    int best = 0;
    double best_dist = 2.0;
    for (size_t i = 0; i < events_->size(); ++i) {
      const double pos = std::clamp((*events_)[i].normalized_pos, 0.0, 1.0);
      const double dist = std::abs(pos - target);
      if (dist < best_dist) {
        best_dist = dist;
        best = static_cast<int>(i);
      }
    }
    return best;
  }

  void pick_at(qreal x) {
    const int idx = nearest_index(x);
    if (idx >= 0 && on_pick_) on_pick_(idx);
  }

  const std::vector<ScrubberEvent>* events_ = nullptr;
  int cursor_ = -1;
  QColor accent_;
  bool dragging_ = false;
  std::function<void(int)> on_pick_;
};

ActivityScrubberWidget::ActivityScrubberWidget(QWidget* parent) : QWidget(parent) {
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

  auto* layout = new QVBoxLayout(this);
  theme_gaps(this, layout, "space_sm", {"space_lg", "space_md"});

  auto* top = new QHBoxLayout();
  theme_gaps(this, top, "space_sm");
  auto* title = new QLabel(QStringLiteral("Activity Timeline Replay"), this);
  QFont tf = title->font();
  tf.setBold(true);
  title->setFont(tf);
  top->addWidget(title);

  provenance_badge_ = new QLabel(provenance_label(Provenance::Unknown), this);
  provenance_badge_->setObjectName(QStringLiteral("scrubberProvenanceBadge"));
  provenance_badge_->setProperty("provenance", provenance_property_value(Provenance::Unknown));
  top->addWidget(provenance_badge_);
  top->addStretch(1);

  for (const QString& win : {QStringLiteral("1h"), QStringLiteral("24h"), QStringLiteral("7d"),
                             QStringLiteral("30d"), QStringLiteral("all")}) {
    auto* btn = new QPushButton(win, this);
    btn->setObjectName(QStringLiteral("scrubberWin_") + win);
    btn->setCheckable(true);
    btn->setAutoExclusive(false);
    connect(btn, &QPushButton::clicked, this, [this, win] { set_window(win); });
    top->addWidget(btn);
    window_buttons_[win] = btn;
  }
  layout->addLayout(top);

  track_ = new TrackCanvas(this, [this](int idx) {
    set_playing(false);
    set_cursor(idx);
  });
  track_->setObjectName(QStringLiteral("scrubberTrack"));
  layout->addWidget(track_);

  auto* controls = new QHBoxLayout();
  theme_gaps(this, controls, "space_sm");
  step_back_btn_ = new QPushButton(QStringLiteral("|<"), this);
  step_back_btn_->setObjectName(QStringLiteral("scrubberStepBack"));
  step_back_btn_->setToolTip(QStringLiteral("Previous event"));
  connect(step_back_btn_, &QPushButton::clicked, this, &ActivityScrubberWidget::step_backward);

  play_btn_ = new QPushButton(QStringLiteral("Play"), this);
  play_btn_->setObjectName(QStringLiteral("scrubberPlay"));
  connect(play_btn_, &QPushButton::clicked, this, [this] { set_playing(!playing_); });

  step_fwd_btn_ = new QPushButton(QStringLiteral(">|"), this);
  step_fwd_btn_->setObjectName(QStringLiteral("scrubberStepForward"));
  step_fwd_btn_->setToolTip(QStringLiteral("Next event"));
  connect(step_fwd_btn_, &QPushButton::clicked, this, &ActivityScrubberWidget::step_forward);

  readout_label_ = new QLabel(QStringLiteral("No events in this window."), this);
  readout_label_->setObjectName(QStringLiteral("scrubberReadout"));
  readout_label_->setWordWrap(false);

  controls->addWidget(step_back_btn_);
  controls->addWidget(play_btn_);
  controls->addWidget(step_fwd_btn_);
  controls->addWidget(readout_label_, 1);
  layout->addLayout(controls);

  play_timer_ = new QTimer(this);
  play_timer_->setObjectName(QStringLiteral("scrubberReplayTimer"));
  play_timer_->setInterval(900);
  connect(play_timer_, &QTimer::timeout, this, &ActivityScrubberWidget::on_playback_tick);

  update_window_buttons();
  update_controls();
}

void ActivityScrubberWidget::set_events(const std::vector<ScrubberEvent>& events) {
  set_playing(false);
  events_ = events;
  if (events_.empty()) {
    cursor_ = -1;
  } else if (cursor_ < 0 || cursor_ >= static_cast<int>(events_.size())) {
    cursor_ = static_cast<int>(events_.size()) - 1;
  }
  update_controls();
}

void ActivityScrubberWidget::set_window(const QString& window_id) {
  const QString next = is_valid_window(window_id) ? window_id : QStringLiteral("24h");
  const bool changed = (next != current_window_);
  current_window_ = next;
  update_window_buttons();
  if (changed) {
    emit window_changed(current_window_);
  }
}

void ActivityScrubberWidget::set_cursor(int index) {
  if (events_.empty()) {
    if (cursor_ != -1) {
      cursor_ = -1;
      update_controls();
      emit cursor_changed(cursor_);
    }
    return;
  }
  const int clamped = std::clamp(index, 0, static_cast<int>(events_.size()) - 1);
  if (clamped != cursor_) {
    cursor_ = clamped;
    update_controls();
    emit cursor_changed(cursor_);
  }
}

void ActivityScrubberWidget::set_playing(bool playing) {
  if (playing && (events_.empty() || reduced_motion_)) {
    playing = false;
  }
  playing_ = playing;
  if (playing_) {
    if (cursor_ < 0 || cursor_ >= static_cast<int>(events_.size()) - 1) {
      set_cursor(0);
    }
    play_timer_->start();
  } else {
    play_timer_->stop();
  }
  update_controls();
}

void ActivityScrubberWidget::set_reduced_motion(bool reduced) {
  if (reduced_motion_ == reduced) return;
  reduced_motion_ = reduced;
  if (reduced_motion_ && playing_) {
    set_playing(false);
  } else {
    update_controls();
  }
}

void ActivityScrubberWidget::set_accent_color(const QColor& color) {
  accent_override_ = color;
  track_->set_state(&events_, cursor_, accent_override_);
}

void ActivityScrubberWidget::step_forward() {
  set_playing(false);
  if (events_.empty()) return;
  set_cursor(cursor_ + 1);
}

void ActivityScrubberWidget::step_backward() {
  set_playing(false);
  if (events_.empty()) return;
  set_cursor(cursor_ <= 0 ? 0 : cursor_ - 1);
}

QPushButton* ActivityScrubberWidget::window_button(const QString& window_id) const {
  const auto it = window_buttons_.find(window_id);
  return it != window_buttons_.end() ? it->second : nullptr;
}

// The gaps between and around the three rows are 28 px at Comfortable: 128 and 118 px in all.
static int gaps_height(const QLayout* rows) {
  const QMargins sides = rows->contentsMargins();
  return sides.top() + sides.bottom() + 2 * rows->spacing();
}

QSize ActivityScrubberWidget::sizeHint() const { return {520, 100 + gaps_height(layout())}; }
QSize ActivityScrubberWidget::minimumSizeHint() const { return {320, 90 + gaps_height(layout())}; }

void ActivityScrubberWidget::update_window_buttons() {
  for (const auto& [win, btn] : window_buttons_) {
    const bool active = (win == current_window_);
    btn->setChecked(active);
    btn->setProperty("role", active ? QStringLiteral("primary") : QStringLiteral("ghost"));
    if (btn->style()) {
      btn->style()->unpolish(btn);
      btn->style()->polish(btn);
    }
  }
}

void ActivityScrubberWidget::update_controls() {
  const bool has = !events_.empty();
  step_back_btn_->setEnabled(has && cursor_ > 0);
  step_fwd_btn_->setEnabled(has && cursor_ + 1 < static_cast<int>(events_.size()));
  play_btn_->setEnabled(has && !reduced_motion_);
  play_btn_->setText(playing_ ? QStringLiteral("Pause") : QStringLiteral("Play"));
  play_btn_->setToolTip(reduced_motion_ ? QStringLiteral("Auto-replay paused (reduced motion enabled)")
                                        : QStringLiteral("Replay events in this window"));

  Provenance prov = Provenance::Unknown;
  if (has && cursor_ >= 0 && cursor_ < static_cast<int>(events_.size())) {
    const auto& ev = events_[static_cast<size_t>(cursor_)];
    prov = ev.provenance;
    QString line = QStringLiteral("[%1/%2] ").arg(cursor_ + 1).arg(events_.size());
    if (!ev.actor.isEmpty()) line += ev.actor + QStringLiteral(" · ");
    line += ev.label;
    if (!ev.status.isEmpty()) line += QStringLiteral(" [") + ev.status + QStringLiteral("]");
    if (!ev.timestamp_text.isEmpty()) line += QStringLiteral(" · ") + ev.timestamp_text;
    readout_label_->setText(line);
  } else {
    readout_label_->setText(QStringLiteral("No events in %1 window.").arg(current_window_));
  }

  provenance_badge_->setText(provenance_label(prov));
  provenance_badge_->setProperty("provenance", provenance_property_value(prov));
  if (provenance_badge_->style()) {
    provenance_badge_->style()->unpolish(provenance_badge_);
    provenance_badge_->style()->polish(provenance_badge_);
  }

  track_->set_state(&events_, cursor_, accent_override_);
}

void ActivityScrubberWidget::on_playback_tick() {
  if (!playing_ || events_.empty()) {
    set_playing(false);
    return;
  }
  if (cursor_ + 1 >= static_cast<int>(events_.size())) {
    set_playing(false);
    return;
  }
  set_cursor(cursor_ + 1);
}


}  // namespace rp::dashboard::ui
