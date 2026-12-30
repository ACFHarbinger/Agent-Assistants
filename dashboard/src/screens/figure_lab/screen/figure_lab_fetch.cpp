// Every request of the Figure Lab screen. Replies to a superseded request are dropped.

#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSlider>
#include <QTreeWidget>

#include <cmath>

#include "screens/figure_lab/core/honest.hpp"
#include "screens/figure_lab/screen/figure_lab_panes.hpp"
#include "screens/figure_lab/screen/figure_lab_screen.hpp"
#include "screens/figure_lab/screen/figure_lab_traitmap.hpp"
#include "screens/figure_lab/screen/sketch_check_panel.hpp"
#include "ui/frame/layout_store.hpp"

namespace rp::dashboard::figure_lab {
namespace {

constexpr int kTimeoutMs = 60000;       // the card reader runs in a subprocess per request
constexpr int kModelTimeoutMs = 180000;  // GLBs are about 20 MB

QString megabytes(qint64 bytes) {
  return QStringLiteral("%1 MB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0), 0, 'f', 1);
}

// A status line about the concept, with what is known to be wrong with its bytes.
QString noted(const QString& text, const QString& note) {
  return note.isEmpty() ? text : text + QStringLiteral(" Note: ") + note;
}

}  // namespace

void FigureLabWidget::set_api(ApiClient* api) { api_ = api; }
void FigureLabWidget::fetch_art_data(const QString& path, bool json,
                                     std::function<void(const LabReply&)> done) {
  const bool model = path.startsWith(QStringLiteral("/figure-lab/model?"));
  request("GET", path, nullptr, json, model ? kModelTimeoutMs : kTimeoutMs,
          std::move(done), QStringLiteral("Lineup"));
}
void FigureLabWidget::set_transport(Transport transport) { transport_ = std::move(transport); }
void FigureLabWidget::set_status_callback(std::function<void(const std::string&)> callback) {
  status_callback_ = std::move(callback);
}

void FigureLabWidget::send(const ApiRequest& request, ApiCallback callback) {
  if (transport_) {
    transport_(request, std::move(callback));
  } else if (api_) {
    api_->send(request, this, std::move(callback));
  } else {
    ApiResponse none;
    none.transport_error = QStringLiteral("no control server is attached");
    callback(none);
  }
}

void FigureLabWidget::request(const QByteArray& verb, const QString& path, const QJsonObject* body,
                              bool json, int timeout_ms, std::function<void(const LabReply&)> done,
                              const QString& what) {
  ApiRequest out;
  out.verb = verb;
  out.path = path;
  out.timeout_ms = timeout_ms;
  out.parse_json = json;
  if (body) {
    out.body = QJsonDocument(*body).toJson(QJsonDocument::Compact);
    out.content_type = "application/json";
  }
  send(out, [done = std::move(done), what](const ApiResponse& response) {
    done(read_lab_reply(response, what));
  });
}

// ---- subjects --------------------------------------------------------------------------------

void FigureLabWidget::reload() {
  const quint64 generation = ++subjects_gen_;
  set_status(QStringLiteral("Reading the character cards..."));
  request("GET", subjects_path(), nullptr, true, kTimeoutMs,
          [this, generation](const LabReply& reply) {
            if (generation != subjects_gen_) return;
            if (!reply.ok) {
              set_status(reply.error);
              return;
            }
            apply_subjects(parse_subjects(reply.json));
          },
          QStringLiteral("Subjects"));
}

void FigureLabWidget::apply_subjects(const QVector<Subject>& subjects) {
  // A subject asked for before the list was filled wins over the one shown before.
  const QString wanted = pending_id_.isEmpty() ? current_id() : pending_id_;
  pending_id_.clear();
  flush_landmarks();
  subjects_ = subjects;
  // Nothing is selected until the list is filled again, so nothing may stay on screen: the
  // subject is loaded afresh below if the new list still holds it.
  current_ = -1;
  reset_views();
  {
    const QSignalBlocker block(subjects_list_);
    subjects_list_->clear();
    for (const Subject& s : subjects_) {
      auto* item = new QTreeWidgetItem(subjects_list_);
      item->setText(0, s.name);
      item->setText(1, s.category.isEmpty() ? QStringLiteral("-") : s.category);
      item->setText(2, height_text(s.targets));
      item->setText(3, grades_text(s.targets));
      item->setData(0, Qt::UserRole, s.id);
      item->setToolTip(0, QStringLiteral("%1: %2 concept(s), %3 model(s)")
                              .arg(s.id)
                              .arg(s.concepts.size())
                              .arg(s.models.size()));
    }
  }
  for (int c = 0; c < 4; ++c) subjects_list_->resizeColumnToContents(c);
  set_status(QStringLiteral("%1 subjects from the cards. Nothing here changes a card.")
                 .arg(subjects_.size()));
  if (!wanted.isEmpty() && !select_subject(wanted)) {
    set_status(QStringLiteral("%1 subjects from the cards; %2 is not among them, so nothing is "
                              "selected. Nothing here changes a card.")
                   .arg(subjects_.size())
                   .arg(wanted));
  }
  update_empty_states();
  push_profile();
  if (sketch_check_) sketch_check_->set_subjects(subjects_);
  emit subjectsChanged();
}

void FigureLabWidget::reset_views() {
  emit conceptReady({});
  ++subject_gen_;
  ++concept_gen_;
  ++model_gen_;
  landmark_timer_.stop();  // callers flush first; an edit left now has no asset to go to
  concept_ = -1;
  model_ = -1;
  concept_asset_.clear();
  model_asset_.clear();
  image_sha_.clear();
  image_note_.clear();
  safe_image_ = false;
  last_landmarks_ = {};
  model_bands_.reset();
  model_placed_ = {false, false, false};
  applying_ = true;
  pane2d_->clearImage();
  pane2d_->setTargets(CardTargets{});
  pane3d_->clearModel();
  pane3d_->setTargets(CardTargets{});
  applying_ = false;
  const QSignalBlocker b1(concept_box_);
  const QSignalBlocker b2(model_box_);
  concept_box_->clear();
  model_box_->clear();
}

void FigureLabWidget::load_subject(int index) {
  if (index < 0 || index >= subjects_.size()) return;
  if (current_subject()) emit leavingSubject();
  flush_landmarks();
  reset_views();
  current_ = index;
  if (art_inspector_) reset_profile();
  const Subject& s = subjects_[index];
  applying_ = true;
  pane2d_->setTargets(s.targets);
  pane3d_->setTargets(s.targets);
  applying_ = false;
  if (sketch_check_) sketch_check_->select_card(s.id);
  {
    const QSignalBlocker b1(concept_box_);
    const QSignalBlocker b2(model_box_);
    for (const ConceptRef& c : s.concepts) {
      QString label = QStringLiteral("%1 #%2").arg(c.form).arg(c.lock);
      if (!c.expression.isEmpty()) label += QStringLiteral(" (%1)").arg(c.expression);
      concept_box_->addItem(label);
    }
    for (const ModelRef& m : s.models) {
      model_box_->addItem(QStringLiteral("%1 / %2 (%3)").arg(m.maker, m.file, megabytes(m.bytes)));
    }
  }
  update_empty_states();
  push_profile();
  // Before the loads: their replies (stored landmarks, stale marks) report after this line.
  set_status(QStringLiteral("%1 (%2): card height %3; %4.")
                 .arg(s.name, s.id, height_text(s.targets), grades_text(s.targets)));
  if (!s.concepts.isEmpty()) load_concept(0);
  if (!art_mode_ && !s.models.isEmpty()) load_model(0);
  emit subjectChanged(s.id);
}

// ---- concept image and its landmarks ---------------------------------------------------------

void FigureLabWidget::choose_concept(int index) {
  if (index != concept_) load_concept(index);
}

void FigureLabWidget::load_concept(int index) {
  const Subject* s = current_subject();
  if (!s || index < 0 || index >= s->concepts.size()) return;
  flush_landmarks();
  concept_ = index;
  emit conceptReady({});
  {
    const QSignalBlocker block(concept_box_);
    concept_box_->setCurrentIndex(index);
  }
  const quint64 generation = ++concept_gen_;
  concept_asset_.clear();
  image_sha_.clear();
  image_note_.clear();
  last_landmarks_ = {};
  applying_ = true;
  pane2d_->clearImage();
  applying_ = false;
  if (art_inspector_) reset_profile();
  empty2d_->setText(QStringLiteral("Loading the concept art..."));
  update_empty_states();
  // Safe Share (the Atlas setting) covers this art as it covers the Cast screen's.
  const bool safe = common::LayoutStore::load_filter_bool("atlas", "safe_share", false);
  safe_image_ = safe;
  request("GET", art_request_path(s->concepts[index].art_url, safe), nullptr, false, kTimeoutMs,
          [this, generation](const LabReply& reply) {
            if (generation != concept_gen_) return;
            if (!reply.ok) {
              empty2d_->setText(reply.error);
              update_empty_states();
              return;
            }
            apply_image(reply.bytes);
          },
          QStringLiteral("Concept art"));
}

void FigureLabWidget::apply_image(const QByteArray& bytes) {
  const Subject* s = current_subject();
  const QImage image = QImage::fromData(bytes);
  if (!s || image.isNull() || concept_ < 0) {
    empty2d_->setText(QStringLiteral("The concept art could not be read as an image."));
    update_empty_states();
    return;
  }
  image_sha_ = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
  // The card's lock names the bytes it locked (Codex F7). Bytes that match are the art itself,
  // even with Safe Share on; bytes that do not are a mask (Safe Share) or a changed file.
  const QString& lock_sha = s->concepts[concept_].sha256;
  image_note_.clear();
  if (!lock_sha.isEmpty()) {
    if (image_sha_ == lock_sha) {
      safe_image_ = false;
    } else if (!safe_image_) {
      image_note_ = QStringLiteral("the served image does not match the card's lock sha256 (the "
                                   "file changed after it was locked); readings are of the file "
                                   "as it is now.");
    }
  }
  const bool side = side_box_->currentIndex() == 1;
  applying_ = true;
  pane2d_->setImage(image);
  pane2d_->setSide(side);
  applying_ = false;
  concept_asset_ = concept_asset_key(s->concepts[concept_], side);
  emit conceptReady(safe_image_ ? QString() : s->id + "/" + concept_asset_ + "/" + image_sha_);
  last_landmarks_ = pane2d_->landmarksJson();
  update_empty_states();
  push_profile();
  load_concept_landmarks();
}

void FigureLabWidget::load_concept_landmarks() {
  const Subject* s = current_subject();
  if (!s || concept_asset_.isEmpty()) {
    if (s && pane2d_->hasImage()) {
      set_status(QStringLiteral("This concept's form name cannot be a landmark key; landmarks "
                                "will not be saved."));
    }
    return;
  }
  const quint64 generation = concept_gen_;
  const QString asset = concept_asset_;
  request("GET", landmarks_get_path(s->id, asset), nullptr, true, kTimeoutMs,
          [this, generation, asset, initial_marks = pane2d_->landmarksJson()](const LabReply& reply) {
            if (generation != concept_gen_ || asset != concept_asset_) return;
            if (reply.status == 404) {
              set_status(noted(QStringLiteral("No landmarks stored for %1 yet: drag the crown, "
                                              "floor and band lines to place them.")
                                   .arg(asset),
                               image_note_));
              return;
            }
            if (!reply.ok) {
              set_status(reply.error);
              return;
            }
            // A fast edit can already have been flushed while this GET was in flight.
            if (landmark_timer_.isActive() || pane2d_->landmarksJson() != initial_marks) return;
            // Codex F7: marks placed on another image (re-locked, replaced, resized, or a Safe
            // Share mask in place of the art) would build a wrong ruler. Leave the defaults.
            const QString stale = landmarks_mismatch(reply.json, image_sha_, pane2d_->imageSize());
            if (!stale.isEmpty()) {
              set_status(noted(QStringLiteral("Stale marks: the landmarks stored for %1 were placed "
                                              "on a different image (%2), so they are not applied. "
                                              "Place them again; saving replaces the stored set.")
                                   .arg(asset, stale),
                               image_note_));
              return;
            }
            QString error;
            applying_ = true;
            const bool applied = pane2d_->setLandmarksJson(reply.json, &error);
            applying_ = false;
            if (!applied) {
              set_status(QStringLiteral("Stored landmarks for %1 could not be read: %2").arg(asset, error));
              return;
            }
            last_landmarks_ = pane2d_->landmarksJson();
            if (reply.json.value(QStringLiteral("heel_offset")).isDouble()) {
              heel_offset_ = reply.json.value(QStringLiteral("heel_offset")).toDouble();
            }
            push_profile();
            const QStringList placed = reply.json.value(QStringLiteral("placed")).toVariant().toStringList();
            set_status(noted(QStringLiteral("Loaded the landmarks of %1 (placed: %2)%3.")
                                 .arg(asset,
                                      placed.isEmpty() ? QStringLiteral("none")
                                                       : placed.join(QStringLiteral(", ")),
                                      landmarks_checked(reply.json)
                                          ? QString()
                                          : QStringLiteral("; they name no image, so they could "
                                                           "not be checked against this one")),
                             image_note_));
          },
          QStringLiteral("Landmarks"));
}

void FigureLabWidget::on_landmarks_changed() {
  if (applying_) return;
  push_profile();  // band heights travel to the 3D view in the shared profile
  if (concept_asset_.isEmpty() || !pane2d_->hasImage()) return;
  if (pane2d_->landmarksJson() == last_landmarks_) return;
  landmark_timer_.start();
}

void FigureLabWidget::flush_landmarks() {
  if (landmark_timer_.isActive()) post_landmarks();
}

void FigureLabWidget::post_landmarks() {
  landmark_timer_.stop();
  const Subject* s = current_subject();
  if (!s || concept_asset_.isEmpty() || !pane2d_->hasImage()) return;
  const QJsonObject canvas = pane2d_->landmarksJson();
  if (canvas == last_landmarks_) return;
  if (safe_image_) {
    // A mask has another outline (and maybe another size): marks placed on it would replace
    // the real image's stored marks under the same key.
    set_status(QStringLiteral("Safe Share is on, so this concept may be a mask: landmarks are "
                              "not saved. Turn Safe Share off in the Atlas to place marks."));
    return;
  }
  const QString view = pane2d_->side() ? QStringLiteral("side") : QStringLiteral("front");
  const QJsonObject body =
      landmarks_body(s->id, concept_asset_, view, canvas, pane2d_->imageSize(), image_sha_);
  last_landmarks_ = canvas;
  const QString asset = concept_asset_;
  request("POST", landmarks_post_path(), &body, true, kTimeoutMs,
          [this, asset](const LabReply& reply) {
            if (!reply.ok) {
              if (asset == concept_asset_) last_landmarks_ = {};  // the next edit tries again
              set_status(reply.error);
              return;
            }
            set_status(QStringLiteral("Saved the landmarks of %1.").arg(asset));
          },
          QStringLiteral("Saving landmarks"));
}

void FigureLabWidget::set_side(bool side) {
  if ((side_box_->currentIndex() == 1) != side) {
    const QSignalBlocker block(side_box_);
    side_box_->setCurrentIndex(side ? 1 : 0);
  }
  const Subject* s = current_subject();
  update_art_controls();
  if (!s || concept_ < 0 || !pane2d_->hasImage() || pane2d_->side() == side) return;
  flush_landmarks();
  // A03: front and side keep the shared band row. Marks stay per asset key.
  shared_bands_ = pane2d_->landmarks().bands;
  // Detach the old guide key before resetting the view. A reset on the new
  // side must never persist empty guides under the previous side's key.
  emit conceptReady({});
  applying_ = true;
  pane2d_->setSide(side);
  pane2d_->resetLandmarks();
  pane2d_->setBandFractions(shared_bands_);
  applying_ = false;
  concept_asset_ = concept_asset_key(s->concepts[concept_], side);
  emit conceptReady(safe_image_ ? QString() : s->id + "/" + concept_asset_ + "/" + image_sha_);
  last_landmarks_ = pane2d_->landmarksJson();
  push_profile();
  load_concept_landmarks();
}

void FigureLabWidget::show_evidence(int row, int column) {
  if (!evidence_ || row < 0 || row > 2) return;
  const ViewReadings r2 = pane2d_->readings();
  const ViewReadings r3 = pane3d_->readings();
  const ScreenReading& a = r2.bands[static_cast<std::size_t>(row)];
  const ScreenReading& c = r3.bands[static_cast<std::size_t>(row)];
  const ScreenReading& s = column == 2 ? c : a;
  QStringList lines;
  lines << QStringLiteral("band %1").arg(QString::fromLatin1(band_name(static_cast<Band>(row))));
  lines << QStringLiteral("reading: %1").arg(s.before_text.isEmpty() ? QStringLiteral("missing") : s.before_text);
  lines << QStringLiteral("layer: %1").arg(column == 2 ? QStringLiteral("3D body slice")
                                                       : QStringLiteral("2D single outline"));
  lines << QStringLiteral("scale: %1").arg(s.basis.isEmpty() ? QStringLiteral("none") : s.basis);
  lines << QStringLiteral("target: %1").arg(s.target.isEmpty() ? QStringLiteral("no target") : s.target);
  lines << QStringLiteral("confidence: %1").arg(s.confidence.isEmpty() ? QStringLiteral("none") : s.confidence);
  if (pane2d_->hasImage()) {
    const CanvasLandmarks lm = pane2d_->landmarks();
    lines << QStringLiteral("landmarks: crown %1 floor %2 placed %3")
                 .arg(lm.frame.crown_y, 0, 'f', 1)
                 .arg(lm.frame.floor_y, 0, 'f', 1)
                 .arg(lm.placed.size());
  }
  evidence_->setText(QStringLiteral("Evidence: ") + lines.join(QStringLiteral(" · ")));
}

void FigureLabWidget::replay_proposal() {
  const Subject* s = current_subject();
  if (!s) return;
  request("GET", proposals_get_path(s->id), nullptr, true, kTimeoutMs,
          [this](const LabReply& reply) {
            if (!reply.ok) {
              set_status(reply.error);
              return;
            }
            const QJsonArray list = reply.json.value(QStringLiteral("proposals")).toArray();
            if (list.isEmpty()) {
              set_status(QStringLiteral("No stored proposal to replay."));
              return;
            }
            const QJsonObject last = list.last().toObject();
            const QJsonObject shot = last.value(QStringLiteral("shot")).toObject();
            ProposalShot stored;
            stored.image_sha256 = shot.value(QStringLiteral("image_sha256")).toString().toStdString();
            stored.mesh_sha256 = shot.value(QStringLiteral("mesh_sha256")).toString().toStdString();
            const ReplayCheck check = replay_shot(stored, image_sha_.toStdString(), "");
            if (!check.can_replay && !stored.image_sha256.empty()) {
              set_status(QString::fromStdString(check.reason) +
                         QStringLiteral(" The stored picture is still shown."));
              return;
            }
            const QJsonObject profile = last.value(QStringLiteral("profile")).toObject();
            if (profile.contains(QStringLiteral("height_scale"))) {
              height_->setValue(static_cast<int>(std::lround(
                  profile.value(QStringLiteral("height_scale")).toDouble(1.0) * 1000.0)));
            }
            set_status(QStringLiteral("Replayed proposal %1.")
                           .arg(last.value(QStringLiteral("proposal")).toString()));
          },
          QStringLiteral("Replay"));
}

void FigureLabWidget::measure_makers() {
  maker_score_a_.reset();
  maker_score_b_.reset();
  const Subject* s = current_subject();
  if (!s || s->models.size() < 2) return;
  const quint64 generation = model_gen_;
  auto load_one = [this, generation](int index, bool first) {
    const Subject* sub = current_subject();
    if (!sub || index >= sub->models.size()) return;
    request("GET", sub->models[index].url, nullptr, false, kModelTimeoutMs,
            [this, generation, first](const LabReply& reply) {
              if (generation != model_gen_ || !reply.ok) return;
              if (const auto score = pane3d_->measureWaistPercentH(reply.bytes)) {
                if (first) maker_score_a_ = *score;
                else maker_score_b_ = *score;
                readings_timer_.start();
              }
            },
            QStringLiteral("Maker measure"));
  };
  load_one(0, true);
  load_one(1, false);
}

// ---- model and its landmarks -----------------------------------------------------------------

void FigureLabWidget::ensure_art_model() {
  if (model_ < 0 && model_box_->currentIndex() >= 0) load_model(model_box_->currentIndex());
}

void FigureLabWidget::load_model(int index) {
  const Subject* s = current_subject();
  if (!s || index < 0 || index >= s->models.size()) return;
  model_ = index;
  {
    const QSignalBlocker block(model_box_);
    model_box_->setCurrentIndex(index);
  }
  const quint64 generation = ++model_gen_;
  ModelRef model = s->models[index];
  if (parts_ && parts_->isChecked()) {
    for (const ModelRef& m : s->models) {
      if (m.file.endsWith(QStringLiteral("_parts.glb"))) {
        model = m;
        break;
      }
    }
  }
  model_asset_ = model_asset_key(model);
  model_bands_.reset();
  model_placed_ = {false, false, false};
  pane3d_->clearModel();
  empty3d_->setText(QStringLiteral("Loading %1 (%2)...").arg(model.file, megabytes(model.bytes)));
  update_empty_states();
  readings_timer_.start();
  request("GET", model.url, nullptr, false, kModelTimeoutMs,
          [this, generation, model](const LabReply& reply) {
            if (generation != model_gen_) return;
            if (!reply.ok) {
              empty3d_->setText(reply.error);
              update_empty_states();
              readings_timer_.start();
              return;
            }
            if (!pane3d_->setGlbBytes(reply.bytes, QStringLiteral("%1/%2").arg(model.maker, model.file))) {
              empty3d_->setText(QStringLiteral("%1 could not be read: %2").arg(model.file, pane3d_->lastError()));
              update_empty_states();
              readings_timer_.start();
              return;
            }
            update_empty_states();
            push_profile();
            if (!art_mode_) {
              load_model_landmarks();
              measure_makers();
            }
          },
          QStringLiteral("Model"));
}

void FigureLabWidget::load_model_landmarks() {
  const Subject* s = current_subject();
  if (!s || model_asset_.isEmpty()) return;
  const quint64 generation = model_gen_;
  request("GET", landmarks_get_path(s->id, model_asset_), nullptr, true, kTimeoutMs,
          [this, generation](const LabReply& reply) {
            if (generation != model_gen_ || !reply.ok) return;  // 404: none stored, defaults stay
            const QJsonObject bands = reply.json.value(QStringLiteral("bands")).toObject();
            const QStringList placed = reply.json.value(QStringLiteral("placed")).toVariant().toStringList();
            std::array<double, 3> at = FigureProfile{}.band_at;
            for (Band b : kBands) {
              const auto i = static_cast<std::size_t>(b);
              const QString name = QString::fromLatin1(band_name(b));
              const double v = bands.value(name).toDouble(-1);
              if (v > 0 && v < 1) at[i] = v;
              model_placed_[i] = placed.contains(name) && v > 0 && v < 1;
            }
            const FigureProfile ordered = with_landmarks(FigureProfile{}, at[0], at[1], at[2]);
            model_bands_ = ordered.band_at;
            push_profile();
          },
          QStringLiteral("Model landmarks"));
}

// ---- proposals -------------------------------------------------------------------------------

void FigureLabWidget::save_proposal() {
  const Subject* s = current_subject();
  if (!s) {
    reply_->setText(QStringLiteral("Pick a subject first."));
    return;
  }
  const bool from3d = proposal_source() == 1;
  const bool available = from3d ? pane3d_->hasModel() : pane2d_->hasImage();
  const QString asset = proposal_asset();
  if (!available || asset.isEmpty()) {
    reply_->setText(from3d ? QStringLiteral("No model is loaded to take readings from.")
                           : QStringLiteral("No concept is loaded to take readings from."));
    return;
  }
  if (!from3d && safe_image_) {
    reply_->setText(QStringLiteral("Safe Share is on, so the concept may be a mask and its "
                                   "readings are not the art's. Turn Safe Share off in the Atlas, "
                                   "or save the 3D model's readings."));
    return;
  }
  flush_landmarks();
  pane3d_->flush();
  const QJsonObject body = proposal_body_now(note_->text());
  const quint64 generation = ++proposal_gen_;
  save_->setEnabled(false);
  reply_->setText(QStringLiteral("Saving..."));
  request("POST", proposals_path(), &body, true, kTimeoutMs,
          [this, generation](const LabReply& reply) {
            if (generation != proposal_gen_) return;
            save_->setEnabled(true);
            reply_->setText(proposal_reply_text(reply));
            if (reply.ok) set_status(proposal_reply_text(reply));
          },
          QStringLiteral("Saving the proposal"));
}

// ---- trait map -------------------------------------------------------------------------------

void FigureLabWidget::reload_traitmap() {
  const QString x = x_box_->currentText();
  const QString y = y_box_->currentText();
  QString split = split_box_->currentText();
  if (split == QStringLiteral("(none)")) split.clear();
  if (x == y) {
    traitmap_status_->setText(QStringLiteral("Across and down must be different fields."));
    return;
  }
  traitmap_requested_ = true;
  const quint64 generation = ++traitmap_gen_;
  traitmap_status_->setText(QStringLiteral("Counting the cards..."));
  request("GET", traitmap_path(x, y, split), nullptr, true, kTimeoutMs,
          [this, generation](const LabReply& reply) {
            if (generation != traitmap_gen_) return;
            if (!reply.ok) {
              traitmap_status_->setText(reply.error);
              return;
            }
            apply_traitmap(parse_traitmap(reply.json));
          },
          QStringLiteral("Trait map"));
}

void FigureLabWidget::apply_traitmap(const TraitMap& map) {
  traitmap_ = map;
  grid_->setMap(map);
  refresh_pickers(&map);
  unknown_->setText(
      QStringLiteral("Unknown (null or TBD on %1 or %2): %3, not placed in any cell.%4")
          .arg(map.x_field, map.y_field)
          .arg(map.unknown_count)
          .arg(map.unknown_ids.isEmpty() ? QString()
                                         : QStringLiteral("\n") + map.unknown_ids.join(QStringLiteral(", "))));
  empty_list_->clear();
  for (const auto& [x, y] : map.empty) empty_list_->addItem(QStringLiteral("%1 x %2").arg(x, y));
  int placed = 0;
  for (const TraitCell& c : map.cells) placed += c.count;
  traitmap_status_->setText(
      QStringLiteral("%1 characters in %2 cells, %3 empty cells, %4 unknown. From the cards only; "
                     "colour is the count (light = few, dark = many), hatched cells are empty.")
          .arg(placed)
          .arg(map.cells.size())
          .arg(map.empty.size())
          .arg(map.unknown_count));
}

}  // namespace rp::dashboard::figure_lab
