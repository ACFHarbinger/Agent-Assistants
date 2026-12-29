#include "screens/studio/model_editor.hpp"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>

#include <cmath>

#include "screens/figure_lab/screen/figure_lab_screen.hpp"

namespace rp::dashboard::studio {
namespace fl = figure_lab;
namespace {
struct Prepared {
  StudioGlb source;
  ModelPose pose;
};
Prepared prepare(std::function<StudioGlb()> read, ModelPose reference, const QString& expectedHash,
                 const fl::CardTargets& card, bool local) {
  auto source = read();
  if (!source.ok()) return {source, {}};
  if (!local && reference.mesh && !expectedHash.isEmpty() && source.hash == expectedHash) {
    source.mesh = reference.mesh;
    return {source, reference};
  }
  ModelPose pose;
  pose.mesh = source.mesh;
  pose.marks.file_metres = local;
  pose.report = fl::measure_anatomy(*pose.mesh, card, pose.marks);
  return {source, pose};
}

ModelPose renderEdit(const ModelPose& source, const fl::ProportionEdit& edit) {
  auto result = source;
  if (!edit.profile.is_identity())
    result.mesh = std::make_shared<fl::FigureMesh>(fl::deform_figure(*source.mesh, edit));
  result.report = fl::preview_report(*result.mesh, source.report, edit);
  return result;
}

QString selection(const fl::Anatomy& a, fl::Station station) {
  const auto& row = a.at(station);
  if (!row.section) return QString::fromStdString(row.note);
  return QObject::tr("%1 × %2 mm").arg(qRound(row.section->width)).arg(qRound(row.section->depth));
}
}  // namespace

void ModelEditor::activate(bool reload) {
  const auto* subject = lab_->current_subject();
  const auto id = subject ? subject->id : QString{};
  const auto linked = lineup_->member(id);
  const auto ruler = linked ? linked->pose.serial : 0;
  if (id_ == id && (loading_ || (source_.ok() && url_.isEmpty()))) return;
  if (!reload && id_ == id && source_.ok()) {
    if (!linked || ruler == inherited_) return;
    if (variant_->currentIndex() == linked->variant && linked->sourceHash == source_.hash &&
        !linked->busy && !linked->pending) {
      install(source_, linked->pose, label_, false);
      return;
    }
  }
  id_ = id;
  const QSignalBlocker block(variant_);
  variant_->clear();
  if (subject) {
    for (const auto& model : subject->models)
      variant_->addItem(subject->name + "  ·  " + model.maker + " / " + model.file, model.url);
  }
  variant_->setCurrentIndex(linked ? linked->variant : 0);
  loadVariant(variant_->currentIndex());
}

void ModelEditor::clear(const QString& reason) {
  ++generation_;
  timer_->stop();
  source_ = {};
  edit_ = {};
  loading_ = false;
  pending_ = false;
  original_.reset();
  adjusted_.reset();
  stage_->setMembers({}, {}, {});
  caption_->clear();
  dimensions_->clear();
  status_->setText(reason);
  updateActions();
}

void ModelEditor::loadVariant(int index) {
  url_ = variant_->itemData(index).toString();
  inherited_ = 0;
  if (url_.isEmpty() || !url_.startsWith("/figure-lab/model?"))
    return clear(tr("This character has no model. Open a local GLB to edit a detached copy."));
  ++generation_;
  timer_->stop();
  loading_ = true;
  status_->setText(tr("Reading the original model…"));
  updateActions();
  const auto generation = generation_;
  QPointer<ModelEditor> self(this);
  lab_->fetch_art_data(url_, false, [self, generation](const fl::LabReply& reply) {
    if (!self || generation != self->generation_) return;
    if (!reply.ok) {
      self->loading_ = false;
      self->status_->setText(reply.error);
      self->updateActions();
      return;
    }
    self->load([bytes = reply.bytes] { return readGlb(bytes); }, self->variant_->currentText(), false);
  });
}

void ModelEditor::openLocal(const QString& path, bool fromBlender) {
  if (path.isEmpty() || exporting_) return;
  const auto transfer = handoff_;
  if (fromBlender && (handoffSource_ != source_.hash || transfer.path.isEmpty())) {
    status_->setText(tr("The active source differs from the sent version."));
    return;
  }
  load([path, fromBlender, transfer] {
    return fromBlender ? readReturn(transfer, path) : openGlb(path);
  }, QFileInfo(path).fileName(), true);
}

void ModelEditor::load(std::function<StudioGlb()> read, const QString& label, bool local) {
  const auto generation = ++generation_;
  loading_ = true;
  updateActions();
  status_->setText(tr("Checking geometry and station scale…"));
  const auto* subject = lab_->current_subject();
  const auto card = subject && !local ? subject->targets : fl::CardTargets{};
  const auto row = lineup_->member(id_);
  ModelPose linked;
  QString digest;
  if (row && !local && row->variant == variant_->currentIndex() && !row->pending && !row->busy) {
    linked = row->pose;
    digest = row->sourceHash;
  }
  auto* watcher = new QFutureWatcher<Prepared>(this);
  connect(watcher, &QFutureWatcher<Prepared>::finished, this, [this, watcher, generation, label, local] {
    auto result = watcher->result();
    watcher->deleteLater();
    if (generation != generation_) return;
    loading_ = false;
    if (!result.source.ok()) {
      status_->setText(result.source.error);
      updateActions();
      return;
    }
    install(std::move(result.source), std::move(result.pose), label, local);
  });
  watcher->setFuture(QtConcurrent::run(prepare, std::move(read), linked, digest, card, local));
}

QString ModelEditor::draftKey() const {
  return id_ + "/" + url_ + "/" + source_.hash;
}

void ModelEditor::install(StudioGlb source, ModelPose pose, const QString& label, bool local) {
  if (local) {
    url_.clear();
    const QSignalBlocker block(variant_);
    variant_->setCurrentIndex(-1);
    variant_->setPlaceholderText(tr("Local draft · %1").arg(label));
  } else if (const auto row = lineup_->member(id_); row && !row->pending && !row->busy &&
             row->variant == variant_->currentIndex() && row->sourceHash == source.hash) {
    // A lineup measurement can finish while the original is being decoded.
    pose = row->pose;
  }
  source_ = std::move(source);
  label_ = label;
  inherited_ = pose.serial;
  original_ = std::make_shared<ModelMember>();
  original_->subject.id = "original";
  original_->subject.name = tr("Original");
  original_->pose = std::move(pose);
  original_->pose.serial = ++serial_;
  original_->status = QString::fromStdString(original_->pose.report.warning);
  adjusted_ = std::make_shared<ModelMember>();
  adjusted_->subject.id = "preview";
  adjusted_->subject.name = tr("Edited");
  adjusted_->pose = original_->pose;
  adjusted_->before = original_->pose;
  adjusted_->status = original_->status;
  edit_ = fl::edit_frame(*source_.mesh, original_->pose.report, original_->pose.marks);
  initial_ = edit_.profile;
  const auto& marks = original_->pose.marks;
  caption_->setText(tr("%1   ·   %2 triangles   ·   Headwear %3 mm   ·   Heel %4 mm")
      .arg(local ? tr("Detached draft") : label).arg(source_.mesh->triangle_count())
      .arg(marks.headwear).arg(marks.heel));
  caption_->setToolTip(tr("Source SHA-256\n%1").arg(source_.hash));
  auto profile = initial_;
  const auto saved = drafts_.constFind(draftKey());
  if (saved != drafts_.cend() && edit_.span > 0) {
    profile = saved->profile;
    // Keep edits across recalibration. Only unedited station centres follow
    // the new ruler. The controls round to one hundredth of a percent.
    for (int i = 0; i < 3; ++i)
      if (std::abs(profile.band_at[i] - saved->baseline[i]) < 0.000051)
        profile.band_at[i] = initial_.band_at[i];
  }
  setProfile(profile);
}

void ModelEditor::setProfile(const fl::FigureProfile& profile) {
  syncing_ = true;
  sliders_[0]->setValue(qRound(1000 * profile.height_scale));
  for (int i = 0; i < 3; ++i) {
    sliders_[2*i+1]->setValue(qRound(1000 * profile.bands[i].width));
    sliders_[2*i+2]->setValue(qRound(1000 * profile.bands[i].depth));
    centres_[i]->setValue(profile.band_at[i] * 100.);
  }
  syncing_ = false;
  change();
}

void ModelEditor::change() {
  if (!source_.ok()) return;
  ++generation_;
  auto& profile = edit_.profile;
  profile.height_scale = sliders_[0]->value() / 1000.;
  for (int i = 0; i < 3; ++i) {
    profile.bands[i] = {sliders_[2*i+1]->value() / 1000., sliders_[2*i+2]->value() / 1000.};
    profile.band_at[i] = centres_[i]->value() / 100.;
  }
  pending_ = false;
  timer_->stop();
  if (edit_.span <= 0 || !source_.readOnly.isEmpty()) {
    status_->setText(source_.readOnly.isEmpty() ? tr("Scale missing. Check units in the lineup.") : source_.readOnly);
    dimensions_->clear();
    updateView();
  } else if (!edit_.valid()) {
    status_->setText(tr("Keep the bust above the waist and the waist above the hips."));
    dimensions_->clear();
    stage_->setMembers({}, {}, {});
  } else {
    drafts_[draftKey()] = {profile, initial_.band_at};
    status_->setText(tr("Updating preview…"));
    pending_ = true;
    timer_->start();
  }
  updateActions();
}

void ModelEditor::preview() {
  if (!pending_ || running_ || !original_) return;
  running_ = true;
  pending_ = false;
  const auto generation = generation_;
  auto* watcher = new QFutureWatcher<ModelPose>(this);
  connect(watcher, &QFutureWatcher<ModelPose>::finished, this, [this, watcher, generation] {
    running_ = false;
    watcher->deleteLater();
    if (generation == generation_ && adjusted_) {
      adjusted_->pose = watcher->result();
      adjusted_->pose.serial = ++serial_;
      updateView();
      const auto& a = original_->pose.report;
      const auto& b = adjusted_->pose.report;
      const auto at = focus_ == fl::Station::Crown ? fl::Station::Bust : focus_;
      dimensions_->setText(tr("Stature %1 → %2 mm     ·     %3 width × depth   %4")
          .arg(qRound(a.stature)).arg(qRound(b.stature)).arg(tr(fl::station_name(at))).arg(selection(b, at)));
      status_->setText(url_.isEmpty() ? tr("Detached draft · export a new copy. No cast card is linked.") :
          original_->pose.marks.confirmed ? tr("Lineup ruler checked · edits stay in this draft until exported.") :
          tr("Provisional scale · set the ruler in 3D lineup before proposing height. Cast freeze #491 applies."));
    }
    updateActions();
    if (pending_) preview();
  });
  watcher->setFuture(QtConcurrent::run(renderEdit, original_->pose, edit_));
  updateActions();
}

void ModelEditor::updateView() {
  if (!original_ || !adjusted_) return;
  const auto kind = compare_->currentIndex();
  stage_->setCamera(camera_->currentData().toInt(), zoom_->currentData().toInt(),
                    kind == 0 ? Overlay::Before : Overlay::Off, focus_);
  stage_->setMembers(kind == 1 ? QList<Member>{original_, adjusted_} : QList<Member>{adjusted_},
                     "preview", {});
}

bool ModelEditor::ready() const {
  return source_.ok() && !running_ && !pending_ && !exporting_ && !loading_ &&
         (edit_.valid() || edit_.span == 0) &&
         (edit_.profile.is_identity() || (edit_.valid() && source_.readOnly.isEmpty()));
}

void ModelEditor::updateActions() {
  controls_->setEnabled(source_.ok() && edit_.span > 0 && source_.readOnly.isEmpty() && !exporting_ && !loading_);
  useLab_->setEnabled(!url_.isEmpty());
  calibrate_->setEnabled(!url_.isEmpty());
  variant_->setEnabled(variant_->count() > 0 && !exporting_);
  card_->setEnabled(ready() && !url_.isEmpty() && bool(transport_) && edit_.valid());
  handoffButton_->setEnabled(ready());
  export_->setEnabled(ready());
  import_->setEnabled(ready() && !handoff_.path.isEmpty() && handoffSource_ == source_.hash);
}

void ModelEditor::review() {
  if (!ready() || url_.isEmpty() || !transport_ || !adjusted_) return;
  CardSource selected{id_, url_, source_.hash, {}};
  if (original_->pose.marks.confirmed && adjusted_->pose.report.mm_per_unit > 0)
    selected.heightMm = adjusted_->pose.report.stature;
  auto* dialog = new CardReview(selected, transport_, this);
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  connect(dialog, &CardReview::saved, this, &ModelEditor::cardSaved);
  dialog->open();
  dialog->load();
}

void ModelEditor::exportTo(const QString& target, bool blender) {
  if (!ready() || target.isEmpty()) return;
  exporting_ = true;
  updateActions();
  status_->setText(tr("Baking and checking exported geometry…"));
  const auto source = source_;
  const auto edit = edit_;
  const auto purpose = Handoff(task_->currentIndex());
  auto* watcher = new QFutureWatcher<Transfer>(this);
  connect(watcher, &QFutureWatcher<Transfer>::finished, this, [this, watcher, blender, source] {
    const auto out = watcher->result();
    watcher->deleteLater();
    exporting_ = false;
    if (!out.error.isEmpty()) {
      status_->setText(out.error);
    } else {
      if (blender) {
        handoff_ = out;
        handoffSource_ = source.hash;
      }
      status_->setText((blender ? tr("Import in Blender · ") : tr("Exported · ")) + out.path);
      status_->setToolTip(tr("SHA-256\n%1").arg(out.digest));
    }
    updateActions();
  });
  watcher->setFuture(QtConcurrent::run([source, edit, target, blender, purpose] {
    const auto result = bakeGlb(source, edit);
    if (!result.ok()) return Transfer{{}, {}, {}, result.error};
    if (blender) return sendToBlender(target, result, purpose);
    return Transfer{target, result.hash, {}, saveNewGlb(target, result)};
  }));
}
}  // namespace rp::dashboard::studio
