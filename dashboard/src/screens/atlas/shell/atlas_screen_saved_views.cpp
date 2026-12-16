#include "screens/atlas/shell/atlas_screen_detail.hpp"

namespace rp::dashboard::atlas_shell {

namespace {
constexpr const char* kSavedViewsSettingsKey = "atlas/saved_views/json";
}  // namespace

void AtlasWidget::load_saved_views_from_store() {
  auto settings = rp::dashboard::common::LayoutStore::make_settings();
  const QString raw = settings->value(QString::fromLatin1(kSavedViewsSettingsKey)).toString();
  std::vector<SavedAtlasView> parsed;
  if (deserialize_saved_views_json(raw.toStdString(), parsed)) {
    saved_views_ = std::move(parsed);
  }
}

void AtlasWidget::persist_saved_views_to_store() {
  auto settings = rp::dashboard::common::LayoutStore::make_settings();
  const std::string json = serialize_saved_views_json(saved_views_);
  settings->setValue(QString::fromLatin1(kSavedViewsSettingsKey), QString::fromStdString(json));
  settings->sync();
}

void AtlasWidget::reload_saved_views() {
  load_saved_views_from_store();
  rebuild_saved_views_menu();
}

void AtlasWidget::clear_saved_views() {
  saved_views_.clear();
  active_saved_view_name_.clear();
  auto settings = rp::dashboard::common::LayoutStore::make_settings();
  settings->remove(QString::fromLatin1(kSavedViewsSettingsKey));
  settings->sync();
  rebuild_saved_views_menu();
  emit saved_views_changed();
}

void AtlasWidget::rebuild_saved_views_menu() {
  if (!views_menu_) return;
  views_menu_->clear();

  if (views_btn_) {
    views_btn_->setText(saved_views_.empty()
                            ? QStringLiteral("Views ▾")
                            : QStringLiteral("Views (%1) ▾").arg(saved_views_.size()));
  }

  if (saved_views_.empty()) {
    QAction* empty_act = views_menu_->addAction(QStringLiteral("(No saved views yet)"));
    empty_act->setEnabled(false);
  } else {
    for (const auto& v : saved_views_) {
      const QString qname = QString::fromStdString(v.name);
      const QString summary = QString::fromStdString(format_saved_view_summary(v));
      QAction* act = views_menu_->addAction(QStringLiteral("%1  —  %2").arg(qname, summary));
      act->setCheckable(true);
      act->setChecked(!active_saved_view_name_.isEmpty() &&
                      active_saved_view_name_.compare(qname, Qt::CaseInsensitive) == 0);
      connect(act, &QAction::triggered, this, [this, qname]() { open_saved_view(qname); });
    }
  }

  views_menu_->addSeparator();
  QAction* save_act = views_menu_->addAction(QStringLiteral("Save Current View…"));
  connect(save_act, &QAction::triggered, this, [this]() { open_saved_views_dialog(true); });
  QAction* manage_act = views_menu_->addAction(QStringLiteral("Manage Saved Views…"));
  connect(manage_act, &QAction::triggered, this, [this]() { open_saved_views_dialog(false); });
}

SavedAtlasView AtlasWidget::capture_current_view(const QString& name) const {
  SavedAtlasView v;
  v.name = name.trimmed().toStdString();
  v.mode = view_mode_;
  v.undecided_only = undecided_only_;
  v.show_mechanics = show_mechanics_;
  v.safe_share = safe_share_;

  if (map_widget_) {
    const auto& mv = map_widget_->view_state();
    v.zoom = mv.zoom;
    v.pan_x = mv.pan_x;
    v.pan_y = mv.pan_y;

    const int pw = map_widget_->model().plate.width > 0 ? map_widget_->model().plate.width : 1672;
    const int ph = map_widget_->model().plate.height > 0 ? map_widget_->model().plate.height : 941;
    if (map_widget_->width() > 0 && map_widget_->height() > 0 && mv.zoom > 0.0) {
      const auto c = rp::dashboard::atlas::screen_to_uv(
          mv, static_cast<double>(map_widget_->width()) * 0.5,
          static_cast<double>(map_widget_->height()) * 0.5, pw, ph);
      v.has_center_uv = true;
      v.center_u = std::clamp(c.x, 0.0, 1.0);
      v.center_v = std::clamp(c.y, 0.0, 1.0);
    }

    v.region_art_enabled = map_widget_->region_art_enabled();
    v.region_art_opacity = map_widget_->region_art_opacity();
    v.buildings_enabled = map_widget_->buildings_enabled();
    v.pin_portraits_enabled = map_widget_->pin_portraits_enabled();
    v.pin_medallions_enabled = map_widget_->pin_medallions_enabled();
  }

  if (selection_kind_ == SelectionKind::Character && !selected_id_.isEmpty()) {
    v.selected_who_id = selected_id_.toStdString();
  } else if (selection_kind_ == SelectionKind::Region && !selected_id_.isEmpty()) {
    v.selected_pin_id = selected_id_.toStdString();
    if (map_widget_ && !map_widget_->selected_building_id().isEmpty() &&
        map_widget_->selected_building_region_id() == selected_id_) {
      v.selected_building_region_id = map_widget_->selected_building_region_id().toStdString();
      v.selected_building_id = map_widget_->selected_building_id().toStdString();
    }
  } else if (map_widget_) {
    if (!map_widget_->selected_building_id().isEmpty()) {
      v.selected_building_region_id = map_widget_->selected_building_region_id().toStdString();
      v.selected_building_id = map_widget_->selected_building_id().toStdString();
    }
    if (!map_widget_->selected_pin().isEmpty()) {
      v.selected_pin_id = map_widget_->selected_pin().toStdString();
    }
  }
  return v;
}

bool AtlasWidget::save_current_view(const QString& name, QString* error_out) {
  load_saved_views_from_store();
  SavedAtlasView snap = capture_current_view(name);
  std::string err;
  if (!upsert_saved_view(saved_views_, std::move(snap), &err)) {
    if (error_out) *error_out = QString::fromStdString(err);
    return false;
  }
  active_saved_view_name_ = name.trimmed();
  persist_saved_views_to_store();
  rebuild_saved_views_menu();
  if (status_cb_) {
    status_cb_("Saved Atlas view: " + active_saved_view_name_.toStdString());
  }
  emit saved_views_changed();
  return true;
}

bool AtlasWidget::open_saved_view(const QString& name, QString* notice_out) {
  load_saved_views_from_store();
  const SavedAtlasView* found = find_saved_view(saved_views_, name.toStdString());
  if (!found) {
    const QString msg = QStringLiteral("Saved view '%1' was not found.").arg(name.trimmed());
    show_saved_view_notice(msg);
    if (notice_out) *notice_out = msg;
    emit saved_view_opened(name.trimmed(), msg);
    return false;
  }

  const SavedAtlasView view = *found;
  active_saved_view_name_ = QString::fromStdString(view.name);

  // Restore view mode, Safe Share, and global filters first.
  set_view_mode(view.mode);
  set_safe_share(view.safe_share);
  set_undecided_only(view.undecided_only);
  set_show_mechanics(view.show_mechanics);

  // Restore map layer toggles & exact camera position.
  if (map_widget_) {
    map_widget_->set_region_art_enabled(view.region_art_enabled);
    map_widget_->set_region_art_opacity(view.region_art_opacity);
    map_widget_->set_buildings_enabled(view.buildings_enabled);
    map_widget_->set_pin_portraits_enabled(view.pin_portraits_enabled);
    map_widget_->set_pin_medallions_enabled(view.pin_medallions_enabled);

    const int pw = map_widget_->model().plate.width > 0 ? map_widget_->model().plate.width : 1672;
    const int ph = map_widget_->model().plate.height > 0 ? map_widget_->model().plate.height : 941;
    rp::dashboard::atlas::MapView target{view.zoom, view.pan_x, view.pan_y};
    if (view.has_center_uv && map_widget_->width() > 0 && map_widget_->height() > 0) {
      target = rp::dashboard::atlas::focus_uv(static_cast<double>(map_widget_->width()),
                                              static_cast<double>(map_widget_->height()), pw, ph,
                                              view.center_u, view.center_v, view.zoom);
    }
    map_widget_->set_view_state(target);
  }

  // Restore selection gracefully: if a pin, building, or character no longer exists in the
  // live lore index, the view still opens cleanly and reports a clear notice (#295).
  QStringList notices;
  if (!view.selected_who_id.empty()) {
    if (map_widget_) map_widget_->set_selected_building({}, {});
    if (!select_character(QString::fromStdString(view.selected_who_id), /*focus_map=*/false)) {
      notices << QStringLiteral("Character '%1' no longer exists")
                     .arg(QString::fromStdString(view.selected_who_id));
    }
  } else if (!view.selected_building_id.empty()) {
    const QString rid = QString::fromStdString(view.selected_building_region_id);
    const QString bid = QString::fromStdString(view.selected_building_id);
    const bool bldg_exists =
        map_widget_ &&
        map_widget_->model().find_building(view.selected_building_region_id,
                                           view.selected_building_id) != nullptr;
    if (bldg_exists) {
      if (!rid.isEmpty()) select_pin(rid, /*focus_map=*/false);
      map_widget_->set_selected_building(rid, bid);
    } else {
      if (map_widget_) map_widget_->set_selected_building({}, {});
      if (!rid.isEmpty() && find_region(index_, view.selected_building_region_id)) {
        select_pin(rid, /*focus_map=*/false);
      } else if (!rid.isEmpty() && !view.selected_pin_id.empty() &&
                 !find_region(index_, view.selected_pin_id)) {
        notices << QStringLiteral("Pin '%1' no longer exists")
                       .arg(QString::fromStdString(view.selected_pin_id));
      }
      notices << QStringLiteral("Building '%1/%2' no longer exists").arg(rid, bid);
    }
  } else if (!view.selected_pin_id.empty()) {
    if (map_widget_) map_widget_->set_selected_building({}, {});
    if (!select_pin(QString::fromStdString(view.selected_pin_id), /*focus_map=*/false)) {
      notices << QStringLiteral("Pin '%1' no longer exists")
                     .arg(QString::fromStdString(view.selected_pin_id));
    }
  } else if (map_widget_) {
    map_widget_->set_selected_building({}, {});
  }

  QString combined_notice;
  if (!notices.isEmpty()) {
    combined_notice = QStringLiteral("Opened view '%1' with notice: %2.")
                          .arg(active_saved_view_name_, notices.join(QStringLiteral("; ")));
    show_saved_view_notice(combined_notice);
  } else {
    dismiss_saved_view_notice();
    if (status_cb_) {
      status_cb_("Opened Atlas view: " + active_saved_view_name_.toStdString());
    }
  }

  rebuild_saved_views_menu();
  if (notice_out) *notice_out = combined_notice;
  emit saved_view_opened(active_saved_view_name_, combined_notice);
  return true;
}

bool AtlasWidget::rename_saved_view(const QString& old_name, const QString& new_name,
                                    QString* error_out) {
  load_saved_views_from_store();
  std::string err;
  if (!rename_saved_view_in_list(saved_views_, old_name.toStdString(), new_name.toStdString(),
                                 &err)) {
    if (error_out) *error_out = QString::fromStdString(err);
    return false;
  }
  if (active_saved_view_name_.compare(old_name.trimmed(), Qt::CaseInsensitive) == 0) {
    active_saved_view_name_ = new_name.trimmed();
  }
  persist_saved_views_to_store();
  rebuild_saved_views_menu();
  emit saved_views_changed();
  return true;
}

bool AtlasWidget::delete_saved_view(const QString& name) {
  load_saved_views_from_store();
  if (!delete_saved_view_from_list(saved_views_, name.toStdString())) return false;
  if (active_saved_view_name_.compare(name.trimmed(), Qt::CaseInsensitive) == 0) {
    active_saved_view_name_.clear();
  }
  persist_saved_views_to_store();
  rebuild_saved_views_menu();
  emit saved_views_changed();
  return true;
}

QString AtlasWidget::saved_view_deep_link(const QString& name) const {
  return QString::fromStdString(format_atlas_saved_view_uri(name.toStdString()));
}

void AtlasWidget::show_saved_view_notice(const QString& notice) {
  last_saved_view_notice_ = notice;
  if (saved_view_notice_label_) saved_view_notice_label_->setText(notice);
  if (saved_view_notice_bar_) saved_view_notice_bar_->setVisible(!notice.isEmpty());
  if (status_cb_ && !notice.isEmpty()) status_cb_(notice.toStdString());
}

void AtlasWidget::dismiss_saved_view_notice() {
  last_saved_view_notice_.clear();
  if (saved_view_notice_bar_) saved_view_notice_bar_->hide();
}

bool AtlasWidget::saved_view_notice_visible() const {
  return saved_view_notice_bar_ && !saved_view_notice_bar_->isHidden();
}

void AtlasWidget::open_saved_views_dialog(bool focus_save_input) {
  load_saved_views_from_store();
  AtlasSavedViewsDialog dlg(
      [this]() { return saved_views_; },
      [this](const QString& name, QString* err) { return save_current_view(name, err); },
      [this](const QString& name, QString* notice) { return open_saved_view(name, notice); },
      [this](const QString& old_n, const QString& new_n, QString* err) {
        return rename_saved_view(old_n, new_n, err);
      },
      [this](const QString& name) { return delete_saved_view(name); }, active_saved_view_name_,
      this);
  if (focus_save_input) dlg.focus_save_input();
  dlg.exec();
}

void AtlasWidget::clear_layout(QVBoxLayout* layout) {
  if (!layout) return;
  while (QLayoutItem* item = layout->takeAt(0)) {
    if (QWidget* w = item->widget()) {
      w->hide();
      w->setParent(nullptr);
      w->deleteLater();
    }
    delete item;
  }
}

}  // namespace rp::dashboard::atlas_shell
