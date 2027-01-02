// Offscreen GUI smoke test for the Lore Atlas 3D relationship graph pop-out (#274, lane U2).
// Verifies:
//   1. Roadmap Rule 9: Opening AtlasWidget does NOT construct or open the 3D window.
//   2. Opening AtlasGraph3DWindow loads the §7 index cleanly on demand.
//   3. 2-way sync: Atlas -> 3D selection, 3D -> Atlas selection, GDD toggle (Rule 4),
//      Undecided filter, Safe Share toggle (Rule 7), search query, and Jump on Map.
//   4. Closing the 3D pop-out releases cleanly while Atlas keeps working normally.

#include <QApplication>
#include <QBuffer>
#include <QCoreApplication>
#include <QEventLoop>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkReply>
#include <QPushButton>

#include <clocale>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "support/isolated_settings.hpp"
#include "screens/atlas/graph3d/atlas_graph_3d_window.hpp"
#include "screens/atlas/map/atlas_map_widget.hpp"
#include "screens/atlas/shell/atlas_screen.hpp"
#include "screens/ca_tasks/fake_control.hpp"

namespace {

int g_failures = 0;

void check(bool cond, const char* expr, int line) {
  if (!cond) {
    std::cerr << "FAIL line " << line << ": " << expr << "\n";
    ++g_failures;
  }
}

#define EXPECT(expr) check((expr), #expr, __LINE__)

std::filesystem::path find_repo_root() {
  std::filesystem::path cur = std::filesystem::current_path();
  for (int i = 0; i < 8; ++i) {
    if (std::filesystem::exists(cur / "control/test/fixtures/lore_index_v0.json")) return cur;
    if (!cur.has_parent_path() || cur.parent_path() == cur) break;
    cur = cur.parent_path();
  }
  return {};
}

std::string read_file(const std::filesystem::path& p) {
  std::ifstream in(p);
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");

  const auto root = find_repo_root();
  EXPECT(!root.empty());
  const std::string json = read_file(root / "control/test/fixtures/lore_index_v0.json");
  EXPECT(!json.empty());

  rp::dashboard::atlas_shell::AtlasWidget atlas;
  atlas.set_repo_root(root);
  std::string err;
  EXPECT(atlas.load_index_json(json, &err));
  atlas.resize(1200, 760);
  atlas.show();
  QCoreApplication::processEvents();

  // Rule 9: Atlas MUST open without instantiating Qt Quick 3D or the pop-out window.
  EXPECT(!atlas.is_3d_graph_open());
  EXPECT(atlas.graph_3d_window() == nullptr);
  EXPECT(!atlas.show_mechanics());
  EXPECT(!atlas.safe_share());

  // Open 3D pop-out strictly on demand, honoring the shell's existing motion setting.
  atlas.set_animations_enabled(false);
  atlas.open_3d_graph_window();
  QCoreApplication::processEvents();
  auto* win3d = atlas.graph_3d_window();
  EXPECT(win3d != nullptr);
  EXPECT(atlas.is_3d_graph_open());
  if (!win3d) return 1;

  EXPECT(win3d->layout().nodes.size() >= 18);
  EXPECT(win3d->layout().edges.size() >= 25);
  EXPECT(!win3d->show_mechanics());  // Rule 4 default OFF
  EXPECT(!win3d->safe_share());
  EXPECT(win3d->reduced_motion());
  atlas.set_animations_enabled(true);
  EXPECT(!win3d->reduced_motion());
  win3d->set_auto_orbit(true);
  EXPECT(win3d->auto_orbit());
  atlas.set_animations_enabled(false);
  EXPECT(win3d->reduced_motion() && !win3d->auto_orbit());
  atlas.set_animations_enabled(true);
  win3d->set_reduced_motion(true);
  EXPECT(!atlas.animations_enabled());
  win3d->set_reduced_motion(false);
  EXPECT(atlas.animations_enabled());

  // Sync Atlas -> 3D: selecting Thalassa isolates her 1-hop neighborhood (18% dimming).
  EXPECT(atlas.select_character(QStringLiteral("thalassa"), false));
  QCoreApplication::processEvents();
  EXPECT(win3d->selected_id() == QStringLiteral("thalassa"));
  EXPECT(win3d->view_state().incident_edge_count >= 4);
  EXPECT(win3d->view_state().background_edge_opacity < 0.20);

  using rp::dashboard::atlas_graph_3d::Graph3DController;
  auto* controller = win3d->findChild<Graph3DController*>();
  auto* badge = win3d->findChild<QLabel*>(QStringLiteral("atlasGraph3DSelectionPortrait"));
  EXPECT(controller && badge && atlas.map_widget());
  if (!controller || !badge || !atlas.map_widget()) return 1;
  EXPECT(atlas.map_widget()->selected_pin() == QStringLiteral("iron_conservatory"));
  EXPECT(!badge->pixmap().isNull());

  // Manual orbit, pan and zoom all stop camera drift and uncheck the control.
  QPushButton* orbit = nullptr;
  for (auto* button : win3d->findChildren<QPushButton*>()) {
    if (button->text() == QStringLiteral("Auto-Orbit")) orbit = button;
  }
  for (int gesture = 0; gesture < 3; ++gesture) {
    win3d->set_auto_orbit(true);
    EXPECT(orbit && orbit->isChecked());
    if (gesture == 0) controller->orbitBy(5, 0);
    if (gesture == 1) controller->panBy(3, 5, 500);
    if (gesture == 2) controller->zoomBy(0.9);
    EXPECT(!controller->auto_orbit() && !win3d->auto_orbit());
    EXPECT(orbit && !orbit->isChecked());
  }

  // Empty-space pick cancels a pending fly-to and clears the whole selection, even on hover.
  controller->hoverFromPick(QStringLiteral("node:thalassa"));
  const double distance = win3d->camera().distance;
  win3d->focus_selected();
  controller->selectFromPick({});
  atlas.set_animations_enabled(false);
  EXPECT(std::abs(win3d->camera().distance - distance) < 1e-6);
  EXPECT(win3d->selected_id().isEmpty() && win3d->view_state().focus_node_index < 0);
  EXPECT(badge->pixmap().isNull());
  EXPECT(atlas.selection_kind() == rp::dashboard::atlas_shell::SelectionKind::None);
  EXPECT(atlas.selected_id().isEmpty() && atlas.map_widget()->selected_pin().isEmpty());
  atlas.set_animations_enabled(true);

  // Both empty and node picks interrupt a preset flight, even with no prior selection.
  const double pitch = win3d->camera().pitch_deg;
  for (const QString& target : {QString(), QStringLiteral("node:thalassa")}) {
    win3d->apply_camera_preset(rp::dashboard::atlas_graph_3d::CameraPreset::Top);
    EXPECT(win3d->active_view_preset() >= 0);
    controller->selectFromPick(target);
    EXPECT(win3d->active_view_preset() < 0);
    win3d->set_reduced_motion(true);
    EXPECT(std::abs(win3d->camera().pitch_deg - pitch) < 1e-6);
    win3d->set_reduced_motion(false);
  }
  EXPECT(atlas.selected_id() == QStringLiteral("thalassa"));

  win3d->set_auto_orbit(true);
  controller->selectFromPick(QStringLiteral("node:rose"));
  EXPECT(!win3d->auto_orbit() && orbit && !orbit->isChecked());
  win3d->set_auto_orbit(true);
  controller->focusFromPick(QStringLiteral("node:thalassa"));
  EXPECT(!win3d->auto_orbit() && orbit && !orbit->isChecked());
  win3d->fit_camera();
  EXPECT(win3d->active_view_preset() >= 0);

  // No scene published during index replacement should contain an old portrait.
  QImage portrait(32, 32, QImage::Format_RGB32);
  portrait.fill(Qt::magenta);
  const auto badge_color = [badge] {
    const QImage img = badge->pixmap().toImage();
    return img.isNull() ? QColor() : img.pixelColor(img.width() / 2, img.height() / 2);
  };
  controller->set_portrait_image("thalassa", portrait, false);
  EXPECT(badge_color() == Qt::magenta);
  const auto watch_reload = QObject::connect(controller, &Graph3DController::scene_changed, [&] {
    EXPECT(badge_color() != Qt::magenta);
  });
  win3d->set_index(atlas.index());
  QObject::disconnect(watch_reload);
  EXPECT(win3d->active_view_preset() < 0);
  EXPECT(badge_color() != Qt::magenta);

  // Sync filters Atlas -> 3D.
  controller->set_portrait_image("thalassa", portrait, false);
  atlas.set_show_mechanics(true);
  atlas.set_undecided_only(true);
  atlas.set_safe_share(true);
  QCoreApplication::processEvents();
  EXPECT(win3d->show_mechanics());
  EXPECT(win3d->undecided_only());
  EXPECT(win3d->safe_share());
  EXPECT(!badge->pixmap().isNull() && badge_color() != Qt::magenta);

  // Sync 3D -> Atlas: toggle back + emit entity selection + Jump on Map.
  win3d->set_filters({}, false, false);
  emit win3d->show_mechanics_toggled(false);
  emit win3d->undecided_only_toggled(false);
  emit win3d->safe_share_toggled(false);
  QCoreApplication::processEvents();
  EXPECT(!atlas.show_mechanics());
  EXPECT(!atlas.undecided_only());
  EXPECT(!atlas.safe_share());

  auto* search = win3d->findChild<QLineEdit*>(QStringLiteral("atlasGraph3DSearch"));
  auto* jump = win3d->findChild<QPushButton*>(QStringLiteral("atlasGraph3DJump"));
  EXPECT(search && jump);
  if (!search || !jump) return 1;
  atlas.set_search_query(QStringLiteral("rose"));
  EXPECT(search->text() == QStringLiteral("rose"));
  search->selectAll();
  search->insert(QStringLiteral("thalassa"));
  EXPECT(atlas.search_query() == QStringLiteral("thalassa"));
  search->clear();
  EXPECT(atlas.search_query().isEmpty() && win3d->search_query().isEmpty());

  emit win3d->entity_selected(QStringLiteral("charlotte"));
  QCoreApplication::processEvents();
  EXPECT(atlas.selected_id() == QStringLiteral("charlotte"));

  atlas.set_view_mode(rp::dashboard::atlas_shell::AtlasViewMode::Graph);
  QCoreApplication::processEvents();
  EXPECT(!jump->isEnabled());  // The fixture gives this character no map link.
  emit win3d->jump_on_map_requested(QStringLiteral("charlotte"));
  EXPECT(atlas.view_mode() == rp::dashboard::atlas_shell::AtlasViewMode::Graph);
  controller->selectFromPick(QStringLiteral("node:thalassa"));
  EXPECT(jump->isEnabled());
  jump->click();
  QCoreApplication::processEvents();
  EXPECT(atlas.view_mode() == rp::dashboard::atlas_shell::AtlasViewMode::Map);
  EXPECT(atlas.map_widget()->selected_pin() == QStringLiteral("iron_conservatory"));

  // Reduced motion disables auto-orbit and snaps camera instantly.
  win3d->set_auto_orbit(true);
  EXPECT(win3d->auto_orbit());
  win3d->set_reduced_motion(true);
  EXPECT(win3d->reduced_motion());
  EXPECT(!win3d->auto_orbit());
  win3d->apply_camera_preset(rp::dashboard::atlas_graph_3d::CameraPreset::Front);
  EXPECT(win3d->active_view_preset() ==
         static_cast<int>(rp::dashboard::atlas_graph_3d::CameraPreset::Front));
  EXPECT(std::abs(win3d->camera().yaw_deg) < 1e-6);
  EXPECT(std::abs(win3d->camera().pitch_deg - 8.0) < 1e-6);
  win3d->fit_camera();
  EXPECT(win3d->active_view_preset() ==
         static_cast<int>(rp::dashboard::atlas_graph_3d::CameraPreset::Fit));
  EXPECT(std::abs(win3d->camera().yaw_deg + 18.0) < 1e-6);
  EXPECT(win3d->camera().distance > win3d->layout().outer_ring_radius);
  EXPECT(win3d->labels_visible());
  win3d->set_labels_visible(false);
  EXPECT(!win3d->labels_visible());
  win3d->set_labels_visible(true);
  win3d->focus_selected();
  win3d->reset_camera();
  EXPECT(win3d->active_view_preset() < 0);
  QCoreApplication::processEvents();

  // Deliver a valid portrait after the Atlas has destroyed the pop-out.
  {
    auto one_portrait = atlas.index();
    for (auto& ch : one_portrait.characters) ch.portrait.available = ch.id == "thalassa";
    win3d->set_safe_share(true);
    win3d->set_index(one_portrait);
    rp::dashboard::test::FakeControl server;
    EXPECT(server.port() != 0);
    QBuffer png;
    EXPECT(png.open(QIODevice::WriteOnly));
    EXPECT(portrait.save(&png, "PNG"));
    const QByteArray path = "/lore/portrait/thalassa?size=thumb&safe=1";
    server.reply("GET " + path, 200, png.data());
    auto* api = server.make_client(&server);
    auto* manager = api->findChild<QNetworkAccessManager*>();
    EXPECT(manager);
    if (!manager) return 1;
    QEventLoop loop;
    bool delivered = false;
    QObject::connect(manager, &QNetworkAccessManager::finished, &loop, [&](QNetworkReply* reply) {
      delivered = !atlas.is_3d_graph_open() && reply->error() == QNetworkReply::NoError;
      loop.quit();
    });
    win3d->set_api_client(api);
    atlas.close_3d_graph_window();
    QTimer::singleShot(5000, &loop, &QEventLoop::quit);
    loop.exec();
    EXPECT(delivered && server.count("GET", path) == 1);
  }
  QCoreApplication::processEvents();
  EXPECT(!atlas.is_3d_graph_open());
  EXPECT(atlas.select_character(QStringLiteral("scarlett"), false));
  QCoreApplication::processEvents();

  // A fresh window says what is missing, then a preset still frames an empty layout.
  {
    rp::dashboard::atlas_graph_3d::AtlasGraph3DWindow bare;
    bare.resize(900, 620);
    bare.show();
    QCoreApplication::processEvents();
    EXPECT(bare.selection_summary_text().contains(QStringLiteral("Waiting")));
    const QString waiting = bare.empty_state_text();
    EXPECT(waiting.contains(QStringLiteral("lore index")) ||
           waiting.contains(QStringLiteral("Quick 3D")));

    rp::dashboard::atlas_shell::AtlasIndex blank;
    bare.set_index(blank);
    QCoreApplication::processEvents();
    EXPECT(bare.selection_summary_text().contains(QStringLiteral("Index loaded")));
    if (bare.quick_ready()) {
      EXPECT(bare.empty_state_text().contains(QStringLiteral("no §7")));
    } else {
      EXPECT(bare.empty_state_text().contains(QStringLiteral("Quick 3D")) ||
             bare.empty_state_text().contains(QStringLiteral("no §7")));
    }
    bare.set_reduced_motion(true);
    bare.apply_camera_preset(rp::dashboard::atlas_graph_3d::CameraPreset::Top);
    EXPECT(bare.camera().pitch_deg > 65.0);
    bare.apply_camera_preset(rp::dashboard::atlas_graph_3d::CameraPreset::ThreeQuarter);
    EXPECT(bare.camera().yaw_deg < -30.0);
  }

  if (g_failures > 0) {
    std::cerr << "atlas_graph_3d_gui_smoke FAILED (" << g_failures << " checks)\n";
    return 1;
  }
  std::cout << "atlas_graph_3d_gui_smoke PASSED\n";
  return 0;
}
