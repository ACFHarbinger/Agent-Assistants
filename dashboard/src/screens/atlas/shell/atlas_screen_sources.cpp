#include "screens/atlas/shell/atlas_screen_detail.hpp"

namespace rp::dashboard::atlas_shell {

QString AtlasWidget::portrait_cache_key(const std::string& char_id,
                                        const QString& size_token) const {
  return QStringLiteral("%1|%2|safe=%3")
      .arg(QString::fromStdString(char_id), size_token, safe_share_ ? "1" : "0");
}

void AtlasWidget::bind_character_avatar(AtlasAvatarWidget* avatar, const AtlasCharacter& ch,
                                        const QString& size_token) {
  if (!avatar) return;
  const PortraitVisualState st = portrait_visual_state(ch.portrait, safe_share_);
  const QString initials = QString::fromStdString(character_initials(ch.name));
  const QString tier_badge = QString::fromStdString(portrait_tier_badge(ch.portrait, safe_share_));
  const QColor rim = confidence_rim_color(ch.confidence);
  const bool dashed = is_dashed_confidence(ch.confidence);

  if (st == PortraitVisualState::Missing) {
    avatar->set_character_visual(initials, st, tier_badge, rim, dashed);
    return;
  }

  const QString key = portrait_cache_key(ch.id, size_token);
  if (portrait_cache_.contains(key)) {
    avatar->set_character_visual(initials, st, tier_badge, rim, dashed, portrait_cache_.value(key));
    return;
  }

  // Offline / no-ApiClient fallback: never leak >T0 or unknown-tier pixels when Safe Share is ON!
  if (!api_) {
    QImage local_img;
    if (st != PortraitVisualState::SafeMasked && !ch.portrait.path.empty()) {
      const auto resolved = resolve_source_path(repo_root_, ch.portrait.path);
      if (resolved.ok && resolved.exists) {
        local_img.load(QString::fromStdString(resolved.absolute_path.string()));
        if (!local_img.isNull()) portrait_cache_.insert(key, local_img);
      }
    }
    avatar->set_character_visual(initials, st, tier_badge, rim, dashed, local_img);
    return;
  }

  // Live control server path: paint immediate confidence frame, then fetch bytes from U1 route.
  avatar->set_character_visual(initials, st, tier_badge, rim, dashed);
  fetch_portrait_async(ch, size_token, QPointer<AtlasAvatarWidget>(avatar));
}

void AtlasWidget::fetch_portrait_async(const AtlasCharacter& ch, const QString& size_token,
                                       QPointer<AtlasAvatarWidget> target) {
  if (!api_ || !target) return;
  const uint64_t gen = portrait_generation_;
  const QString key = portrait_cache_key(ch.id, size_token);
  const QString route =
      QString::fromStdString(portrait_request_path(ch, size_token.toStdString(), safe_share_));
  if (route.isEmpty()) return;

  api_->get_bytes(route, [this, gen, key, target](const rp::dashboard::ApiResponse& resp) {
    if (gen != portrait_generation_) return;
    if (!resp.ok || resp.status >= 400 || resp.raw_body.isEmpty()) return;
    QImage decoded;
    if (!decoded.loadFromData(resp.raw_body)) return;
    portrait_cache_.insert(key, decoded);
    if (target) target->set_image(decoded);
  });
}

void AtlasWidget::bind_region_medallion(AtlasAvatarWidget* avatar, const AtlasRegion& r) {
  if (!avatar) return;
  const bool inferred = (r.placement_confidence == "inferred");
  const bool drafted = (r.coord_confidence == "drafted");
  const QColor rim = confidence_rim_color(r.placement_confidence);
  const bool dashed = is_dashed_confidence(r.placement_confidence);

  QImage med;
  const std::string rel = picked_pin_medallion_rel_path(r.id);
  if (!rel.empty()) {
    const auto resolved = resolve_source_path(repo_root_, rel);
    if (resolved.ok && resolved.exists) {
      med.load(QString::fromStdString(resolved.absolute_path.string()));
    }
  }
  avatar->set_region_visual(QString::fromStdString(character_initials(r.title)), rim, dashed,
                            drafted && !inferred, inferred, med);
}

void AtlasWidget::trigger_inspector_crossfade() {
  if (!inspector_opacity_ || !crossfade_anim_) return;
  const int dur = effective_anim_duration_ms(kAnimInspectorCrossfadeMs, animations_enabled_);
  last_crossfade_duration_ms_ = dur;
  crossfade_anim_->stop();
  if (dur <= 0 || !isVisible()) {
    inspector_opacity_->setOpacity(1.0);
    return;
  }
  crossfade_anim_->setDuration(dur);
  crossfade_anim_->setStartValue(0.35);
  crossfade_anim_->setEndValue(1.0);
  crossfade_anim_->start();
}

SourceRef AtlasWidget::primary_source_for_selection() const {
  if (selection_kind_ == SelectionKind::Region) {
    if (const auto* r = find_region(index_, selected_id_.toStdString())) {
      return r->source;
    }
  } else if (selection_kind_ == SelectionKind::Building) {
    const auto fb =
        find_building(index_, selected_id_.toStdString(), selected_building_region_id_.toStdString());
    if (fb.building) return fb.building->source;
  } else if (selection_kind_ == SelectionKind::Character) {
    if (const auto* ch = find_character(index_, selected_id_.toStdString())) {
      if (!ch->lore.file.empty()) return ch->lore;
      if (!ch->brief.file.empty()) return ch->brief;
      if (!ch->squad_source.file.empty()) return ch->squad_source;
      if (!ch->lore.empty()) return ch->lore;
      if (!ch->brief.empty()) return ch->brief;
    }
  } else if (selection_kind_ == SelectionKind::Faction) {
    if (const auto* fac = find_faction(index_, selected_id_.toStdString())) {
      return fac->source;
    }
  }
  return {};
}

bool AtlasWidget::open_selected_source(bool show_dialog) {
  SourceRef ref = primary_source_for_selection();
  if (ref.file.empty() && selection_kind_ == SelectionKind::Region) {
    if (const auto* r = find_region(index_, selected_id_.toStdString())) {
      for (const auto& cl : r->characters) {
        if (!cl.source.file.empty()) {
          ref = cl.source;
          break;
        }
      }
      if (ref.file.empty()) {
        ref.file = "game/data/world_map/world_map.json";
        ref.quote = r->id;
      }
    }
  } else if (ref.file.empty() && selection_kind_ == SelectionKind::Building) {
    ref.file = "game/data/world_map/world_map.json";
    ref.quote = selected_id_.toStdString();
  }

  const auto resolved = resolve_source_path(repo_root_, ref.file);
  if (!resolved.ok || !resolved.exists) {
    if (status_cb_) status_cb_(resolved.reason);
    return false;
  }

  const int line = locate_source_line(resolved.absolute_path, ref);
  last_opened_source_file_ = QString::fromStdString(ref.file);
  last_opened_source_line_ = line;
  emit source_open_requested(last_opened_source_file_, QString::fromStdString(ref.anchor), line);

  if (show_dialog) {
    show_source_preview_dialog(resolved.absolute_path, ref, line);
  }
  return true;
}

bool AtlasWidget::open_source_location(const QString& file_rel, const QString& anchor, int line,
                                       bool show_dialog) {
  SourceRef ref;
  ref.file = file_rel.toStdString();
  ref.anchor = anchor.toStdString();
  ref.line = line;

  const auto resolved = resolve_source_path(repo_root_, ref.file);
  if (!resolved.ok || !resolved.exists) {
    if (status_cb_) status_cb_(resolved.reason);
    return false;
  }

  const int resolved_line = (line > 0) ? line : locate_source_line(resolved.absolute_path, ref);
  last_opened_source_file_ = QString::fromStdString(ref.file);
  last_opened_source_line_ = resolved_line;
  emit source_open_requested(last_opened_source_file_, anchor, resolved_line);

  if (show_dialog) {
    show_source_preview_dialog(resolved.absolute_path, ref, resolved_line);
  }
  return true;
}

void AtlasWidget::show_source_preview_dialog(const std::filesystem::path& abs_path,
                                             const SourceRef& ref, int line) {
  if (active_source_dialog_) {
    active_source_dialog_->close();
    active_source_dialog_->deleteLater();
    active_source_dialog_ = nullptr;
  }

  auto* dlg = new QDialog(this);
  dlg->setAttribute(Qt::WA_DeleteOnClose);
  dlg->setWindowTitle(
      QStringLiteral("Source (Read-Only): %1:%2").arg(QString::fromStdString(ref.file), QString::number(line)));
  dlg->resize(760, 520);

  auto* lay = new QVBoxLayout(dlg);
  auto* hdr = new QLabel(
      QStringLiteral("%1  (line %2%3)")
          .arg(QString::fromStdString(ref.file), QString::number(line),
               ref.anchor.empty() ? QString()
                                  : QStringLiteral(" · ") + QString::fromStdString(ref.anchor)),
      dlg);
  hdr->setWordWrap(true);
  QFont hf = hdr->font();
  hf.setBold(true);
  hdr->setFont(hf);
  lay->addWidget(hdr);

  auto* viewer = new QPlainTextEdit(dlg);
  viewer->setReadOnly(true);
  viewer->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
  QFile f(QString::fromStdString(abs_path.string()));
  if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
    QTextStream ts(&f);
    viewer->setPlainText(ts.readAll());
  }
  if (line > 0) {
    const QTextBlock blk = viewer->document()->findBlockByLineNumber(line - 1);
    if (blk.isValid()) {
      QTextCursor cur(blk);
      viewer->setTextCursor(cur);
      viewer->centerCursor();
      QList<QTextEdit::ExtraSelection> extras;
      QTextEdit::ExtraSelection sel;
      sel.format.setBackground(QColor("#3d2b18"));
      sel.format.setProperty(QTextFormat::FullWidthSelection, true);
      sel.cursor = cur;
      extras.push_back(sel);
      viewer->setExtraSelections(extras);
    }
  }
  lay->addWidget(viewer, 1);

  auto* btn_row = new QHBoxLayout();
  auto* ext_btn = new QPushButton(QStringLiteral("Open in external editor"), dlg);
  connect(ext_btn, &QPushButton::clicked, dlg, [abs_path]() {
    QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdString(abs_path.string())));
  });
  auto* close_btn = new QPushButton(QStringLiteral("Close"), dlg);
  connect(close_btn, &QPushButton::clicked, dlg, &QDialog::accept);
  btn_row->addWidget(ext_btn);
  btn_row->addStretch(1);
  btn_row->addWidget(close_btn);
  lay->addLayout(btn_row);

  active_source_dialog_ = dlg;
  connect(dlg, &QObject::destroyed, this, [this, dlg]() {
    if (active_source_dialog_ == dlg) active_source_dialog_ = nullptr;
  });
  dlg->show();
}

AtlasCommitDiffDialog* AtlasWidget::open_commit_diff_preview(const QString& full_sha,
                                                             const QString& date_iso,
                                                             const QString& author,
                                                             const QString& subject,
                                                             bool trigger_fetch) {
  if (!active_commit_diff_dialog_) {
    auto* dlg = new AtlasCommitDiffDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose, true);
    dlg->set_api_client(api_);
    connect(dlg, &AtlasCommitDiffDialog::open_source_requested, this,
            [this](const QString& file_rel, int new_line) {
              open_source_location(file_rel, QString(), new_line, true);
            });
    connect(dlg, &AtlasCommitDiffDialog::commit_hash_copied, this,
            [this](const QString& sha) {
              last_copied_commit_sha_ = sha;
              emit commit_hash_copied(sha);
              if (status_cb_) status_cb_("Copied commit SHA: " + sha.toStdString());
            });
    connect(dlg, &QObject::destroyed, this, [this, dlg]() {
      if (active_commit_diff_dialog_ == dlg) active_commit_diff_dialog_ = nullptr;
    });
    active_commit_diff_dialog_ = dlg;
  } else {
    active_commit_diff_dialog_->set_api_client(api_);
  }
  active_commit_diff_dialog_->load_commit(full_sha, date_iso, author, subject, trigger_fetch);
  active_commit_diff_dialog_->show();
  active_commit_diff_dialog_->raise();
  return active_commit_diff_dialog_;
}

void AtlasWidget::sync_map_change_highlights() {
  if (!map_widget_) return;
  rp::dashboard::atlas::MapChangeHighlights hl;
  if (changes_panel_) {
    const std::string& filtered = changes_panel_->filtered_feed_json();
    const std::string sel_sha = changes_panel_->selected_commit_sha().toStdString();
    const std::string since_lbl = changes_panel_->active_highlight_label().toStdString();
    if (!filtered.empty()) {
      rp::dashboard::atlas::parse_and_map_changes_json(
          filtered, map_widget_->model(), hl, sel_sha, {}, since_lbl);
    } else {
      hl.since_label = since_lbl;
    }
  }
  map_widget_->set_change_highlights(std::move(hl));
}

void AtlasWidget::sync_changes_panel_selection() {
  auto push = [this](const QString& kind, const QString& id, const QString& label) {
    if (changes_panel_) changes_panel_->set_current_selection(kind, id, label);
    if (decisions_panel_) decisions_panel_->set_current_selection(kind, id, label);
  };
  if (selection_kind_ == SelectionKind::None || selected_id_.isEmpty()) {
    push({}, {}, {});
    return;
  }
  const std::string sid = selected_id_.toStdString();
  if (selection_kind_ == SelectionKind::Character) {
    const auto* ch = find_character(index_, sid);
    push(QStringLiteral("character"), selected_id_,
         ch ? QString::fromStdString(ch->name) : selected_id_);
  } else if (selection_kind_ == SelectionKind::Region) {
    const auto* r = find_region(index_, sid);
    push(QStringLiteral("region"), selected_id_,
         r ? QString::fromStdString(r->title) : selected_id_);
  } else if (selection_kind_ == SelectionKind::Building) {
    const auto fb = find_building(index_, sid, selected_building_region_id_.toStdString());
    push(QStringLiteral("building"), selected_id_,
         fb.building ? QString::fromStdString(fb.building->title) : selected_id_);
  } else if (selection_kind_ == SelectionKind::Faction) {
    const auto* f = find_faction(index_, sid);
    push(QStringLiteral("faction"), selected_id_,
         f ? QString::fromStdString(f->name) : selected_id_);
  } else {
    push({}, {}, {});
  }
}

void AtlasWidget::copy_commit_sha(const QString& full_sha) {
  if (full_sha.isEmpty()) return;
  last_copied_commit_sha_ = full_sha;
  if (auto* cb = QApplication::clipboard()) {
    cb->setText(full_sha);
  }
  emit commit_hash_copied(full_sha);
  if (status_cb_) status_cb_("Copied commit SHA: " + full_sha.toStdString());
}

void AtlasWidget::refresh_last_changed_row() {
  if (!last_changed_frame_ || !last_changed_label_ || !last_changed_sha_btn_ ||
      !last_changed_retry_btn_) {
    return;
  }
  last_changed_full_sha_.clear();
  last_changed_sha_btn_->hide();
  last_changed_retry_btn_->hide();

  if (selection_kind_ == SelectionKind::None || selected_id_.isEmpty()) {
    last_changed_frame_->hide();
    return;
  }
  last_changed_frame_->show();

  if (entity_changes_loading_ && !entity_changes_loaded_) {
    last_changed_label_->setText(QStringLiteral("Loading commit history from /lore/changes…"));
    return;
  }
  if (!entity_changes_error_.isEmpty() && !entity_changes_loaded_) {
    last_changed_label_->setText(entity_changes_error_);
    last_changed_retry_btn_->show();
    return;
  }

  std::string kind_hint;
  switch (selection_kind_) {
    case SelectionKind::Region:
      kind_hint = "region";
      break;
    case SelectionKind::Building:
      kind_hint = "building";
      break;
    case SelectionKind::Character:
      kind_hint = "character";
      break;
    case SelectionKind::Faction:
      kind_hint = "faction";
      break;
    case SelectionKind::None:
      break;
  }

  const auto* entry = entity_changes_.find_entity(selected_id_.toStdString(), kind_hint);
  if (!entry || !entry->last_commit.has_value()) {
    last_changed_label_->setText(
        entity_changes_loaded_ ? QStringLiteral("? (no git commit recorded for this source)")
                               : QStringLiteral("?"));
    return;
  }

  const auto& commit = *entry->last_commit;
  last_changed_full_sha_ = QString::fromStdString(commit.sha);
  last_changed_sha_btn_->setText(QString::fromStdString(format_short_sha(commit.sha)));
  last_changed_sha_btn_->setToolTip(
      QStringLiteral("Click to copy full commit SHA: %1").arg(last_changed_full_sha_));
  last_changed_sha_btn_->show();
  last_changed_label_->setText(QString::fromStdString(format_last_changed_summary(commit)));
}

}  // namespace rp::dashboard::atlas_shell
