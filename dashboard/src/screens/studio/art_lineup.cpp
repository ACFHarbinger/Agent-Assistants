#include "screens/studio/art_lineup.hpp"

#include <QBuffer>
#include <QCryptographicHash>
#include <QFutureWatcher>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>

#include "screens/figure_lab/canvas2d/figure_canvas2d.hpp"
#include "screens/figure_lab/screen/figure_lab_panes.hpp"
#include "ui/frame/layout_store.hpp"
#include "ui/theme/theme_colors.hpp"

namespace rp::dashboard::studio {
namespace fl = figure_lab;
namespace {
constexpr int kMaxLoads = 3;
constexpr int kLabels = 66;
constexpr int kTop = 34;

struct Thumb {
  QSize size;
  QString sha;
  QImage image;
};

Thumb decode(QByteArray bytes) {
  QBuffer device(&bytes);
  device.open(QIODevice::ReadOnly);
  QImageReader reader(&device);
  const QSize size = reader.size();
  if (!size.isValid() || size.width() <= 0 || size.height() <= 0) return {};
  reader.setScaledSize(size.boundedTo(size.scaled(512, 960, Qt::KeepAspectRatio)));
  return {size, QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()),
          reader.read()};
}

void calibrate(LineupEntry& row, const fl::CanvasLandmarks& lm, const QSize& original) {
  if (!lm.is_placed(fl::kPlacedCrown) || !lm.is_placed(fl::kPlacedFloor) ||
      !(lm.frame.floor_y > lm.frame.crown_y)) {
    row.note = QObject::tr("Mark crown and floor");
    return;
  }
  const double sx = double(row.image.width()) / original.width();
  const double sy = double(row.image.height()) / original.height();
  row.frame = fl::ImageFrame{lm.frame.centre_x * sx, lm.frame.floor_y * sy, lm.frame.crown_y * sy};
  row.note = row.subject.targets.height_cm ? QObject::tr("Card scale") : QObject::tr("No card height");
}
}  // namespace

ArtLineup::ArtLineup(fl::FigureLabWidget* lab, QWidget* parent) : QWidget(parent), lab_(lab) {
  connect(lab_, &fl::FigureLabWidget::leavingSubject, this, [this] {
    if (order_.contains(lab_->current_id())) captureCurrent();
  });
  auto* layout = new QHBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  auto* rail = new QWidget(this);
  rail->setMaximumWidth(260);
  auto* left = new QVBoxLayout(rail);
  left->setContentsMargins(0, 0, 0, 0);
  auto* filter = new QLineEdit(rail);
  filter->setObjectName("studioLineupFilter");
  filter->setPlaceholderText(tr("Find a character"));
  left->addWidget(filter);
  list_ = new QListWidget(rail);
  list_->setObjectName("studioMembers");
  list_->setAccessibleName(tr("Characters in the lineup"));
  list_->setUniformItemSizes(true);
  left->addWidget(list_, 1);
  auto* buttons = new QHBoxLayout;
  auto* all = new QPushButton(tr("Add visible"), rail);
  auto* clear = new QPushButton(tr("Clear"), rail);
  buttons->addWidget(all);
  buttons->addWidget(clear);
  left->addLayout(buttons);
  layout->addWidget(rail);
  auto* content = new QVBoxLayout;
  summary_ = new QLabel(this);
  summary_->setWordWrap(true);
  content->addWidget(summary_);
  scroll_ = new QScrollArea(this);
  scroll_->setWidgetResizable(true);
  scroll_->setFrameShape(QFrame::NoFrame);
  stage_ = new QWidget;
  stage_->setObjectName("studioLineupStage");
  stage_->setAccessibleName(tr("Cast on a common floor. Double-click to measure a figure."));
  scroll_->setWidget(stage_);
  stage_->installEventFilter(this);
  scroll_->viewport()->installEventFilter(this);
  content->addWidget(scroll_, 1);
  auto* hint = new QLabel(tr("Double-click a figure or press Enter on a name to set its frame. "
                            "Unscaled thumbnails are shown separately."), this);
  hint->setWordWrap(true);
  content->addWidget(hint);
  layout->addLayout(content, 1);
  connect(filter, &QLineEdit::textChanged, this, [this](const QString& query) {
    for (int i = 0; i < list_->count(); ++i)
      list_->item(i)->setHidden(!list_->item(i)->text().contains(query, Qt::CaseInsensitive));
  });
  connect(list_, &QListWidget::itemChanged, this, [this] { rebuild(); });
  connect(list_, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
    const auto id = item->data(Qt::UserRole).toString();
    const auto row = rows_.value(id);
    if (row) emit inspect(id, row->lock, row->side);
  });
  connect(all, &QPushButton::clicked, this, [this] {
    QStringList ids;
    for (int i = 0; i < list_->count(); ++i)
      if (!list_->item(i)->isHidden()) ids << list_->item(i)->data(Qt::UserRole).toString();
    include(ids);
  });
  connect(clear, &QPushButton::clicked, this, [this] {
    const QSignalBlocker block(list_);
    for (int i = 0; i < list_->count(); ++i) list_->item(i)->setCheckState(Qt::Unchecked);
    rebuild();
  });
  connect(scroll_->horizontalScrollBar(), &QScrollBar::valueChanged, this, [this] { loadVisible(); });
}

const LineupEntry* ArtLineup::entry(const QString& id) const { return rows_.value(id).get(); }
QStringList ArtLineup::members() const { return order_; }

void ArtLineup::populate() {
  const QSignalBlocker block(list_);
  const auto query = findChild<QLineEdit*>("studioLineupFilter")->text();
  list_->clear();
  rows_.clear();
  for (const auto& subject : lab_->subjects()) {
    auto row = std::make_shared<LineupEntry>();
    row->subject = subject;
    rows_.insert(subject.id, row);
    auto* item = new QListWidgetItem(subject.name + "   " + fl::height_text(subject.targets), list_);
    item->setData(Qt::UserRole, subject.id);
    item->setHidden(!item->text().contains(query, Qt::CaseInsensitive));
    item->setCheckState(order_.contains(subject.id) ? Qt::Checked : Qt::Unchecked);
  }
  rebuild();
}

void ArtLineup::resetImages() {
  for (auto& row : rows_) {
    auto fresh = std::make_shared<LineupEntry>();
    fresh->subject = row->subject;
    fresh->lock = row->lock;
    fresh->side = row->side;
    row = fresh;
  }
  stage_->update();
}

void ArtLineup::include(const QStringList& ids, bool replace) {
  const QSignalBlocker block(list_);
  for (int i = 0; i < list_->count(); ++i) {
    auto* item = list_->item(i);
    if (ids.contains(item->data(Qt::UserRole).toString())) item->setCheckState(Qt::Checked);
    else if (replace) item->setCheckState(Qt::Unchecked);
  }
  rebuild();
}

void ArtLineup::setReference(double cm, double tolerance) {
  reference_ = cm;
  tolerance_ = tolerance;
  stage_->update();
}

void ArtLineup::captureCurrent() {
  const auto* subject = lab_->current_subject();
  const auto* pane = lab_->pane2d();
  if (!subject || !pane->hasImage() || !rows_.contains(subject->id)) return;
  auto row = std::make_shared<LineupEntry>();
  row->subject = *subject;
  row->lock = lab_->concept_index();
  row->side = pane->side();
  row->requested = true;
  if (lab_->concept_may_be_masked()) {
    row->note = tr("Masked concept");
  } else {
    row->image = pane->sourceImage().scaled(512, 960, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    calibrate(*row, pane->landmarks(), pane->imageSize());
  }
  rows_[subject->id] = row;
}

void ArtLineup::activate() {
  captureCurrent();
  if (order_.isEmpty()) include({lab_->current_id()});
  rebuild();
}

int ArtLineup::cellWidth() const {
  const int count = std::max(1, int(order_.size()));
  return std::clamp(scroll_->viewport()->width() / count, 186, 490);
}

void ArtLineup::rebuild() {
  order_.clear();
  for (int i = 0; i < list_->count(); ++i) {
    const auto* item = list_->item(i);
    if (item->checkState() == Qt::Checked) order_ << item->data(Qt::UserRole).toString();
  }
  summary_->setText(tr("%1 selected   ·   One floor and one centimetre scale   ·   Original locks")
                    .arg(order_.size()));
  stage_->setMinimumWidth(int(order_.size()) * cellWidth());
  stage_->update();
  loadVisible();
}

void ArtLineup::loadVisible() {
  if (!isVisible()) return;
  const int x = scroll_->horizontalScrollBar()->value();
  const int last = std::min(int(order_.size()), (x + scroll_->viewport()->width()) / cellWidth() + 2);
  for (int i = x / cellWidth(); i < last && in_flight_ < kMaxLoads; ++i) {
    const auto row = rows_.value(order_[i]);
    if (row && !row->requested) fetch(row);
  }
}

void ArtLineup::finished() {
  --in_flight_;
  stage_->update();
  QTimer::singleShot(0, this, &ArtLineup::loadVisible);
}

void ArtLineup::fetch(const Row& row) {
  row->requested = true;
  if (row->lock < 0 || row->lock >= row->subject.concepts.size()) {
    row->note = tr("No concept lock");
    return;
  }
  ++in_flight_;
  row->note = tr("Loading…");
  const auto ref = row->subject.concepts[row->lock];
  const bool safe = common::LayoutStore::load_filter_bool("atlas", "safe_share", false);
  QPointer<ArtLineup> self(this);
  lab_->fetch_art_data(fl::art_request_path(ref.art_url, safe), false,
      [self, row, ref, safe](const fl::LabReply& reply) {
    if (!self) return;
    if (!reply.ok) {
      row->note = self->tr("Art unavailable");
      return self->finished();
    }
    auto* watcher = new QFutureWatcher<Thumb>(self);
    connect(watcher, &QFutureWatcher<Thumb>::finished, self, [self, row, watcher, ref, safe] {
      watcher->deleteLater();
      const auto thumb = watcher->result();
      if (thumb.image.isNull() || (safe && thumb.sha != ref.sha256)) {
        row->note = thumb.image.isNull() ? self->tr("Unreadable concept") : self->tr("Masked concept");
        return self->finished();
      }
      row->image = thumb.image;
      const auto asset = fl::concept_asset_key(ref, row->side);
      if (asset.isEmpty()) {
        row->note = self->tr("No landmark key");
        return self->finished();
      }
      self->lab_->fetch_art_data(fl::landmarks_get_path(row->subject.id, asset), true,
          [self, row, thumb](const fl::LabReply& marks) {
        if (!self) return;
        row->note = self->tr("Mark crown and floor");
        if (marks.ok) {
          if (!fl::landmarks_mismatch(marks.json, thumb.sha, thumb.size).isEmpty()) {
            row->note = self->tr("Stale landmarks");
          } else if (const auto lm = fl::landmarks_from_json(marks.json)) {
            calibrate(*row, *lm, thumb.size);
          }
        } else if (marks.status != 404) {
          row->note = self->tr("Landmarks unavailable");
        }
        self->finished();
      });
    });
    watcher->setFuture(QtConcurrent::run(decode, reply.bytes));
  });
}

bool ArtLineup::eventFilter(QObject* object, QEvent* event) {
  if (object == stage_ && event->type() == QEvent::Paint) {
    paintStage(static_cast<QPaintEvent*>(event)->rect());
    return true;
  }
  if (object == stage_ && event->type() == QEvent::MouseButtonDblClick) {
    const int i = int(static_cast<QMouseEvent*>(event)->position().x()) / cellWidth();
    if (i >= 0 && i < order_.size()) {
      const auto row = rows_.value(order_[i]);
      emit inspect(order_[i], row->lock, row->side);
    }
    return true;
  }
  if (object == scroll_->viewport() &&
      (event->type() == QEvent::Resize || event->type() == QEvent::Show)) {
    QTimer::singleShot(0, this, &ArtLineup::rebuild);
  }
  return QWidget::eventFilter(object, event);
}

void ArtLineup::paintStage(const QRect& dirty) {
  QPainter p(stage_);
  const auto text = ui::theme_color(this, "text");
  const auto accent = ui::theme_color(this, "info");
  p.fillRect(dirty, ui::theme_color(this, "surface"));
  p.setRenderHint(QPainter::SmoothPixmapTransform);
  p.setPen(text);
  if (order_.isEmpty()) {
    p.drawText(stage_->rect(), Qt::AlignCenter, tr("Check two or more names to compare their heights."));
    return;
  }
  const int w = cellWidth();
  const int floor = stage_->height() - kLabels;
  double tallest = std::max(1., reference_ * (1 + tolerance_));
  for (const auto& id : order_)
    tallest = std::max(tallest, rows_.value(id)->subject.targets.height_cm.value_or(0.));
  const double ppcm = std::max(1, floor - kTop) / tallest;
  const auto line = [&](double cm, QColor colour, Qt::PenStyle style) {
    p.setPen(QPen(colour, 1, style));
    const auto y = floor - cm * ppcm;
    p.drawLine(QPointF(dirty.left(), y), QPointF(dirty.right(), y));
  };
  for (int i = dirty.left() / w; i < order_.size() && i * w <= dirty.right(); ++i) {
    const auto& row = *rows_.value(order_[i]);
    const double height = row.subject.targets.height_cm.value_or(0);
    const int x = i * w;
    const QRect cell(x, 0, w, floor);
    p.save();
    p.setClipRect(cell);
    const auto pos = row.frame ? fl::lineup_placement(*row.frame, height, ppcm, cell.center().x(), floor)
                               : std::nullopt;
    if (pos) {
      p.drawImage(QRectF(QPointF(pos->left, pos->top), QSizeF(row.image.size()) * pos->scale), row.image);
    } else {
      const auto size = row.image.size().scaled(w - 26, std::max(1, floor / 3), Qt::KeepAspectRatio);
      if (!row.image.isNull())
        p.drawImage(QRect(QPoint(cell.center().x() - size.width() / 2, cell.center().y() - size.height() / 2),
                          size), row.image);
      p.setPen(text);
      p.drawText(cell.adjusted(0, floor / 2, 0, 0), Qt::AlignCenter, tr("Unscaled"));
    }
    p.restore();
    p.setPen(text);
    const QString title = row.subject.name + "  ·  " + fl::height_text(row.subject.targets);
    p.drawText(QRect(x, floor + 5, w, 24), Qt::AlignCenter,
               p.fontMetrics().elidedText(title, Qt::ElideRight, w - 8));
    p.drawText(QRect(x, floor + 29, w, 24), Qt::AlignCenter, row.note);
  }
  for (int cm = 20; cm <= std::min(500., tallest); cm += 20) {
    line(cm, ui::theme_color(this, "border_strong"), Qt::DotLine);
    p.setPen(text);
    p.drawText(scroll_->horizontalScrollBar()->value() + 5, floor - qRound(cm * ppcm) - 3,
               QString::number(cm));
  }
  if (reference_ > 0) {
    QColor shade = accent;
    shade.setAlpha(50);
    const double y = floor - reference_ * ppcm;
    const double half = reference_ * tolerance_ * ppcm;
    p.fillRect(QRectF(dirty.left(), y - half, dirty.width(), 2 * half), shade);
    line(reference_, accent, Qt::SolidLine);
  }
  line(0, text, Qt::SolidLine);
}
}  // namespace rp::dashboard::studio
