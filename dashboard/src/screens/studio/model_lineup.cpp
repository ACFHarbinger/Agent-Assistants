#include "screens/studio/model_lineup.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QPointer>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>
#include <cmath>

#include "screens/figure_lab/screen/figure_lab_screen.hpp"
#include "screens/studio/studio_glb.hpp"
#include "ui/theme/theme_colors.hpp"

namespace rp::dashboard::studio {
namespace fl = figure_lab;
namespace {
struct Result {
  std::shared_ptr<const fl::FigureMesh> mesh;
  fl::Anatomy report;
  QString error;
  QString hash;
};

Result analyse(QByteArray bytes, std::shared_ptr<const fl::FigureMesh> mesh,
               const fl::CardTargets& card, const fl::AnatomyMarks& marks) {
  if (!mesh) {
    auto parsed = std::make_shared<fl::FigureMesh>();
    std::string err;
    if (!fl::parse_figure_glb({bytes.begin(), bytes.end()}, *parsed, &err, fl::kStudyTriangleLimit))
      return {{}, {}, QString::fromStdString(err), {}};
    mesh = std::move(parsed);
  }
  return {mesh, fl::measure_anatomy(*mesh, card, marks), {}, bytes.isEmpty() ? QString{} : sha256(bytes)};
}

QString mode(const ModelPose& pose) {
  if (pose.report.basis == fl::ScaleBasis::None) return {};
  if (pose.report.basis == fl::ScaleBasis::CardHeight) return QObject::tr("Card-calibrated");
  return pose.marks.file_metres ? QObject::tr("Manual metres") : QObject::tr("File metres · card check");
}
}  // namespace

void ModelLineup::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  QTimer::singleShot(0, this, &ModelLineup::loadNext);
}

void ModelLineup::populate() {
  const auto checked = order_;
  const QSignalBlocker blocker(list_);
  list_->clear();
  members_.clear();
  order_.clear();
  for (const auto& subject : lab_->subjects()) {
    if (subject.models.isEmpty()) continue;
    auto row = std::make_shared<ModelMember>();
    row->subject = subject;
    row->status = tr("Waiting for model…");
    members_.insert(subject.id, row);
    auto* item = new QListWidgetItem(subject.name, list_);
    item->setData(Qt::UserRole, subject.id);
    item->setCheckState(checked.contains(subject.id) ? Qt::Checked : Qt::Unchecked);
    item->setToolTip(tr("%1 · %2 models").arg(subject.id).arg(subject.models.size()));
  }
  current_ = lab_->current_id();
  rebuild();
}

void ModelLineup::activate(const QStringList& ids) {
  if (!ids.isEmpty()) include(ids, true);
  else if (order_.isEmpty()) include({lab_->current_id()});
  else if (order_.contains(lab_->current_id())) select(lab_->current_id());
  loadNext();
}

void ModelLineup::follow(const QString& id) {
  if (id == current_ || !member(id)) return;
  if (!order_.contains(id)) include({id});
  select(id);
  stage_->centreOn(id);
}

void ModelLineup::calibrate(const QString& id, int variant) {
  follow(id);
  if (current_ == id && variant >= 0 && variant < variant_->count()) variant_->setCurrentIndex(variant);
}

void ModelLineup::include(const QStringList& ids, bool replace) {
  const QSignalBlocker block(list_);
  for (int i = 0; i < list_->count(); ++i) {
    auto* item = list_->item(i);
    if (ids.contains(item->data(Qt::UserRole).toString())) item->setCheckState(Qt::Checked);
    else if (replace) item->setCheckState(Qt::Unchecked);
  }
  if (!ids.isEmpty() && member(ids.first())) current_ = ids.first();
  rebuild();
}

void ModelLineup::rebuild() {
  const QSignalBlocker block(reference_);
  auto previous = reference_->currentData().toString();
  reference_->clear();
  order_.clear();
  for (int i = 0; i < list_->count(); ++i) {
    auto* item = list_->item(i);
    const auto id = item->data(Qt::UserRole).toString();
    if (item->checkState() != Qt::Checked) continue;
    order_ << id;
    reference_->addItem(item->text(), id);
  }
  if (order_.contains(previous)) reference_->setCurrentIndex(reference_->findData(previous));
  if (!order_.contains(current_)) current_ = order_.value(0);
  select(current_);
  loadNext();
}

void ModelLineup::select(const QString& id) {
  current_ = id;
  const QSignalBlocker blocker(list_);
  for (int i = 0; i < list_->count(); ++i)
    if (list_->item(i)->data(Qt::UserRole).toString() == id) list_->setCurrentRow(i);
  if (id.isEmpty()) list_->setCurrentRow(-1);
  const QSignalBlocker variantBlock(variant_);
  variant_->clear();
  if (auto row = current()) {
    for (const auto& model : row->subject.models)
      variant_->addItem(model.maker + " / " + model.file);
    variant_->setCurrentIndex(row->variant);
  }
  refresh();
}

void ModelLineup::changeVariant(int index) {
  auto old = current();
  if (!old || index < 0 || index >= old->subject.models.size() || old->variant == index) return;
  auto row = std::make_shared<ModelMember>();
  row->subject = old->subject;
  row->variant = index;
  row->before = old->before;
  row->status = tr("Waiting for model…");
  members_[current_] = row;
  refresh();
  loadNext();
}

// Limit network and compute together. A changed variant or a reload replaces
// its Member, so late results cannot land in a different character's column.
void ModelLineup::loadNext() {
  if (!isVisible()) return;
  auto queue = order_;
  if (queue.removeOne(current_)) queue.prepend(current_);
  for (const auto& id : queue) {
    if (active_ >= 2) break;
    auto row = member(id);
    if (!row || row->busy || !row->pending) continue;
    row->pending = false;
    row->busy = true;
    ++active_;
    if (row->pose.mesh) process(row);
    else load(row);
  }
}

void ModelLineup::load(const Member& row) {
  const auto ref = row->subject.models[row->variant];
  if (!ref.url.startsWith("/figure-lab/model?")) {
    row->status = tr("Missing model URL");
    return finish(row);
  }
  row->status = tr("Reading GLB…");
  QPointer<ModelLineup> self(this);
  lab_->fetch_art_data(ref.url, false, [self, row](const fl::LabReply& reply) {
    if (!self) return;
    if (!reply.ok || self->member(row->subject.id) != row) {
      row->status = reply.error.isEmpty() ? self->tr("Model unavailable") : reply.error;
      self->finish(row);
    } else {
      self->process(row, reply.bytes);
    }
  });
}

void ModelLineup::process(const Member& row, QByteArray bytes) {
  row->status = tr("Measuring…");
  const auto generation = row->generation;
  auto* watcher = new QFutureWatcher<Result>(this);
  connect(watcher, &QFutureWatcher<Result>::finished, this, [this, row, watcher, generation] {
    const auto result = watcher->result();
    watcher->deleteLater();
    if (generation == row->generation && member(row->subject.id) == row) {
      row->pose.mesh = result.mesh;
      if (!result.hash.isEmpty()) row->sourceHash = result.hash;
      row->pose.report = result.report;
      row->pose.serial = ++serial_;
      row->status = result.error.isEmpty() ? QString::fromStdString(result.report.warning) : result.error;
      if (row->status.isEmpty()) row->status = mode(row->pose);
    }
    finish(row);
  });
  watcher->setFuture(QtConcurrent::run(analyse, std::move(bytes), row->pose.mesh,
                                       row->subject.targets, row->pose.marks));
}

void ModelLineup::finish(const Member& row) {
  row->busy = false;
  --active_;
  refresh();
  if (!row->pending && row->pose.mesh && member(row->subject.id) == row)
    emit measured(row->subject.id);
  QTimer::singleShot(0, this, &ModelLineup::loadNext);
}

void ModelLineup::measure(const Member& row) {
  if (!row || !row->pose.mesh) return;
  ++row->generation;
  row->pending = true;
  row->status = tr("Measuring…");
  row->pose.report = {};
  refresh();
  loadNext();
}

fl::Station ModelLineup::station() const {
  return static_cast<fl::Station>(station_->currentData().toInt());
}

void ModelLineup::place(const QString& id, int mm) {
  auto row = member(id);
  if (!row || id != current_ || !row->pose.mesh || row->pose.report.mm_per_unit <= 0) return;
  const auto& a = row->pose.report;
  if (station() == fl::Station::Crown || station() == fl::Station::Floor) {
    const auto& marks = row->pose.marks;
    const bool crown = station() == fl::Station::Crown;
    auto* box = crown ? headwear_ : heel_;
    const double extent = a.stature + marks.headwear + marks.heel;
    double cut = crown ? a.stature + marks.headwear - mm : mm + marks.heel;
    if (cut < 0 || cut >= extent) return;
    // In a unit-height file, placing a plane also changes the ruler.
    if (a.basis == fl::ScaleBasis::CardHeight)
      cut *= (extent - box->value()) / (extent - cut);
    if (cut <= box->maximum()) box->setValue(qRound(cut));
    return;
  }
  if (mm <= 0 || mm >= a.stature) return;
  row->pose.marks.height[int(station())] = mm;
  measure(row);
}

void ModelLineup::refreshEditor() {
  auto row = current();
  variant_->setEnabled(bool(row));
  editor_->setEnabled(row && row->pose.mesh && !row->pose.mesh->truncated);
  if (!row) {
    status_->setText(tr("Check a model to begin."));
    hint_->clear();
    dimensions_->clear();
    return;
  }
  const auto& pose = row->pose;
  status_->setText(row->subject.name + QStringLiteral("  ·  ") + row->status);
  const QSignalBlocker b1(headwear_), b2(heel_), b3(metres_), b4(confirm_), b5(mark_);
  headwear_->setValue(pose.marks.headwear);
  heel_->setValue(pose.marks.heel);
  metres_->setChecked(pose.marks.file_metres);
  confirm_->setChecked(pose.marks.confirmed);
  const auto& r = pose.report.at(station());
  const auto value = pose.marks.height[int(station())];
  mark_->setRange(0, std::max(0, int(std::ceil(pose.report.stature))));
  mark_->setValue(value.value_or(qRound(r.mm.value_or(0.))));
  const QString source = r.mm ? (r.placed ? tr("Placed") : tr("Mesh estimate")) : QString{};
  const auto note = QString::fromStdString(r.note);
  if (station() == fl::Station::Crown || station() == fl::Station::Floor) {
    hint_->setText(tr("Double-click the bare crown or sole. Changing the ruler resets placed lines."));
  } else {
    hint_->setText(source + (!source.isEmpty() && !note.isEmpty() ? " · " : "") + note);
  }
  QStringList parts{row->subject.name, tr(fl::station_name(station()))};
  if (r.mm) parts << tr("%1 mm up").arg(qRound(*r.mm));
  if (r.section) {
    parts << tr("W %1").arg(qRound(r.section->width));
    if (station() != fl::Station::Shoulder) {
      parts << tr("D %1").arg(qRound(r.section->depth));
      parts << tr("Girth %1 mm").arg(qRound(r.section->circumference));
    }
  } else if (!note.isEmpty()) {
    parts << note;
  }
  if (!source.isEmpty()) parts << source;
  dimensions_->setText(parts.join("   ·   "));
}

void ModelLineup::updateCamera() {
  stage_->setCamera(yaw_->value(), zoom_->currentData().toInt(), Overlay(overlay_->currentIndex()), station());
}

void ModelLineup::refresh() {
  QList<Member> rows;
  int loaded = 0;
  for (const auto& id : order_) {
    const auto row = member(id);
    rows << row;
    if (row->pose.report.mm_per_unit > 0) ++loaded;
  }
  stage_->setMembers(rows, current_, reference_->currentData().toString());
  summary_->setText(tr("%1 / %2 scaled").arg(loaded).arg(order_.size()));
  refreshEditor();
  refreshTable();
}

void ModelLineup::refreshTable() {
  const QSignalBlocker block(table_);
  const auto ref = member(reference_->currentData().toString());
  const bool before = overlay_->currentIndex() == int(Overlay::Before);
  table_->setUpdatesEnabled(false);
  table_->setColumnCount(order_.size());
  table_->horizontalHeader()->setSectionResizeMode(order_.size() <= 3 ?
      QHeaderView::Stretch : QHeaderView::Interactive);
  for (int col = 0; col < order_.size(); ++col) {
    auto m = member(order_[col]);
    const ModelPose* base = before ? (m->before ? &*m->before : nullptr) : ref ? &ref->pose : nullptr;
    auto* title = new QTableWidgetItem(m->subject.name + (m == ref && !before ? "  ◆" : ""));
    title->setToolTip(m->status);
    table_->setHorizontalHeaderItem(col, title);
    for (int i = 0; i < table_->rowCount(); ++i) {
      auto* label = table_->verticalHeaderItem(i);
      const auto s = fl::Station(label->data(Qt::UserRole).toInt());
      const auto kind = fl::Dimension(label->data(Qt::UserRole + 1).toInt());
      const auto& r = m->pose.report.at(s);
      const auto mm = fl::dimension(r, kind);
      auto* cell = table_->item(i, col);
      if (!cell) {
        cell = new QTableWidgetItem;
        cell->setTextAlignment(Qt::AlignCenter);
        table_->setItem(i, col, cell);
      }
      const bool provisional = !m->pose.marks.confirmed || (mm && !r.placed);
      const auto delta = base && base != &m->pose ?
          fl::difference_mm(r, base->report.at(s), kind) : std::nullopt;
      const bool flagged = (fl::has_section(s) && !r.section) || !m->pose.report.mm_per_unit;
      QString value = mm ? QString::number(qRound(*mm)) : (flagged ? tr("⚠  —") : tr("—"));
      if (mm && provisional) value.prepend(QStringLiteral("~"));
      if (delta) {
        value += QStringLiteral("    ");
        if (!base->marks.confirmed || !base->report.at(s).placed) value += "~";
        if (*delta > 0) value += "+";
        value += QString::number(*delta);
      }
      cell->setText(value);
      cell->setData(Qt::UserRole, mm ? QVariant(qRound(*mm)) : QVariant());
      cell->setData(Qt::UserRole + 1, delta ? QVariant(*delta) : QVariant());
      QStringList lines{m->subject.name, m->status};
      if (!r.note.empty()) lines << QString::fromStdString(r.note);
      if (mm && !r.placed) lines << tr("Station inferred from mesh extrema");
      if (before && !base) lines << tr("No before snapshot");
      cell->setToolTip(lines.join('\n'));
      cell->setForeground(ui::theme_color(this, flagged ? "warn" : m->subject.id == current_ ? "info" : "text"));
    }
  }
  table_->setUpdatesEnabled(true);
}
}  // namespace rp::dashboard::studio
