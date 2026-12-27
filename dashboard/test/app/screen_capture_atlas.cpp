// The Atlas pictures of screen_capture (--atlas).
//
// Without a server the Atlas shows an error line and empty panels, so none of its chips, cards,
// pins or nodes would be in a picture. It is filled here from fixtures the repository already
// holds: the lore index of the control tests and the feed samples of the Atlas tests. The two
// change feeds have no sample and are made up from ids the index holds. The map plate is a
// flat grey picture of the plate's size: no art is read.
//
// The Atlas cannot take a selection back, so the pictures come in two rounds: `unselected`
// for every look first, then `selected`. The 3D areas of the two pop-out windows are drawn by
// the GPU and come out blank; their bars and side panels are in the picture.
#include "app/screen_capture_atlas.hpp"

#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>

#include "app/main_window.hpp"
#ifdef RP_ATLAS_HAS_BUILDING_VIEWER
#include "screens/atlas/buildings/atlas_building_viewer.hpp"
#include "screens/atlas/common/atlas_today.hpp"
#endif
#ifdef RP_ATLAS_HAS_GRAPH_3D
#include "screens/atlas/graph3d/atlas_graph_3d_window.hpp"
#endif
#include "screens/atlas/map/atlas_map_widget.hpp"
#include "screens/atlas/shell/atlas_changes_panel.hpp"
#include "screens/atlas/shell/atlas_commit_diff_dialog.hpp"
#include "screens/atlas/shell/atlas_completeness_card.hpp"
#include "screens/atlas/shell/atlas_decisions_panel.hpp"
#include "screens/atlas/shell/atlas_docs_health_panel.hpp"
#include "screens/atlas/shell/atlas_mentions_section.hpp"
#include "screens/atlas/shell/atlas_open_questions_panel.hpp"
#include "screens/atlas/shell/atlas_retired_names_panel.hpp"
#include "screens/atlas/shell/atlas_screen.hpp"
#include "screens/atlas/shell/atlas_timeline_fixture.hpp"
#include "screens/atlas/shell/atlas_timeline_panel.hpp"

namespace rp::dashboard::capture {

using atlas_shell::AtlasViewMode;
using atlas_shell::AtlasWidget;
using atlas_shell::DrawerTab;

namespace {

const char kShaA[] = "1111222233334444555566667777888899990000";
const char kShaB[] = "aaaa1111bbbb2222cccc3333dddd4444eeee5555";
const char kShaC[] = "cccc1111dddd2222eeee3333ffff444400005555";

QByteArray read(const QString& path) {
  QFile file(path);
  return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

std::string text(const QJsonObject& object) {
  return QJsonDocument(object).toJson(QJsonDocument::Compact).toStdString();
}

// The sample index has two of the five levels of confidence. A few records are given the
// others, so every chip, rim and pin style is in a picture.
QJsonObject with_every_confidence(QJsonObject index) {
  QJsonArray regions = index.value(QStringLiteral("regions")).toArray();
  const char* const placement[] = {"doc", "open", "inferred"};
  for (int i = 0; i < 3 && i + 1 < regions.size(); ++i) {
    QJsonObject region = regions[i + 1].toObject();
    region.insert(QStringLiteral("placement_confidence"), QString::fromLatin1(placement[i]));
    regions[i + 1] = region;
  }
  if (regions.size() > 4) {
    QJsonObject region = regions[4].toObject();
    region.insert(QStringLiteral("coord_confidence"), QStringLiteral("unknown"));
    regions[4] = region;
  }
  index.insert(QStringLiteral("regions"), regions);
  QJsonArray characters = index.value(QStringLiteral("characters")).toArray();
  const char* const levels[] = {"overseer", "drafted", "inferred"};
  for (int i = 0; i < 3 && i + 1 < characters.size(); ++i) {
    QJsonObject character = characters[i + 1].toObject();
    character.insert(QStringLiteral("confidence"), QString::fromLatin1(levels[i]));
    characters[i + 1] = character;
  }
  index.insert(QStringLiteral("characters"), characters);
  return index;
}

QJsonObject entity(const QString& id, const char* kind) {
  return QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("kind"), QString::fromLatin1(kind)}};
}

QJsonObject commit(const char* sha, const char* date, const char* subject) {
  return QJsonObject{{QStringLiteral("sha"), QString::fromLatin1(sha)},
                     {QStringLiteral("date"), QString::fromLatin1(date)},
                     {QStringLiteral("author"), QStringLiteral("Capture")},
                     {QStringLiteral("subject"), QString::fromLatin1(subject)}};
}

}  // namespace

struct AtlasPictures::Ids {
  QString region, second_region, building_region, building, character, second_character, faction;
  QString source_file;
  QString retired_name;
};

AtlasPictures::AtlasPictures(MainWindow& window, Shot shot, std::function<void()> quiet, QString project)
    : window_(window),
      shot_(std::move(shot)),
      quiet_(std::move(quiet)),
      project_(std::move(project)),
      ids_(std::make_unique<Ids>()) {}

AtlasPictures::~AtlasPictures() = default;

AtlasWidget* AtlasPictures::atlas() const {
  auto* screen = dynamic_cast<atlas_shell::AtlasScreen*>(window_.screen_by_id("atlas"));
  return screen ? screen->atlas_widget() : nullptr;
}

// Fills the Atlas once. False, with the reason, when a fixture is missing or refused.
bool AtlasPictures::load(QString* why) {
  if (loaded_) return true;
  if (!window_.navigate_to("atlas") || atlas() == nullptr) return *why = QStringLiteral("no Atlas screen"), false;
  AtlasWidget* a = atlas();
  // Day counts, date buttons and the exports' dated names all follow the day: one fixed day, a
  // day after the newest sample question, or the same code would give other pictures tomorrow.
  atlas::set_today(QDate(2026, 11, 29));
  quiet_();  // a request that fails later would put the error line back over what is loaded here
  a->set_animations_enabled(false);
  // Refused by the absent server, a portrait is asked for again at every repaint, so the map
  // zoomed in would never be at rest. Here it is answered at once: no picture, initials shown.
  a->map_widget()->set_portrait_fetcher(
      [](const QString&, std::function<void(bool, const QByteArray&)> done) { done(false, QByteArray()); });

  const QString samples = QStringLiteral(RP_CAPTURE_ATLAS_SAMPLES);
  const QJsonObject index =
      with_every_confidence(QJsonDocument::fromJson(read(QStringLiteral(RP_CAPTURE_LORE_INDEX))).object());
  std::string error;
  if (index.isEmpty() || !a->load_index_json(text(index), &error)) {
    return *why = QStringLiteral("the lore index: ") + QString::fromStdString(error), false;
  }
  const QJsonObject plate = index.value(QStringLiteral("plate")).toObject();
  const QJsonArray size = plate.value(QStringLiteral("size")).toArray();
  QImage grey(size.at(0).toInt(), size.at(1).toInt(), QImage::Format_RGB32);
  grey.fill(QColor(74, 78, 86));
  a->map_widget()->load_plate_direct(grey, plate.value(QStringLiteral("sha256")).toString().toStdString());

  // Ids for the pictures and for the made-up change feeds.
  const QJsonArray regions = index.value(QStringLiteral("regions")).toArray();
  const QJsonArray characters = index.value(QStringLiteral("characters")).toArray();
  Ids& ids = *ids_;
  ids.region = regions.at(0).toObject().value(QStringLiteral("id")).toString();
  ids.second_region = regions.at(1).toObject().value(QStringLiteral("id")).toString();
  for (const QJsonValue& value : regions) {
    const QJsonArray buildings = value.toObject().value(QStringLiteral("buildings")).toArray();
    if (buildings.isEmpty()) continue;
    ids.building_region = value.toObject().value(QStringLiteral("id")).toString();
    ids.building = buildings.at(0).toObject().value(QStringLiteral("id")).toString();
    break;
  }
  ids.character = characters.at(0).toObject().value(QStringLiteral("id")).toString();
  ids.second_character = characters.at(1).toObject().value(QStringLiteral("id")).toString();
  ids.faction =
      index.value(QStringLiteral("factions")).toArray().at(0).toObject().value(QStringLiteral("id")).toString();
  ids.source_file = QStringLiteral("docs/capture_sample.md");  // the index names no file of its own
  ids.retired_name = index.value(QStringLiteral("retired_names")).toArray().at(0).toObject()
                         .value(QStringLiteral("name")).toString();

  const QString world = QStringLiteral("game/data/world_map/world_map.json");
  const QString bible = QStringLiteral("docs/design/bibles/lore_bible.md");
  const auto changed = [&](const QString& id, const char* kind, const QString& file, const QJsonValue& last) {
    QJsonObject row = entity(id, kind);
    row.insert(QStringLiteral("source_file"), file);
    row.insert(QStringLiteral("last_commit"), last);
    return row;
  };
  const QJsonObject newer = commit(kShaA, "2026-01-12T16:40:00+00:00", "Capture sample: two briefs reworded");
  const QJsonObject older = commit(kShaB, "2026-01-05T10:12:00+00:00", "Capture sample: borders redrawn");
  const QJsonObject entity_changes{
      {QStringLiteral("head"), QString::fromLatin1(kShaA)},
      {QStringLiteral("entities"),
       QJsonArray{changed(ids.character, "character", bible, newer), changed(ids.region, "region", world, older),
                  changed(ids.building, "building", world, older),
                  changed(ids.second_character, "character", bible, QJsonValue())}}};
  const auto change = [&](const char* sha, const QJsonObject& from, const QStringList& files,
                          const QJsonArray& entities) {
    return QJsonObject{{QStringLiteral("commit"), QString::fromLatin1(sha)},
                       {QStringLiteral("date"), from.value(QStringLiteral("date"))},
                       {QStringLiteral("author"), from.value(QStringLiteral("author"))},
                       {QStringLiteral("subject"), from.value(QStringLiteral("subject"))},
                       {QStringLiteral("files"), QJsonArray::fromStringList(files)},
                       {QStringLiteral("entities"), entities}};
  };
  const QJsonObject recent{
      {QStringLiteral("since"), QStringLiteral("HEAD~20")},
      {QStringLiteral("head"), QString::fromLatin1(kShaA)},
      {QStringLiteral("changes"),
       QJsonArray{change(kShaA, newer, {bible},
                         {entity(ids.character, "character"), entity(ids.faction, "faction")}),
                  change(kShaB, older, {world, QStringLiteral("docs/moon/CHANGELOG.md")},
                         {entity(ids.building, "building"), entity(ids.region, "region")}),
                  change(kShaC, older, {QStringLiteral("docs/README.md")}, {})}}};

  struct Feed {
    const char* what;
    bool ok;
  };
  const auto sample = [&samples](const char* file) {
    return read(samples + QLatin1Char('/') + QString::fromLatin1(file)).toStdString();
  };
  const Feed feeds[] = {
      {"entity changes", a->load_entity_changes_json(text(entity_changes), &error)},
      {"concordance", a->load_concordance_json(sample("lore_concordance_sample.json"), &error)},
      {"open questions", a->load_open_questions_json(sample("lore_open_questions_sample.json"), &error)},
      {"docs links", a->load_docs_health_json(sample("lore_docs_links_sample.json"), &error)},
      {"recent changes", a->changes_panel()->load_recent_changes_json(text(recent), QString(), &error)},
      {"decisions", a->decisions_panel()->load_decisions_json(sample("lore_decisions_sample.json"), &error)},
      {"timeline", a->timeline_panel()->load_timeline_json(kTimelineReply, &error)},
  };
  for (const Feed& feed : feeds) {
    if (feed.ok) continue;
    *why = QString::fromLatin1(feed.what) + QStringLiteral(": ") + QString::fromStdString(error);
    return false;
  }
  loaded_ = true;
  return true;
}

// Map, drawer on the Inspector, every toggle off: what each picture starts from.
void AtlasPictures::plain() {
  AtlasWidget* a = atlas();
  a->clear_entity_connection();
  a->set_view_mode(AtlasViewMode::Map);
  a->set_drawer_collapsed(false);
  a->set_drawer_tab(DrawerTab::Inspector);
  a->set_undecided_only(false);
  a->set_show_mechanics(false);
  a->set_safe_share(false);
  a->set_search_query(QString());
  a->set_nudge_mode(false);
  a->map_widget()->set_layers_popover_visible(false);
  a->map_widget()->set_changed_since_enabled(false);
  // The inspector's two folding cards as a person first finds them, or every look after the
  // first would inherit what the last one left folded.
  a->completeness_card()->set_expanded(true);
  a->mentions_section()->set_expanded(false);
  a->fit_map();
}

void AtlasPictures::take(const char* name, QWidget* what) {
  shot_(what ? what : &window_, QStringLiteral("atlas-") + QString::fromLatin1(name));
}

// What needs no selection: the views, the drawer's tabs, the header's toggles.
void AtlasPictures::unselected() {
  window_.navigate_to("atlas");
  AtlasWidget* a = atlas();
  plain();
  take("map");
  a->map_widget()->set_layers_popover_visible(true);
  take("map-layers");
  plain();
  a->map_widget()->set_zoom(2.6);
  take("map-local");
  plain();
  a->set_view_mode(AtlasViewMode::Graph);
  take("graph");
  plain();

  const struct {
    const char* name;
    DrawerTab tab;
  } tabs[] = {{"tab-directory", DrawerTab::Directory}, {"tab-gaps", DrawerTab::OpenGaps},
              {"tab-changes", DrawerTab::Changes},     {"tab-decisions", DrawerTab::Decisions},
              {"tab-timeline", DrawerTab::Timeline}};
  for (const auto& tab : tabs) {
    a->set_drawer_tab(tab.tab);
    take(tab.name);
  }
  // The four panels of the gaps tab share one column; each on its own shows all of it.
  a->set_drawer_tab(DrawerTab::OpenGaps);
  take("gaps-open-questions", a->open_questions_panel());
  take("gaps-docs-health", a->docs_health_panel());
  take("gaps-retired-names", a->retired_names_panel());
  a->set_drawer_tab(DrawerTab::Changes);
  a->changes_panel()->set_selected_commit_sha(QString::fromLatin1(kShaA));
  take("tab-changes-selected");
  a->changes_panel()->set_selected_commit_sha(QString());
  plain();

  a->set_drawer_collapsed(true);
  take("drawer-collapsed");
  plain();
  a->set_undecided_only(true);
  take("toggle-undecided");
  plain();
  a->set_show_mechanics(true);
  take("toggle-mechanics");
  plain();
  a->set_safe_share(true);
  take("toggle-safe-share");
  plain();
  a->set_nudge_mode(true);
  take("toggle-nudge");
  plain();
  a->set_drawer_tab(DrawerTab::Directory);
  a->set_search_query(ids_->retired_name);
  take("search-retired-name");
  plain();
}

// One of each kind of selection, the cards that need one, and the dialogs.
void AtlasPictures::selected(QTimer& unblock) {
  window_.navigate_to("atlas");
  AtlasWidget* a = atlas();
  const Ids& ids = *ids_;
  plain();
  a->select_pin(ids.region, true);
  take("select-region");
  a->map_widget()->set_changed_since_enabled(true);
  take("select-region-changed-since");
  plain();
  if (!ids.building.isEmpty()) {
    a->select_building(ids.building_region, ids.building, true);
    take("select-building");
  }
  a->select_faction(ids.faction);
  take("select-faction");
  a->select_character(ids.character, true);
  take("select-character");
  a->completeness_card()->set_expanded(true);
  a->mentions_section()->set_expanded(true);
  a->mentions_section()->expand_all_files();
  take("select-character-cards");
  a->completeness_card()->set_expanded(false);
  a->mentions_section()->set_expanded(false);
  take("select-character-relationships");
  a->set_safe_share(true);
  take("select-character-safe-share");
  plain();

  a->connect_entities(ids.character, ids.second_character, false);
  take("graph-path");
  plain();
#ifdef RP_ATLAS_HAS_SCENE_VIEW
  a->select_pin(ids.region, true);
  if (a->enter_street_view_for_selection()) {
    take("scene");
    a->exit_placeholder_scene();
  }
  plain();
#endif

  // Dialogs that are not modal can be taken where they stand. The source dialog shows a file
  // of the project, and the capture's project is empty: it is given a made-up one.
  const QFileInfo source(QDir(project_), ids.source_file);
  QFile made_up(source.absoluteFilePath());
  if (QDir().mkpath(source.absolutePath()) && made_up.open(QIODevice::WriteOnly | QIODevice::Text)) {
    for (int line = 1; line <= 12; ++line) {
      made_up.write(QByteArray("capture sample, line ") + QByteArray::number(line) + '\n');
    }
    made_up.close();
  }
  if (a->open_source_location(ids.source_file, QString(), 3, true) && a->active_source_dialog()) {
    take("dialog-source", a->active_source_dialog());
    a->active_source_dialog()->close();
  } else {
    missing_ << QStringLiteral("dialog-source");
  }
  if (auto* diff = a->open_commit_diff_preview(QString::fromLatin1(kShaA), QStringLiteral("2026-01-12"),
                                               QStringLiteral("Capture"), QStringLiteral("Capture sample"), false)) {
    std::string error;
    const QString sample = QStringLiteral(RP_CAPTURE_ATLAS_SAMPLES "/lore_commit_diff_sample.json");
    diff->load_diff_json(read(sample).toStdString(), &error);
    diff->expand_all_files();
    take("dialog-commit-diff", diff);
    diff->close();
  } else {
    missing_ << QStringLiteral("dialog-commit-diff");
  }

  // A modal one blocks in its opener. A timer takes its picture from inside and closes it;
  // the capture's own timer, which closes dialogs nobody asked for, is held meanwhile.
  const auto modal = [&](const char* name, const std::function<void()>& open) {
    unblock.stop();
    bool taken = false;
    QTimer::singleShot(0, &window_, [&] {
      if (QWidget* dialog = QApplication::activeModalWidget()) {
        take(name, dialog);
        taken = true;
        dialog->close();
      }
    });
    open();
    QApplication::processEvents();
    unblock.start();
    if (!taken) missing_ << QString::fromLatin1(name);
  };
  a->save_current_view(QStringLiteral("Capture view one"));
  a->save_current_view(QStringLiteral("Capture view two"));
  modal("dialog-saved-views", [a] { a->open_saved_views_dialog(false); });
  a->clear_saved_views();
  modal("dialog-connect", [a] { a->open_connect_entities_dialog(); });
  modal("dialog-export-poster", [a] { a->open_poster_export_dialog(); });
  a->select_character(ids.character, false);
  modal("dialog-export-character-sheet", [a] { a->open_character_sheet_export_dialog(); });
  modal("dialog-export-cast", [a] { a->open_cast_export_dialog(); });

#ifdef RP_ATLAS_HAS_GRAPH_3D
  a->open_3d_graph_window();
  if (QWidget* graph = a->graph_3d_window()) {
    take("window-graph-3d", graph);
    a->close_3d_graph_window();
  }
#endif
#ifdef RP_ATLAS_HAS_BUILDING_VIEWER
  if (!ids.building.isEmpty()) {
    a->open_building_viewer(ids.building_region, ids.building);
    if (QWidget* viewer = a->building_viewer_window()) {
      take("window-building-viewer", viewer);
      a->close_building_viewer();
    }
  }
#endif
  plain();
}

}  // namespace rp::dashboard::capture
