# Lore Atlas screen family. The order below matters: the map, tiles, shell and graph
# folders link what earlier ones define, and the optional views are wired into the shell
# at the end. Demos and GUI tests that build a screen link screen_common_qt to isolate
# LayoutStore (test/support/isolated_settings.hpp).

# The shipped game data the Atlas reads (game/data/world_map) lives in the host Rogue Play
# repository. Find it: -DRP_ATLAS_REPO_ROOT, $ROGUE_PLAY_HOST_ROOT, then the dashboard's
# parent directories (1 up when dashboard/ is the repository's, 2 and 3 when this repository
# is a submodule). Without it the tests that need that data skip (exit 77) with a message.
set(RP_ATLAS_REPO_ROOT "" CACHE PATH "Rogue Play checkout holding game/data (Atlas tests read the shipped world map)")
set(atlas_repo_dir "${RP_ATLAS_REPO_ROOT}")
if(NOT atlas_repo_dir)
  set(_atlas_candidates)
  if(DEFINED ENV{ROGUE_PLAY_HOST_ROOT} AND NOT "$ENV{ROGUE_PLAY_HOST_ROOT}" STREQUAL "")
    list(APPEND _atlas_candidates "$ENV{ROGUE_PLAY_HOST_ROOT}")
  endif()
  list(APPEND _atlas_candidates "${PROJECT_SOURCE_DIR}/.." "${PROJECT_SOURCE_DIR}/../.."
       "${PROJECT_SOURCE_DIR}/../../..")
  foreach(_c IN LISTS _atlas_candidates)
    if(EXISTS "${_c}/game/data/world_map/world_map.json")
      get_filename_component(atlas_repo_dir "${_c}" ABSOLUTE)
      break()
    endif()
  endforeach()
  if(NOT atlas_repo_dir)
    get_filename_component(atlas_repo_dir "${PROJECT_SOURCE_DIR}/.." ABSOLUTE)
    message(STATUS "Atlas: host game/data/world_map not found; its data tests will skip")
  endif()
endif()
set(atlas_repo_define RP_ATLAS_REPO_ROOT="${atlas_repo_dir}")

# ---- scene -------------------------------------------------------------------
# Maps-style continuous zoom into a street scene with placed Atlas buildings. GLB
# discovery and the mesh reader live in the buildings core, and the host checkout lookup in
# the shell core, both defined further down; CMake resolves the names at generate time.
add_screen(atlas_scene DIR scene
  CORE scene_nav_model.cpp scene_nav_model_camera.cpp scene_nav_model.hpp
    scene_placement.cpp scene_placement_framing.cpp scene_placement_surroundings.cpp
    scene_placement.hpp scene_lod.cpp scene_lod.hpp
    scene_models.cpp scene_models.hpp scene_plots.cpp scene_plots.hpp
  CORE_LINK atlas_buildings_core
  QT scene_viewport.cpp scene_viewport_hud.cpp scene_viewport_input.cpp scene_viewport_layout.cpp
    scene_viewport_overlays.cpp scene_viewport_paint.cpp scene_viewport.hpp
  QT_LINK atlas_scene_core atlas_shell_core Qt6::Widgets)

add_screen_test(NAME atlas_scene_core_tests DIR scene SOURCES atlas_scene_core_test.cpp
  LINK atlas_scene_core DEFINES ${atlas_repo_define} SKIP_RETURN_CODE 77)
# The world_map sites with the models on disk now (staged override, repo, data dir), through
# the same resolver the viewport uses. Exits 77 (skipped) when no model folder exists.
add_screen_test(NAME atlas_scene_live_models_tests DIR scene SOURCES atlas_scene_live_models_test.cpp
  LINK atlas_scene_core
  DEFINES RP_SCENE_TEST_SOURCE_DIR="${DASHBOARD_TEST_ROOT}/screens/atlas/scene" ${atlas_repo_define}
  SKIP_RETURN_CODE 77)
add_screen_test(NAME atlas_scene_plots_core_tests DIR scene SOURCES atlas_scene_plots_core_test.cpp
  LINK atlas_scene_core DEFINES ${atlas_repo_define})
add_screen_test(NAME atlas_scene_gui_smoke_test DIR scene SOURCES atlas_scene_gui_smoke_test.cpp
  LINK atlas_scene_qt screen_common_qt DEFINES ${atlas_repo_define} GUI)

# ---- map ---------------------------------------------------------------------
# `atlas_core`: SHA-256 + PNG IHDR plate guard, /lore/index & world_map.json parser (zero
# markdown parsing), portrait metadata & Safe Share state math, region art
# opacity/desat/zoom-fade rules, UV/plate/screen view math, confidence styling, zoom-band +
# pip-aware priority AABB declutter + causeway clustering, animation interpolation.
# `atlas_map_qt`: the CPU QPainter widget.
add_screen(atlas DIR map
  CORE atlas_change_highlight.cpp atlas_change_highlight.hpp
    atlas_model.cpp atlas_model_layout.cpp atlas_model_parse.cpp atlas_model_view.cpp atlas_model.hpp)
add_screen(atlas_map DIR map
  QT atlas_map_widget.cpp atlas_map_widget_assets.cpp atlas_map_widget_camera.cpp
    atlas_map_widget_export.cpp atlas_map_widget_export_layers.cpp
    atlas_map_widget_input.cpp atlas_map_widget_paint.cpp
    atlas_map_widget_paint_hover.cpp atlas_map_widget_paint_pins.cpp atlas_map_widget_state.cpp
    atlas_map_widget.hpp
  QT_LINK atlas_core Qt6::Widgets atlas_scene_core screen_common_qt
  API)
if(TARGET atlas_map_qt)
  target_compile_definitions(atlas_map_qt
    PUBLIC RP_ATLAS_MAP_HAS_API_CLIENT=1
    PRIVATE ${atlas_repo_define})
endif()

add_screen_test(NAME atlas_core_tests DIR map SOURCES atlas_core_test.cpp
  LINK atlas_core DEFINES ${atlas_repo_define} SKIP_RETURN_CODE 77)
add_screen_test(NAME atlas_change_highlight_core_tests DIR map SOURCES atlas_change_highlight_core_test.cpp
  LINK atlas_core)
# The data colours (common/atlas_data_colors.hpp): header-only, read by every part below.
add_screen_test(NAME atlas_data_colors_core_tests DIR common SOURCES atlas_data_colors_core_test.cpp
  LINK atlas_core)
if(BUILD_TESTING)
  # #298: Qt-free perf benchmark (100/1k/10k synthetic pins + buildings + hit testing +
  # parser, optional live index via --index-file, optional 1k-pin worst-zoom layout budget
  # via --budget-1k-layout-ms). Built but NOT a ctest test — `just ci dashboard` runs it
  # with the budget from docs/planning/atlas/perf-baseline.md.
  add_screen_program(atlas_perf_bench DIR map SOURCES atlas_perf_bench.cpp
    LINK atlas_core DEFINES ${atlas_repo_define})
endif()
if(TARGET atlas_map_qt)
  add_screen_demo(atlas_map_demo DIR map
    LINK atlas_map_qt screen_common_qt DEFINES ${atlas_repo_define})
endif()
add_screen_test(NAME atlas_map_gui_smoke DIR map SOURCES atlas_map_gui_smoke_test.cpp
  LINK atlas_map_qt screen_common_qt DEFINES ${atlas_repo_define} GUI SKIP_RETURN_CODE 77)

# ---- tiles -------------------------------------------------------------------
# Multi-scale plate pyramid and the pin-nudge workbench. Core: pyramid math, world_map.json
# patcher + diff. Qt: the pyramid painter and the workbench panel the shell hosts.
add_screen(atlas_tiles DIR tiles
  CORE atlas_poster_model.cpp atlas_poster_model.hpp atlas_tiles_model.cpp atlas_tiles_model.hpp
  CORE_LINK atlas_core
  QT atlas_poster_export.cpp atlas_poster_export_dialog.cpp atlas_poster_export.hpp
    atlas_tiles_widget.cpp atlas_tiles_widget_pyramid.cpp atlas_tiles_widget.hpp
  QT_LINK atlas_tiles_core atlas_map_qt Qt6::Widgets)

add_screen_test(NAME atlas_tiles_core_tests DIR tiles SOURCES atlas_tiles_core_test.cpp
  LINK atlas_tiles_core DEFINES ${atlas_repo_define} SKIP_RETURN_CODE 77)
add_screen_test(NAME atlas_poster_core_tests DIR tiles SOURCES atlas_poster_core_test.cpp
  LINK atlas_tiles_core DEFINES ${atlas_repo_define})
add_screen_test(NAME atlas_tiles_gui_smoke DIR tiles SOURCES atlas_tiles_gui_smoke_test.cpp
  LINK atlas_tiles_qt screen_common_qt DEFINES ${atlas_repo_define} GUI SKIP_RETURN_CODE 77)
add_screen_test(NAME atlas_poster_gui_smoke DIR tiles SOURCES atlas_poster_gui_smoke_test.cpp
  LINK atlas_tiles_qt screen_common_qt DEFINES ${atlas_repo_define} GUI SKIP_RETURN_CODE 77)

# ---- shell -------------------------------------------------------------------
# Core: /lore/index model + deep-link/source logic. Qt: the AtlasScreen widget that hosts
# the map canvas and, wired in below, the relationship graphs and other views.
add_screen(atlas_shell DIR shell
  CORE atlas_cast_export_model.cpp atlas_cast_export_model.hpp
    atlas_changes_model.cpp atlas_changes_model.hpp
    atlas_changes_model_format.cpp
    atlas_char_sheet_model.cpp atlas_char_sheet_model.hpp
    atlas_commit_diff_model.cpp atlas_commit_diff_model.hpp
    atlas_completeness_model.cpp atlas_completeness_model.hpp
    atlas_completeness_model_ranking.cpp
    atlas_concordance_model.cpp atlas_concordance_model.hpp
    atlas_decisions_model.cpp atlas_decisions_model.hpp
    atlas_docs_health_model.cpp atlas_docs_health_model.hpp
    atlas_index_model.cpp atlas_index_model.hpp
    atlas_index_model_display.cpp atlas_index_model_queries.cpp
    atlas_open_questions_model.cpp atlas_open_questions_model.hpp
    atlas_retired_names_model.cpp atlas_retired_names_model.hpp
    atlas_timeline_model.cpp atlas_timeline_model.hpp
    atlas_saved_views.cpp atlas_saved_views.hpp
  CORE_LINK dashboard_core
  QT atlas_cast_export.cpp atlas_cast_export.hpp
    atlas_cast_export_dialog.cpp atlas_cast_export_render.cpp
    atlas_char_sheet_export.cpp atlas_char_sheet_export.hpp
    atlas_char_sheet_export_render.cpp
    atlas_completeness_card.cpp atlas_completeness_card.hpp
    atlas_connection_panel.cpp atlas_connection_panel.hpp
    atlas_connection_panel_render.cpp
    atlas_saved_views_panel.cpp atlas_saved_views_panel.hpp
    atlas_changes_panel.cpp atlas_changes_panel.hpp
    atlas_changes_panel_cards.cpp atlas_changes_panel_filters.cpp
    atlas_commit_diff_dialog.cpp atlas_commit_diff_dialog.hpp
    atlas_commit_diff_dialog_files.cpp
    atlas_decisions_panel.cpp atlas_decisions_panel.hpp
    atlas_decisions_panel_cards.cpp
    atlas_docs_health_panel.cpp atlas_docs_health_panel.hpp
    atlas_mentions_section.cpp atlas_mentions_section.hpp
    atlas_open_questions_panel.cpp atlas_open_questions_panel.hpp
    atlas_retired_names_panel.cpp atlas_retired_names_panel.hpp
    atlas_screen.cpp atlas_screen.hpp
    atlas_screen_detail.hpp
    atlas_screen_build.cpp atlas_screen_build_header.cpp
    atlas_screen_build_inspector.cpp atlas_screen_build_tabs.cpp
    atlas_screen_commands.cpp atlas_screen_feeds.cpp atlas_screen_index.cpp
    atlas_screen_inspector.cpp atlas_screen_inspector_character.cpp atlas_screen_lists.cpp
    atlas_screen_navigation.cpp atlas_screen_saved_views.cpp atlas_screen_sources.cpp
    atlas_screen_tools.cpp
    atlas_timeline_panel.cpp atlas_timeline_panel.hpp
    register.cpp register.hpp
  QT_LINK atlas_shell_core dashboard_api screen_common_qt Qt6::Widgets atlas_map_qt atlas_tiles_qt)

set(shell_fixtures "${DASHBOARD_TEST_ROOT}/screens/atlas/shell/fixtures")

add_screen_test(NAME atlas_shell_core_tests DIR shell SOURCES atlas_shell_core_test.cpp
  LINK atlas_shell_core)
add_screen_test(NAME atlas_saved_views_core_tests DIR shell SOURCES atlas_saved_views_core_test.cpp
  LINK atlas_shell_core)
add_screen_test(NAME atlas_changes_core_tests DIR shell SOURCES atlas_changes_core_test.cpp
  LINK atlas_shell_core)
add_screen_test(NAME atlas_commit_diff_core_tests DIR shell SOURCES atlas_commit_diff_core_test.cpp
  LINK atlas_shell_core
  DEFINES RP_ATLAS_COMMIT_DIFF_FIXTURE="${shell_fixtures}/lore_commit_diff_sample.json")
add_screen_test(NAME atlas_decisions_core_tests DIR shell SOURCES atlas_decisions_core_test.cpp
  LINK atlas_shell_core
  DEFINES RP_ATLAS_DECISIONS_FIXTURE="${shell_fixtures}/lore_decisions_sample.json")
add_screen_test(NAME atlas_timeline_core_tests DIR shell SOURCES atlas_timeline_core_test.cpp
  LINK atlas_shell_core)
add_screen_test(NAME atlas_timeline_gui_tests DIR shell SOURCES atlas_timeline_gui_test.cpp
  LINK atlas_shell_qt GUI)
add_screen_test(NAME atlas_today_gui_tests DIR shell SOURCES atlas_today_gui_test.cpp
  LINK atlas_shell_qt GUI
  DEFINES RP_ATLAS_LORE_INDEX_FIXTURE="${PROJECT_SOURCE_DIR}/../control/test/fixtures/lore_index_v0.json"
    RP_ATLAS_OPEN_QUESTIONS_FIXTURE="${shell_fixtures}/lore_open_questions_sample.json")
# The parts of the Atlas that are on the theme take their colours from it.
add_screen_test(NAME atlas_theme_gui_tests DIR shell SOURCES atlas_theme_gui_test.cpp
  LINK atlas_shell_qt GUI)
add_screen_test(NAME atlas_concordance_core_tests DIR shell SOURCES atlas_concordance_core_test.cpp
  LINK atlas_shell_core
  DEFINES RP_ATLAS_CONCORDANCE_FIXTURE="${shell_fixtures}/lore_concordance_sample.json")
add_screen_test(NAME atlas_open_questions_core_tests DIR shell SOURCES atlas_open_questions_core_test.cpp
  LINK atlas_shell_core)
add_screen_test(NAME atlas_docs_health_core_tests DIR shell SOURCES atlas_docs_health_core_test.cpp
  LINK atlas_shell_core
  DEFINES RP_ATLAS_DOCS_LINKS_FIXTURE="${shell_fixtures}/lore_docs_links_sample.json"
    RP_ATLAS_CONCORDANCE_FIXTURE="${shell_fixtures}/lore_concordance_sample.json")
add_screen_test(NAME atlas_char_sheet_core_tests DIR shell SOURCES atlas_char_sheet_core_test.cpp
  LINK atlas_shell_core)
add_screen_test(NAME atlas_cast_export_core_tests DIR shell SOURCES atlas_cast_export_core_test.cpp
  LINK atlas_shell_core)
add_screen_test(NAME atlas_completeness_core_tests DIR shell SOURCES atlas_completeness_core_test.cpp
  LINK atlas_shell_core)
add_screen_test(NAME atlas_retired_names_core_tests DIR shell SOURCES atlas_retired_names_core_test.cpp
  LINK atlas_shell_core
  DEFINES
    RP_ATLAS_LORE_INDEX_FIXTURE="${PROJECT_SOURCE_DIR}/../control/test/fixtures/lore_index_v0.json"
    RP_ATLAS_CONCORDANCE_RETIRED_FIXTURE="${shell_fixtures}/lore_concordance_retired_sample.json")

if(TARGET atlas_shell_qt)
  # The confidence helpers of the shell, the map and the building viewer against the table.
  add_screen_test(NAME atlas_confidence_look_gui_tests DIR common SOURCES atlas_confidence_look_gui_test.cpp
    LINK atlas_shell_qt atlas_map_qt screen_common_qt GUI)
  # Real-window verification & screenshot harness (Wayland / X11).
  add_screen_demo(atlas_shell_demo DIR shell LINK atlas_shell_qt)
endif()
add_screen_test(NAME atlas_shell_gui_smoke DIR shell SOURCES atlas_shell_gui_smoke_test.cpp
  LINK atlas_shell_qt DEFINES ${atlas_repo_define} GUI)
add_screen_test(NAME atlas_char_sheet_gui_smoke DIR shell SOURCES atlas_char_sheet_gui_smoke_test.cpp
  LINK atlas_shell_qt GUI)
add_screen_test(NAME atlas_cast_export_gui_smoke DIR shell SOURCES atlas_cast_export_gui_smoke_test.cpp
  LINK atlas_shell_qt GUI)

# ---- graph -------------------------------------------------------------------
# Relationship graph: Qt-free layout/filter core and the QPainter widget. Consumes
# /lore/index JSON via atlas_shell_core — zero markdown parsing in C++.
add_screen(atlas_graph DIR graph
  CORE atlas_graph_model.cpp atlas_graph_model.hpp atlas_graph_path.cpp atlas_graph_path.hpp
  CORE_LINK atlas_shell_core
  QT atlas_graph_widget.cpp atlas_graph_widget_paint.cpp atlas_graph_widget.hpp
  QT_LINK atlas_graph_core Qt6::Widgets)

add_screen_test(NAME atlas_graph_core_tests DIR graph SOURCES atlas_graph_core_test.cpp
  LINK atlas_graph_core)
add_screen_test(NAME atlas_graph_path_core_tests DIR graph SOURCES atlas_graph_path_core_test.cpp
  LINK atlas_graph_core)
if(TARGET atlas_graph_qt)
  add_screen_demo(atlas_graph_demo DIR graph LINK atlas_graph_qt screen_common_qt)
endif()
add_screen_test(NAME atlas_graph_gui_smoke DIR graph SOURCES atlas_graph_gui_smoke_test.cpp
  LINK atlas_graph_qt screen_common_qt GUI)

# ---- graph3d -----------------------------------------------------------------
# 3D relationship graph pop-out window. Core: radial 3D layout, Bezier arc math, 1-hop
# dimming, orbit camera math and the portrait URL builder. Qt: AtlasGraph3DWindow, built
# when Qt Quick 3D is available. Strictly lazy on demand (Roadmap Rule 9): opening the
# Atlas screen never initializes Qt Quick 3D.
add_screen(atlas_graph_3d DIR graph3d
  CORE atlas_graph_3d_model.cpp atlas_graph_3d_model_camera.cpp atlas_graph_3d_model.hpp
  CORE_LINK atlas_graph_core atlas_shell_core)

add_screen_test(NAME atlas_graph_3d_core_tests DIR graph3d SOURCES atlas_graph_3d_core_test.cpp
  LINK atlas_graph_3d_core)
if(RP_DASHBOARD_HAS_QT_QUICK3D)
  add_screen(atlas_graph_3d DIR graph3d
    QT atlas_graph_3d_geometry.cpp atlas_graph_3d_geometry.hpp
      atlas_graph_3d_window.cpp atlas_graph_3d_window_controller.cpp
      atlas_graph_3d_window_portraits.cpp atlas_graph_3d_window_ui.cpp
      atlas_graph_3d_window.hpp atlas_graph_3d.qrc
    QT_LINK atlas_graph_3d_core dashboard_api Qt6::Widgets Qt6::Quick Qt6::QuickWidgets Qt6::Quick3D)
  # Real-window Wayland verification & screenshot harness.
  add_screen_demo(atlas_graph_3d_demo DIR graph3d
    LINK atlas_graph_3d_qt screen_common_qt)
  add_screen_test(NAME atlas_graph_3d_gui_smoke DIR graph3d SOURCES atlas_graph_3d_gui_smoke_test.cpp
    LINK atlas_shell_qt atlas_graph_3d_qt screen_common_qt GUI)
endif()

# ---- buildings ---------------------------------------------------------------
# 3D building model viewer. Core: local glTF/GLB discovery, validation, GLB header probe,
# turntable camera math and the architectural test GLB writer. Qt: the Qt Quick 3D
# AtlasBuildingViewerWindow, lazy on demand like the 3D graph.
add_screen(atlas_buildings DIR buildings
  CORE atlas_building_model.cpp atlas_building_model_camera.cpp atlas_building_model_gltf.cpp
    atlas_building_model_test_glb.cpp atlas_building_model.hpp
    atlas_building_mesh.cpp atlas_building_mesh_info.cpp atlas_building_mesh.hpp)

# Some cast variants use EXT_meshopt_compression. Resolve the local decoder
# lazily so removing an optional DCC installation cannot break app startup.
if(UNIX)
  file(GLOB meshopt_hints "$ENV{HOME}/Downloads/Apps/blender-*-linux-*/lib")
  find_library(RP_MESHOPT_LIBRARY NAMES meshoptimizer PATHS ${meshopt_hints})
  if(RP_MESHOPT_LIBRARY)
    target_compile_definitions(atlas_buildings_core PRIVATE RP_MESHOPT_LIBRARY="${RP_MESHOPT_LIBRARY}")
    target_link_libraries(atlas_buildings_core PRIVATE ${CMAKE_DL_LIBS})
  endif()
endif()

add_screen_test(NAME atlas_building_core_tests DIR buildings SOURCES atlas_building_core_test.cpp
  LINK atlas_buildings_core atlas_scene_core DEFINES RP_BUILDING_TEST_HAS_SCENE=1 ${atlas_repo_define}
  SKIP_RETURN_CODE 77)
if(RP_DASHBOARD_HAS_QT_QUICK3D)
  add_screen(atlas_buildings DIR buildings
    QT atlas_building_viewer.cpp atlas_building_viewer_panels.cpp atlas_building_viewer_ui.cpp
      atlas_building_viewer_window.cpp atlas_building_viewer.hpp atlas_buildings.qrc
    QT_LINK atlas_buildings_core Qt6::Widgets Qt6::Quick Qt6::QuickWidgets Qt6::Quick3D)
  if(TARGET Qt6::Quick3DAssetUtils)
    target_link_libraries(atlas_buildings_qt PUBLIC Qt6::Quick3DAssetUtils)
  endif()
  # Real-window Wayland verification & screenshot harness.
  add_screen_demo(atlas_building_demo DIR buildings
    LINK atlas_buildings_qt screen_common_qt)
  add_screen_test(NAME atlas_building_gui_smoke DIR buildings SOURCES atlas_building_gui_smoke_test.cpp
    LINK atlas_shell_qt atlas_buildings_qt screen_common_qt GUI)
endif()

# ---- wiring ------------------------------------------------------------------
# These targets are defined after the shell, so the shell links them here.
if(TARGET atlas_shell_qt)
  target_link_libraries(atlas_shell_qt PUBLIC atlas_graph_qt)
  if(TARGET atlas_graph_3d_qt)
    target_link_libraries(atlas_shell_qt PUBLIC atlas_graph_3d_qt)
    target_compile_definitions(atlas_shell_qt PUBLIC RP_ATLAS_HAS_GRAPH_3D=1)
  endif()
  if(TARGET atlas_buildings_qt)
    target_link_libraries(atlas_shell_qt PUBLIC atlas_buildings_qt)
    target_compile_definitions(atlas_shell_qt PUBLIC RP_ATLAS_HAS_BUILDING_VIEWER=1)
  endif()
  if(TARGET atlas_scene_qt)
    target_link_libraries(atlas_shell_qt PUBLIC atlas_scene_qt)
    target_compile_definitions(atlas_shell_qt PUBLIC RP_ATLAS_HAS_SCENE_VIEW=1)
  endif()
endif()
if(TARGET atlas_scene_gui_smoke_test AND TARGET atlas_map_qt)
  target_link_libraries(atlas_scene_gui_smoke_test PRIVATE atlas_map_qt)
  target_compile_definitions(atlas_scene_gui_smoke_test PRIVATE RP_SCENE_TEST_HAS_MAP=1)
endif()
