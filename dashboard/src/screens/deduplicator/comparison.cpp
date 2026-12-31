#include "comparison.hpp"

#include <QComboBox>
#include <QFileInfo>
#include <QGridLayout>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QObject>
#include <QStackedWidget>
#include <QStringList>
#include <QTimer>

#include "model.hpp"
#include "ui/theme/theme_metrics.hpp"
#ifdef DEDUP_WITH_INSPECT
#include "screens/inspect/inspect_screen.hpp"
#endif

namespace rp::dashboard::deduplicator {

Comparison::Comparison(QWidget* parent) : QWidget(parent) {
  auto* layout = new QGridLayout(this);
  ui::theme_gaps(this, layout, nullptr, {"space_lg", "0", "0", "0"});
  auto* top = new QHBoxLayout;
  heading_ = new QLabel(this);
  heading_->setTextFormat(Qt::PlainText);
  heading_->setWordWrap(true);
  mode_ = new QComboBox(this);
  mode_->setObjectName("dedupMode");
  mode_->setAccessibleName(tr("Comparison mode"));
  mode_->addItem(tr("Side by side"));
  top->addWidget(heading_, 1);
  top->addWidget(mode_);
  layout->addLayout(top, 0, 0, 1, 2);
  stack_ = new QStackedWidget(this);
  layout->addWidget(stack_, 1, 0, 1, 2);
  layout->setRowStretch(1, 1);
  auto* side = new QWidget(stack_);
  auto* columns = new QHBoxLayout(side);
  columns->setContentsMargins(0, 0, 0, 0);
  stack_->addWidget(side);
  for (int i = 0; i < 2; ++i) {
    auto* label = view_[i] = new QLabel(side);
    label->setAlignment(Qt::AlignCenter);
    label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    label->setMinimumSize(118, 100);
    label->setBackgroundRole(QPalette::Base);
    label->setAutoFillBackground(true);
    label->setAccessibleName(i ? tr("Proposed copy") : tr("Recommended keep"));
    columns->addWidget(label, 1);
    auto* caption = new QLabel(i ? tr("Proposed copy") : tr("Recommended keep"), this);
    auto font = caption->font();
    font.setBold(true);
    caption->setFont(font);
    layout->addWidget(caption, 2, i);
    auto* text = details_[i] = new QLabel(this);
    text->setTextFormat(Qt::PlainText);
    text->setTextInteractionFlags(Qt::TextSelectableByMouse);
    text->setWordWrap(true);
    text->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    layout->addWidget(text, 3, i, Qt::AlignTop);
    auto* hash = hashes_[i] = new QLineEdit(this);
    hash->setReadOnly(true);
    hash->setAccessibleName(i ? tr("Copy SHA-256") : tr("Keeper SHA-256"));
    hash->setPlaceholderText(tr("SHA-256"));
    layout->addWidget(hash, 4, i);
    layout->setColumnStretch(i, 1);
  }
  timer_ = new QTimer(this);
#ifdef DEDUP_WITH_INSPECT
  canvas_ = new inspect::InspectCanvasWidget(stack_);
  stack_->addWidget(canvas_);
  mode_->addItem(tr("Swipe"), static_cast<int>(inspect::Mode::Swipe));
  mode_->addItem(tr("Blink"), static_cast<int>(inspect::Mode::Blink));
  mode_->addItem(tr("Difference"), static_cast<int>(inspect::Mode::Diff));
  connect(timer_, &QTimer::timeout, this, [this] {
    if (canvas_->isVisible()) canvas_->toggle_blink();
  });
#endif
  connect(mode_, &QComboBox::currentIndexChanged, this, [this] { changeMode(); });
  display(nullptr);
}

namespace {
void load_preview(QLabel* view, QImage& photo, const QString& path) {
  QImageReader reader(path);
  reader.setAutoTransform(true);
  const auto size = reader.size();
  if (size.width() > 900 || size.height() > 900)
    reader.setScaledSize(size.scaled(900, 900, Qt::KeepAspectRatio));
  photo = reader.read();
  if (photo.isNull()) view->setText(QObject::tr("Preview unavailable"));
}

QString distance_text(const Hint& hint) {
  QStringList parts;
  if (hint.dhash_bits) parts << QObject::tr("dHash %1").arg(*hint.dhash_bits);
  if (hint.phash_bits) parts << QObject::tr("pHash %1").arg(*hint.phash_bits);
  if (hint.color_distance) parts << QObject::tr("colour %1").arg(*hint.color_distance);
  if (parts.isEmpty()) return QObject::tr("distances not in this report");
  return parts.join(QStringLiteral(" · "));
}
}  // namespace

void Comparison::display(const Pair* pair) {
  heading_->setText(pair ? tr("Group %1 · %2").arg(pair->group).arg(
                                QString::fromStdString(pair->keep.reason))
                          : tr("Select a proposed copy to compare it with its keeper."));
  for (int i = 0; i < 2; ++i) {
    photos_[i] = {};
    view_[i]->clear();
    details_[i]->clear();
    hashes_[i]->clear();
    if (!pair) {
      view_[i]->setText(i ? tr("Proposed copy") : tr("Recommended keep"));
      continue;
    }
    const auto& photo = i ? pair->copy : pair->keep;
    const auto path = QString::fromStdString(photo.path);
    load_preview(view_[i], photos_[i], path);
    const auto edited = photo.edited ? tr("Edit marked") : tr("No edit marker");
    const auto bytes = QLocale().formattedDataSize(QFileInfo(path).size());
    details_[i]->setText(tr("%1 × %2 · %3 · %4\n%5")
                             .arg(photo.width).arg(photo.height).arg(bytes, edited, path));
    if (i) details_[i]->setText(details_[i]->text() + "\n" + QString::fromStdString(photo.reason));
    details_[i]->setToolTip(path.toHtmlEscaped());
    hashes_[i]->setText("SHA-256  " + QString::fromStdString(photo.hash));
    hashes_[i]->setCursorPosition(0);
  }
  mode_->setEnabled(!photos_[0].isNull() && !photos_[1].isNull() && mode_->count() > 1);
  if (!mode_->isEnabled()) mode_->setCurrentIndex(0);
  changeMode();
}

void Comparison::display_hint(const Hint* hint) {
  heading_->setText(hint ? tr("Possible copy · %1 · not merged").arg(distance_text(*hint))
                         : tr("Select a proposed copy to compare it with its keeper."));
  for (int i = 0; i < 2; ++i) {
    photos_[i] = {};
    view_[i]->clear();
    details_[i]->clear();
    hashes_[i]->clear();
    if (!hint) {
      view_[i]->setText(i ? tr("Possible copy") : tr("Neighbour"));
      continue;
    }
    const auto path = QString::fromStdString(i ? hint->b : hint->a);
    load_preview(view_[i], photos_[i], path);
    const auto bytes = QLocale().formattedDataSize(QFileInfo(path).size());
    details_[i]->setText(tr("%1\n%2").arg(bytes, path));
    if (i) details_[i]->setText(details_[i]->text() + "\n" + QString::fromStdString(hint->note));
    details_[i]->setToolTip(path.toHtmlEscaped());
    const auto hash = i ? hint->sha256_b : hint->sha256_a;
    hashes_[i]->setText(hash.empty() ? tr("SHA-256 unknown")
                                    : "SHA-256  " + QString::fromStdString(hash));
    hashes_[i]->setCursorPosition(0);
  }
  mode_->setEnabled(!photos_[0].isNull() && !photos_[1].isNull() && mode_->count() > 1);
  if (!mode_->isEnabled()) mode_->setCurrentIndex(0);
  changeMode();
}

void Comparison::changeMode() {
  timer_->stop();
#ifdef DEDUP_WITH_INSPECT
  if (mode_->currentIndex() > 0) {
    stack_->setCurrentIndex(1);
    const auto mode = static_cast<inspect::Mode>(mode_->currentData().toInt());
    canvas_->set_mode(mode);
    canvas_->set_images(photos_[0], photos_[1]);
    canvas_->set_blink_show_b(false);
    if (mode == inspect::Mode::Blink) timer_->start(650);
    return;
  }
#endif
  stack_->setCurrentIndex(0);
  fit();
}

void Comparison::resizeEvent(QResizeEvent* event) {
  QWidget::resizeEvent(event);
  fit();
}

void Comparison::fit() {
  for (int i = 0; i < 2; ++i) {
    if (!photos_[i].isNull())
      view_[i]->setPixmap(QPixmap::fromImage(photos_[i]).scaled(
          view_[i]->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
  }
}

}  // namespace rp::dashboard::deduplicator
