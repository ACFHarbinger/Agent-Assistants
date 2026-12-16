#include "atlas_map_widget.hpp"

#include "atlas_map_widget_detail.hpp"
#include "screens/atlas/buildings/atlas_building_model.hpp"

#if defined(RP_ATLAS_MAP_HAS_API_CLIENT) && RP_ATLAS_MAP_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

#include <QFileInfo>
#include <QMetaObject>
#include <QPointer>

#include <algorithm>
#include <cmath>

namespace rp::dashboard::atlas {

void AtlasMapWidget::load_region_assets_async() {
  const uint64_t gen = art_generation_.fetch_add(1) + 1;
  if (art_thread_.joinable()) art_thread_.join();

  if (model_.pins.empty() || (repo_root_.isEmpty() && data_root_.isEmpty())) return;

  struct Job {
    std::string region_id;
    QString medallion_path;
    QString region_data_path;
    QString region_repo_path;
    bool has_custom_region_art = false;
  };
  std::vector<Job> jobs;
  jobs.reserve(model_.pins.size());
  for (const auto& pin : model_.pins) {
    Job j;
    j.region_id = pin.id;
    const QString rid_q = QString::fromStdString(pin.id);
    j.has_custom_region_art = custom_region_art_.contains(rid_q);
    if (!repo_root_.isEmpty()) {
      const std::string med = picked_pin_medallion_rel_path(pin.id);
      if (!med.empty()) j.medallion_path = QDir(repo_root_).filePath(QString::fromStdString(med));
      const std::string reg_repo = region_art_rel_path_repo(pin.id);
      if (!reg_repo.empty()) {
        j.region_repo_path = QDir(repo_root_).filePath(QString::fromStdString(reg_repo));
      }
    }
    if (!data_root_.isEmpty()) {
      const std::string reg_data = region_art_rel_path_data(pin.id);
      if (!reg_data.empty()) {
        j.region_data_path = QDir(data_root_).filePath(QString::fromStdString(reg_data));
      }
    }
    jobs.push_back(std::move(j));
  }

  struct BuildingJob {
    QString key;
    std::vector<QString> candidates;  // override, repo, data dir; @2x before 1x in each
  };
  const std::filesystem::path models_override = rp::dashboard::atlas_buildings::resolve_models_override_root();
  std::vector<BuildingJob> bldg_jobs;
  for (const auto& pin : model_.pins) {
    for (const auto& b : pin.buildings) {
      const QString key = building_cache_key(pin.id, b.id);
      if (custom_building_sprites_.contains(key)) continue;
      const std::string rel = building_sprite_rel_path_data(pin.id, b.id);
      const std::string rel2x = building_sprite_rel_path_data_2x(pin.id, b.id);
      if (rel.empty()) continue;
      BuildingJob job{key, {}};
      if (!models_override.empty()) {
        // <override>/<region>/<id>.png: the data-dir path without its atlas/models/ prefix.
        const QDir od(QString::fromStdString(models_override.string()));
        const std::size_t cut = std::string("atlas/models/").size();
        job.candidates.push_back(od.filePath(QString::fromStdString(rel2x.substr(cut))));
        job.candidates.push_back(od.filePath(QString::fromStdString(rel.substr(cut))));
      }
      if (!repo_root_.isEmpty()) {
        job.candidates.push_back(QDir(repo_root_).filePath(
            QString::fromStdString(building_sprite_rel_path_repo_2x(pin.id, b.id))));
        job.candidates.push_back(QDir(repo_root_).filePath(
            QString::fromStdString(building_sprite_rel_path_repo(pin.id, b.id))));
      }
      if (!data_root_.isEmpty()) {
        job.candidates.push_back(QDir(data_root_).filePath(QString::fromStdString(rel2x)));
        job.candidates.push_back(QDir(data_root_).filePath(QString::fromStdString(rel)));
      }
      if (!job.candidates.empty()) bldg_jobs.push_back(std::move(job));
    }
  }

  QPointer<AtlasMapWidget> self(this);
  art_thread_ = std::thread([self, gen, jobs = std::move(jobs),
                             bldg_jobs = std::move(bldg_jobs)]() {
    struct LoadedArt {
      QString region_id;
      QImage medallion;
      QImage medallion_desat;
      QImage vignette;
      QImage vignette_desat;
    };
    struct LoadedBuildingSprite {
      QString key;
      QImage sprite;
      QImage sprite_desat;
    };
    std::vector<LoadedArt> results;
    results.reserve(jobs.size());

    for (const auto& j : jobs) {
      if (!self || self->art_generation_.load() != gen) return;
      LoadedArt out;
      out.region_id = QString::fromStdString(j.region_id);

      QImage med_raw;
      if (!j.medallion_path.isEmpty() && QFileInfo::exists(j.medallion_path)) {
        med_raw.load(j.medallion_path);
        if (!med_raw.isNull()) {
          out.medallion = crop_portrait_square(med_raw, 84);
          out.medallion_desat = desaturate_image(out.medallion, 0.55);
        }
      }

      if (!j.has_custom_region_art) {
        QImage reg_raw;
        if (!j.region_data_path.isEmpty() && QFileInfo::exists(j.region_data_path)) {
          reg_raw.load(j.region_data_path);
        } else if (!j.region_repo_path.isEmpty() && QFileInfo::exists(j.region_repo_path)) {
          reg_raw.load(j.region_repo_path);
        } else if (!med_raw.isNull()) {
          // Soft feathered vignette fallback from picked medallion until U7 drops region art.
          reg_raw = med_raw;
        }
        if (!reg_raw.isNull()) {
          out.vignette = feather_region_vignette(reg_raw, 224);
          out.vignette_desat = desaturate_image(out.vignette, 0.55);
        }
      }
      if (!out.medallion.isNull() || !out.vignette.isNull()) {
        results.push_back(std::move(out));
      }
    }

    std::vector<LoadedBuildingSprite> bldg_results;
    bldg_results.reserve(bldg_jobs.size());
    for (const auto& bj : bldg_jobs) {
      if (!self || self->art_generation_.load() != gen) return;
      QString chosen;
      for (const QString& cand : bj.candidates) {
        if (!cand.isEmpty() && QFileInfo::exists(cand)) {
          chosen = cand;
          break;
        }
      }
      if (!chosen.isEmpty()) {
        QImage raw;
        if (raw.load(chosen) && !raw.isNull()) {
          LoadedBuildingSprite out;
          out.key = bj.key;
          out.sprite = raw.scaled(128, 128, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                           .convertToFormat(QImage::Format_ARGB32_Premultiplied);
          out.sprite_desat = desaturate_image(out.sprite, 0.55);
          bldg_results.push_back(std::move(out));
        }
      }
    }

    if (!self || self->art_generation_.load() != gen) return;
    QMetaObject::invokeMethod(
        self,
        [self, gen, results = std::move(results), bldg_results = std::move(bldg_results)]() {
          if (!self || self->art_generation_.load() != gen) return;
          for (const auto& r : results) {
            if (!r.medallion.isNull()) {
              self->medallion_cache_.insert(r.region_id, r.medallion);
              self->medallion_desat_cache_.insert(r.region_id, r.medallion_desat);
            }
            if (!r.vignette.isNull() && !self->custom_region_art_.contains(r.region_id)) {
              self->region_vignette_cache_.insert(r.region_id, r.vignette);
              self->region_vignette_desat_.insert(r.region_id, r.vignette_desat);
            }
          }
          for (const auto& br : bldg_results) {
            if (!br.sprite.isNull() && !self->custom_building_sprites_.contains(br.key)) {
              self->building_sprite_cache_.insert(br.key, br.sprite);
              self->building_sprite_desat_.insert(br.key, br.sprite_desat);
            }
          }
          self->update();
        },
        Qt::QueuedConnection);
  });
}

QString AtlasMapWidget::portrait_cache_key(const std::string& char_id, bool safe) const {
  return QString::fromStdString(char_id) + (safe ? "|safe=1" : "|safe=0");
}

void AtlasMapWidget::request_character_portrait(const std::string& char_id) {
  const MapCharacterInfo* ch = model_.find_character(char_id);
  if (!ch || !ch->portrait.available) return;

  const QString key = portrait_cache_key(char_id, safe_share_);
  if (portrait_cache_.contains(key) || portrait_in_flight_.contains(key)) return;

  const std::string url = build_portrait_url(char_id, "thumb", safe_share_);
  if (url.empty()) return;

  const uint64_t gen = portrait_generation_.load();
  QPointer<AtlasMapWidget> self(this);

  // 1. Explicit fetcher hook (tests / custom transport).
  if (portrait_fetcher_) {
    portrait_in_flight_.insert(key);
    portrait_fetcher_(QString::fromStdString(url), [self, gen, key](bool ok, const QByteArray& bytes) {
      if (!self || self->portrait_generation_.load() != gen) return;
      self->portrait_in_flight_.remove(key);
      if (ok && !bytes.isEmpty()) {
        QImage img;
        if (img.loadFromData(bytes)) {
          self->portrait_cache_.insert(key, crop_portrait_square(img, 76));
          self->update();
        }
      }
    });
    return;
  }

  // 2. Live control server via ApiClient::get_bytes (server enforces Rule 7 safe=1 masking!).
#if defined(RP_ATLAS_MAP_HAS_API_CLIENT) && RP_ATLAS_MAP_HAS_API_CLIENT
  if (api_) {
    portrait_in_flight_.insert(key);
    api_->get_bytes(QString::fromStdString(url), [self, gen, key](const rp::dashboard::ApiResponse& resp) {
      if (!self || self->portrait_generation_.load() != gen) return;
      self->portrait_in_flight_.remove(key);
      if (resp.ok && !resp.raw_body.isEmpty()) {
        QImage img;
        if (img.loadFromData(resp.raw_body)) {
          self->portrait_cache_.insert(key, crop_portrait_square(img, 76));
          self->update();
        }
      }
    });
    return;
  }
#endif

  // 3. Offline local preview fallback (demo / standalone tests):
  //    Strict Rule 7 safety: NEVER decode raw bytes when safe_share_ && tier != T0!
  const PortraitDisplayState state = classify_portrait_state(ch->portrait, safe_share_);
  if (state == PortraitDisplayState::Missing || state == PortraitDisplayState::SafeMasked) {
    return;
  }
  if (!repo_root_.isEmpty() && !ch->portrait.path.empty()) {
    const QString abs = QDir(repo_root_).filePath(QString::fromStdString(ch->portrait.path));
    if (QFileInfo::exists(abs)) {
      QImage img(abs);
      if (!img.isNull()) {
        portrait_cache_.insert(key, crop_portrait_square(img, 76));
      }
    }
  }
}

// ---------------------------------------------------------------------------
// Thread-safe off-UI-thread poster export snapshot & renderer (#297)
// ---------------------------------------------------------------------------

AtlasMapWidget::ExportSnapshot AtlasMapWidget::capture_export_snapshot() const {
  ExportSnapshot snap;
  snap.model = model_;
  snap.plate_image = plate_image_;
  snap.plate_valid = plate_valid();
  snap.plate_sha256 = plate_validation_.actual_sha256.empty() ? model_.plate.sha256
                                                             : plate_validation_.actual_sha256;
  snap.layout_opts = layout_opts_;
  // Posters are static exports: never freeze transient hover highlight into the frame.
  snap.layout_opts.hovered_item_id.clear();
  snap.building_uv_overrides = building_uv_overrides_;
  snap.safe_share = safe_share_;
  snap.region_art_enabled = region_art_enabled_;
  snap.region_art_opacity = region_art_opacity_;
  snap.buildings_enabled = buildings_enabled_;
  snap.changed_since_enabled = changed_since_enabled_;
  snap.change_highlights = change_highlights_;
  snap.nudge_mode = nudge_mode_;
  snap.selected_building_region_id = selected_building_region_id_;
  snap.selected_building_id = selected_building_id_;
  snap.base_font = font();

  snap.medallion_cache = medallion_cache_;
  snap.medallion_desat_cache = medallion_desat_cache_;
  snap.region_vignette_cache = region_vignette_cache_;
  snap.region_vignette_desat = region_vignette_desat_;
  snap.building_sprite_cache = building_sprite_cache_;
  snap.building_sprite_desat = building_sprite_desat_;

  // Rule 7 Safe Share hard boundary: when safe_share_ is ON, NEVER copy unmasked safe=0
  // portrait pixels for any character that is not provably T0!
  auto copy_char_portrait = [&](const std::string& cid) {
    const QString cid_q = QString::fromStdString(cid);
    if (snap.portrait_cache.contains(cid_q)) return;
    const MapCharacterInfo* ch = model_.find_character(cid);
    const CharacterPortraitSpec empty_spec{};
    const CharacterPortraitSpec& spec = ch ? ch->portrait : empty_spec;
    const PortraitDisplayState state = classify_portrait_state(spec, safe_share_);
    if (state == PortraitDisplayState::Missing) return;

    if (safe_share_) {
      const QImage safe_img = portrait_cache_.value(portrait_cache_key(cid, true));
      if (!safe_img.isNull()) {
        snap.portrait_cache.insert(cid_q, safe_img);
      } else if (state == PortraitDisplayState::NormalT0) {
        const QImage t0_img = portrait_cache_.value(portrait_cache_key(cid, false));
        if (!t0_img.isNull()) snap.portrait_cache.insert(cid_q, t0_img);
      }
      // SafeMasked with no cached server mask -> leave empty so renderer draws frosted T0 MASK.
    } else {
      const QImage img = portrait_cache_.value(portrait_cache_key(cid, false));
      if (!img.isNull()) snap.portrait_cache.insert(cid_q, img);
    }
  };

  for (const auto& [cid, _] : model_.characters) {
    copy_char_portrait(cid);
  }
  for (const auto& pin : model_.pins) {
    for (const auto& link : pin.characters) {
      std::string low = link.id;
      std::transform(low.begin(), low.end(), low.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      if (!low.empty()) copy_char_portrait(low);
    }
  }
  return snap;
}

}  // namespace rp::dashboard::atlas
