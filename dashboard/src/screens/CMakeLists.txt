# Every dashboard screen. Each has a Qt-free <name>_core library with its tests and, with
# Qt, a <name>_qt widget library with an offscreen GUI smoke test. The helpers are in
# cmake/DashboardScreen.cmake. The extract, research and atlas families have their own
# CMakeLists.txt. The Rogue Play screens come first; the Agent-Assistants Agents screens
# (agents, ca_*) are at the end.

# ANY_QT screens build their widgets whenever Qt is installed, even with
# RP_DASHBOARD_ENABLE_QT=OFF. The result is kept apart from Qt6_FOUND, which a later
# optional find_package can overwrite.
find_package(Qt6 QUIET COMPONENTS Widgets Network)
set(DASHBOARD_ANY_QT_FOUND ${Qt6_FOUND})
if(TARGET dashboard_api AND BUILD_TESTING)
  find_package(Qt6 REQUIRED COMPONENTS Test)
endif()

# Shared screen widgets and the QSettings layout helper.
add_screen(screen_common DIR ../ui/frame ANY_QT
  QT layout_store.cpp layout_store.hpp
     background_job.cpp background_job.hpp
     screen_status_strip.cpp screen_status_strip.hpp
     workspace_accent_rail.cpp workspace_accent_rail.hpp
     inspector_drawer.cpp inspector_drawer.hpp
     middle_autoscroll.cpp middle_autoscroll.hpp
     ../theme/theme_studio_widget.cpp ../theme/theme_studio_widget.hpp
     ../charts/hub_charts.cpp ../charts/hub_charts_handoff.cpp ../charts/hub_charts_heatmap.cpp
     ../charts/hub_charts_orion.cpp ../charts/hub_charts_orion_paint.cpp
     ../charts/hub_charts_scrubber.cpp ../charts/hub_charts.hpp
  QT_LINK Qt6::Widgets dashboard_core)

if(TARGET screen_common_qt)
  target_sources(screen_common_qt PRIVATE extract/player/flow_layout.cpp extract/player/flow_layout.hpp)
endif()

# The picker for paths on the control server, used by screens in several families.
add_screen(server_path ANY_QT
  QT server_path_dialog.cpp server_path_dialog.hpp
  QT_LINK Qt6::Widgets dashboard_core)
add_screen_test(NAME server_path_dialog_test DIR server_path SOURCES server_path_dialog_test.cpp
  LINK server_path_qt GUI ANY_QT)

add_subdirectory(extract)

# ---- stitch ------------------------------------------------------------------
add_screen(stitch
  CORE stitch_model.cpp stitch_model_json.cpp workspace_model.cpp
    pan_labeler_model.cpp pan_labeler_suggestions.cpp pan_labeler_model.hpp
  CORE_LINK dashboard_core
  QT stitch_screen.cpp stitch_screen_actions.cpp stitch_screen.hpp
    workspace_screen.cpp workspace_screen_tabs.cpp workspace_screen_apply.cpp
    workspace_screen_hitl.cpp workspace_screen_blind_ab.cpp workspace_screen.hpp
    repair_compare.cpp repair_compare.hpp repair_pixels.hpp
    pan_labeler_detail.hpp workspace_screen_pan_labeler.cpp
    workspace_screen_pan_labeler_canvas.cpp workspace_screen_pan_labeler_actions.cpp)
add_screen_test(NAME stitch_core_tests DIR stitch SOURCES stitch_core_test.cpp LINK stitch_core)
add_screen_test(NAME pan_labeler_core_tests DIR stitch SOURCES pan_labeler_core_test.cpp LINK stitch_core)
# Driven by hand against a running control server.
add_screen_program(stitch_live_test DIR stitch SOURCES stitch_live_test.cpp LINK stitch_core)
add_screen_test(NAME stitch_gui_smoke_test DIR stitch SOURCES stitch_gui_smoke_test.cpp LINK stitch_qt GUI)
add_screen_test(NAME pan_labeler_gui_smoke_test DIR stitch SOURCES pan_labeler_gui_smoke_test.cpp LINK stitch_qt GUI)

# ---- stitch lineage (#454) ---------------------------------------------------
add_screen(stitch_lineage ANY_QT API_CLIENT
  CORE stitch_lineage_model.cpp stitch_lineage_model.hpp
  QT register.cpp register.hpp stitch_lineage_screen.cpp stitch_lineage_screen.hpp)
add_screen_test(NAME stitch_lineage_core_tests DIR stitch_lineage SOURCES stitch_lineage_core_test.cpp
  LINK stitch_lineage_core)
add_screen_test(NAME stitch_lineage_gui_smoke_test DIR stitch_lineage
  SOURCES stitch_lineage_gui_smoke_test.cpp LINK stitch_lineage_qt GUI ANY_QT)
# ---- stitch repair (HITL-DASH #652) ------------------------------------------
add_screen(stitch_repair
  CORE stitch_repair_model.cpp stitch_repair_model.hpp
  CORE_LINK dashboard_core
  QT register.cpp register.hpp stitch_repair_canvas.cpp stitch_repair_canvas.hpp
     stitch_repair_screen.cpp stitch_repair_screen.hpp)
add_screen_test(NAME stitch_repair_core_tests DIR stitch_repair
  SOURCES stitch_repair_core_test.cpp LINK stitch_repair_core)
add_screen_test(NAME stitch_repair_gui_smoke_test DIR stitch_repair
  SOURCES stitch_repair_gui_smoke_test.cpp LINK stitch_repair_qt screen_common_qt GUI)

# ---- review ------------------------------------------------------------------
# Embedded clip playback reuses the Extract player when it is built.
# The icon set is game art kept in the host repository; see cmake/DashboardIcons.cmake.
dashboard_generate_icons_qrc(dashboard_icons_qrc)
set(review_player_sources)
set(review_player_lib)
set(review_player_define)
if(TARGET extract_player_qt)
  set(review_player_sources clip_player_widget.cpp)
  set(review_player_lib extract_player_qt)
  set(review_player_define RP_REVIEW_WITH_PLAYER=1)
endif()
add_screen(review
  CORE review_model.cpp review_model_sync.cpp review_model_sync_steps.cpp review_bulk.cpp meta/meta_model.cpp spaced_review.cpp spaced_review.hpp
  CORE_LINK dashboard_core
  QT model_preview.cpp review_screen.cpp review_screen_build.cpp review_screen_data.cpp review_screen_library.cpp
    review_screen_viewer.cpp review_screen_origin.cpp review_screen_keys.cpp review_screen_bulk.cpp meta_panel_widget.cpp review_thumb_provider.cpp ${review_player_sources}
    ${dashboard_icons_qrc}
  QT_LINK screen_common_qt review_core figure_lab_view3d_core Qt6::Widgets Qt6::Network ${review_player_lib}
  API)
if(TARGET review_qt AND review_player_define)
  target_compile_definitions(review_qt PRIVATE ${review_player_define})
endif()
add_screen_test(NAME review_core_tests DIR review SOURCES review_core_test.cpp LINK review_core)
add_screen_test(NAME png_graph_core_tests DIR review SOURCES png_graph_core_test.cpp LINK review_core)
add_screen_test(NAME spaced_review_core_tests DIR review SOURCES spaced_review_test.cpp LINK review_core)
add_screen_program(meta_core_tests DIR review SOURCES meta_core_test.cpp LINK review_core)
add_screen_ctest(NAME meta_core_tests DIR review COMMAND meta_core_tests)
add_screen_program(compare_core_tests DIR review SOURCES compare_core_test.cpp LINK review_core)
add_screen_ctest(NAME compare_core_tests DIR review COMMAND compare_core_tests)
# Registered only when RP_REVIEW_LIVE_PORT is exported, so a plain ctest stays hermetic.
add_screen_program(review_live_test DIR review SOURCES review_live_test.cpp LINK review_core)
if(DEFINED ENV{RP_REVIEW_LIVE_PORT})
  add_screen_ctest(NAME review_live_test DIR review
    COMMAND review_live_test --host 127.0.0.1 --port $ENV{RP_REVIEW_LIVE_PORT})
endif()
add_screen_test(NAME review_gui_smoke_test DIR review SOURCES review_gui_smoke_test.cpp
  LINK review_qt gallery_qt media_qt DEFINES ${review_player_define} AUTOMOC GUI)

# ---- tasks -------------------------------------------------------------------
add_screen(tasks
  CORE tasks_model.cpp tasks_model.hpp
  QT register.cpp register.hpp tasks_screen.cpp tasks_screen_build.cpp tasks_screen_cards.cpp
    tasks_screen.hpp task_image_loader.cpp task_image_loader.hpp
    task_image_window.cpp task_image_window.hpp)
add_screen_test(NAME tasks_core_tests DIR tasks SOURCES tasks_core_test.cpp LINK tasks_core)
add_screen_test(NAME tasks_live_test DIR tasks SOURCES tasks_live_test.cpp LINK tasks_core
  LIVE_PORT_ENV RP_TASKS_LIVE_PORT)
add_screen_test(NAME tasks_gui_smoke_test DIR tasks SOURCES tasks_gui_smoke_test.cpp LINK tasks_qt GUI)
add_screen_test(NAME tasks_attachments_gui_test DIR tasks SOURCES tasks_attachments_gui_test.cpp LINK tasks_qt GUI)
add_screen_test(NAME tasks_image_window_gui_test DIR tasks SOURCES tasks_image_window_gui_test.cpp
  LINK tasks_qt screen_common_qt Qt6::Test GUI AUTOMOC)
add_screen_test(NAME tasks_scroll_gui_test DIR tasks SOURCES tasks_scroll_gui_test.cpp
  LINK tasks_qt screen_common_qt Qt6::Test GUI AUTOMOC)

# ---- overview ----------------------------------------------------------------
add_screen(overview
  CORE overview_model.cpp overview_model.hpp
  QT overview_screen.cpp overview_screen_render.cpp overview_screen.hpp register.cpp register.hpp)
add_screen_test(NAME overview_core_tests DIR overview SOURCES overview_core_test.cpp LINK overview_core)
add_screen_test(NAME overview_live_test DIR overview SOURCES overview_live_test.cpp LINK overview_core
  LIVE_PORT_ENV RP_OVERVIEW_LIVE_PORT)
add_screen_test(NAME overview_gui_smoke_test DIR overview SOURCES overview_gui_smoke_test.cpp
  LINK overview_qt GUI)

# ---- jobs --------------------------------------------------------------------
add_screen(jobs
  CORE jobs_model.cpp jobs_model.hpp
  QT jobs_screen.cpp jobs_screen_queue.cpp jobs_screen_workbench.cpp jobs_screen.hpp
    register.cpp register.hpp)
add_screen_test(NAME jobs_core_tests DIR jobs SOURCES jobs_core_test.cpp LINK jobs_core)
add_screen_test(NAME jobs_live_test DIR jobs SOURCES jobs_live_test.cpp LINK jobs_core
  LIVE_PORT_ENV RP_JOBS_LIVE_PORT)
add_screen_test(NAME jobs_gui_smoke_test DIR jobs SOURCES jobs_gui_smoke_test.cpp
  LINK jobs_qt Qt6::Test GUI)

# ---- hpo ---------------------------------------------------------------------
add_screen(hpo
  CORE hpo_model.cpp hpo_model.hpp
  QT hpo_screen.cpp hpo_screen.hpp register.cpp register.hpp
  QT_LINK hpo_core Qt6::Widgets Qt6::Network
  API API_CLIENT)
add_screen_test(NAME hpo_core_tests DIR hpo SOURCES hpo_core_test.cpp LINK hpo_core)
add_screen_test(NAME hpo_gui_smoke_test DIR hpo SOURCES hpo_gui_smoke_test.cpp
  LINK hpo_qt screen_common_qt NO_WARNINGS GUI)

# ---- hints (#657) ------------------------------------------------------------
add_screen(hints ANY_QT API_CLIENT
  CORE hints_model.cpp hints_model.hpp
  QT register.cpp register.hpp hints_screen.cpp hints_screen.hpp)
add_screen_test(NAME hints_core_tests DIR hints SOURCES hints_core_test.cpp
  LINK hints_core)
add_screen_test(NAME hints_gui_smoke_test DIR hints
  SOURCES hints_gui_smoke_test.cpp LINK hints_qt GUI ANY_QT)

add_subdirectory(research)

# ---- workbench ---------------------------------------------------------------
# Node editor: spec, graph validation, auto-layout, persistence and config export.
add_screen(workbench
  CORE workbench_json.cpp workbench_json.hpp workbench_spec.cpp workbench_spec_json.cpp workbench_spec.hpp
    workbench_graph.cpp workbench_graph_layout_json.cpp workbench_graph_starters.cpp
    workbench_graph.hpp
  QT workbench_canvas.cpp workbench_canvas_input.cpp workbench_canvas.hpp
    workbench_widget.cpp workbench_widget_inspector.cpp workbench_widget_run.cpp workbench_widget.hpp
    register.cpp register.hpp
  QT_LINK workbench_core Qt6::Widgets
  API)
add_screen_test(NAME workbench_core_tests DIR workbench SOURCES workbench_core_test.cpp LINK workbench_core)
add_screen_test(NAME workbench_gui_smoke_test DIR workbench SOURCES workbench_gui_smoke_test.cpp
  LINK workbench_qt screen_common_qt Qt6::Widgets GUI)

# ---- bench_review ------------------------------------------------------------
add_screen(bench_review ANY_QT API_CLIENT
  CORE bench_review_model.cpp bench_review_model.hpp
  QT register.cpp register.hpp bench_review_screen.cpp bench_review_screen.hpp)
add_screen_test(NAME bench_review_core_tests DIR bench_review SOURCES bench_review_core_test.cpp
  LINK bench_review_core)
add_screen_test(NAME bench_review_gui_smoke_test DIR bench_review SOURCES bench_review_gui_smoke_test.cpp
  LINK bench_review_qt GUI ANY_QT)

# ---- library -----------------------------------------------------------------
add_screen(library
  CORE library_model.cpp library_model.hpp
  QT library_screen.cpp library_screen_views.cpp library_screen.hpp register.cpp register.hpp)
add_screen_test(NAME library_core_tests DIR library SOURCES library_core_test.cpp LINK library_core)
add_screen_test(NAME library_live_test DIR library SOURCES library_live_test.cpp LINK library_core
  LIVE_PORT_ENV RP_LIBRARY_LIVE_PORT)
add_screen_test(NAME library_gui_smoke_test DIR library SOURCES library_gui_smoke_test.cpp
  LINK library_qt GUI)

# ---- lore editor (#649) ------------------------------------------------------
add_screen(lore_editor ANY_QT API_CLIENT
  CORE lore_editor_model.cpp lore_editor_model.hpp
  QT register.cpp register.hpp lore_editor_screen.cpp lore_editor_screen.hpp)
add_screen_test(NAME lore_editor_core_tests DIR lore_editor SOURCES lore_editor_core_test.cpp
  LINK lore_editor_core)
add_screen_test(NAME lore_editor_gui_smoke_test DIR lore_editor
  SOURCES lore_editor_gui_smoke_test.cpp LINK lore_editor_qt GUI ANY_QT)
# ---- paintover (#656) --------------------------------------------------------
add_screen(paintover ANY_QT API_CLIENT
  CORE paintover_model.cpp paintover_model.hpp
  QT register.cpp register.hpp paintover_canvas.cpp paintover_canvas.hpp
     paintover_screen.cpp paintover_screen.hpp)
add_screen_test(NAME paintover_core_tests DIR paintover SOURCES paintover_core_test.cpp
  LINK paintover_core)
add_screen_test(NAME paintover_gui_smoke_test DIR paintover
  SOURCES paintover_gui_smoke_test.cpp LINK paintover_qt screen_common_qt GUI ANY_QT)
# ---- daily sketch (#655) -----------------------------------------------------
add_screen(daily_sketch ANY_QT API_CLIENT
  CORE daily_sketch_model.cpp daily_sketch_model.hpp
  QT register.cpp register.hpp daily_sketch_screen.cpp daily_sketch_screen.hpp)
add_screen_test(NAME daily_sketch_core_tests DIR daily_sketch SOURCES daily_sketch_core_test.cpp
  LINK daily_sketch_core)
add_screen_test(NAME daily_sketch_gui_smoke_test DIR daily_sketch
  SOURCES daily_sketch_gui_smoke_test.cpp LINK daily_sketch_qt GUI ANY_QT)

# ---- curate ------------------------------------------------------------------
add_screen(curate
  CORE curate_model.cpp
  CORE_LINK dashboard_core
  QT curate_screen.cpp curate_screen_actions.cpp curate_screen_drafts.cpp curate_screen.hpp
    register.cpp register.hpp)
add_screen_test(NAME curate_core_tests DIR curate SOURCES curate_core_test.cpp LINK curate_core)
add_screen_test(NAME curate_live_test DIR curate SOURCES curate_live_test.cpp LINK curate_core
  LIVE_PORT_ENV RP_CURATE_LIVE_PORT)
add_screen_test(NAME curate_gui_smoke_test DIR curate SOURCES curate_gui_smoke_test.cpp LINK curate_qt GUI)

# ---- dataset -----------------------------------------------------------------
add_screen(dataset
  CORE dataset_model.cpp dataset_aids.cpp dataset_aids.hpp
  CORE_LINK dashboard_core
  QT dataset_screen.cpp dataset_screen.hpp dataset_screen_aids.cpp register.cpp register.hpp)
add_screen_test(NAME dataset_core_tests DIR dataset SOURCES dataset_core_test.cpp LINK dataset_core)
add_screen_test(NAME dataset_gui_smoke_test DIR dataset SOURCES dataset_gui_smoke_test.cpp
  LINK dataset_qt GUI)

# ---- caption review ----------------------------------------------------------
add_screen(caption_review
  CORE caption_review_model.cpp
  CORE_LINK dashboard_core
  QT caption_review_screen.cpp caption_review_screen.hpp caption_review_editor.cpp
     member_gallery.cpp member_gallery.hpp
     register.cpp register.hpp)
add_screen_test(NAME caption_review_core_tests DIR caption_review
  SOURCES caption_review_core_test.cpp LINK caption_review_core)
add_screen_test(NAME caption_review_gui_smoke_test DIR caption_review
  SOURCES caption_review_gui_smoke_test.cpp LINK caption_review_qt screen_common_qt Qt6::Test GUI)

# ---- ballot & review hub (UI-OVERHAUL-02 / #637) -----------------------------
add_screen(ballots
  CORE ballots_model.cpp
  CORE_LINK dashboard_core
  QT ballots_screen.cpp ballots_screen.hpp register.cpp register.hpp)
add_screen_test(NAME ballots_core_tests DIR ballots
  SOURCES ballots_core_test.cpp LINK ballots_core)
add_screen_test(NAME ballots_gui_smoke_test DIR ballots
  SOURCES ballots_gui_smoke_test.cpp LINK ballots_qt screen_common_qt Qt6::Test GUI)

# ---- today (SM-INTEGRATE) ----------------------------------------------------
add_screen(today API_CLIENT
  CORE today_core.cpp today_core.hpp
  CORE_LINK dashboard_core
  QT today_screen.cpp today_screen.hpp register.cpp register.hpp)
add_screen_test(NAME today_core_tests DIR today
  SOURCES today_core_test.cpp LINK today_core)
add_screen_test(NAME today_gui_smoke_test DIR today
  SOURCES today_gui_smoke_test.cpp LINK today_qt screen_common_qt Qt6::Test GUI)

# ---- inspect -----------------------------------------------------------------
add_screen(inspect
  CORE inspect_model.cpp inspect_model_metrics.cpp
  QT inspect_screen.cpp inspect_screen_canvas.cpp inspect_screen_refs.cpp inspect_screen.hpp
    register.cpp register.hpp)
add_screen_test(NAME inspect_core_tests DIR inspect SOURCES inspect_core_test.cpp LINK inspect_core)
# AUTOMOC and QT_STATICPLUGIN: the test puts an image plugin in front of Qt's PNG reader.
add_screen_test(NAME inspect_gui_smoke_test DIR inspect SOURCES inspect_gui_smoke_test.cpp
  LINK inspect_qt Qt6::Test DEFINES QT_STATICPLUGIN AUTOMOC GUI)

# ---- gallery, media, studio --------------------------------------------------
add_screen(gallery
  CORE gallery_core_model.cpp
  CORE_LINK dashboard_core
  QT gallery_screen.cpp gallery_screen.hpp register.cpp register.hpp)
add_screen_test(NAME gallery_core_tests DIR gallery SOURCES gallery_core_test.cpp LINK gallery_core)
add_screen_test(NAME gallery_gui_smoke_test DIR gallery SOURCES gallery_gui_smoke_test.cpp
  LINK gallery_qt GUI)

add_screen(media
  CORE media_core_model.cpp
  CORE_LINK dashboard_core
  QT media_screen.cpp media_screen_files.cpp media_screen.hpp register.cpp register.hpp)
add_screen_test(NAME media_core_tests DIR media SOURCES media_core_test.cpp LINK media_core)
add_screen_test(NAME media_gui_smoke_test DIR media SOURCES media_gui_smoke_test.cpp LINK media_qt GUI)

add_screen(studio
  CORE studio_model.cpp
  CORE_LINK dashboard_core
  QT studio_screen.cpp studio_screen.hpp register.cpp register.hpp)
add_screen_test(NAME studio_core_tests DIR studio SOURCES studio_core_test.cpp LINK studio_core)
add_screen_test(NAME studio_gui_smoke_test DIR studio SOURCES studio_gui_smoke_test.cpp
  LINK studio_qt GUI)

# Built with the tests but driven by hand against a running control server.
if(BUILD_TESTING)
  foreach(screen gallery media studio)
    add_screen_program(${screen}_live_test DIR ${screen} SOURCES ${screen}_live_test.cpp
      LINK ${screen}_core)
  endforeach()
endif()

# ---- training, drafts, presets, provenance, search ---------------------------
add_screen(training
  CORE training_model.cpp
  CORE_LINK dashboard_core
  QT training_screen.cpp training_screen.hpp)
add_screen_test(NAME training_core_tests DIR training SOURCES training_core_test.cpp LINK training_core)
add_screen_test(NAME training_live_test DIR training SOURCES training_live_test.cpp LINK training_core
  LIVE_PORT_ENV RP_TRAINING_LIVE_PORT)
add_screen_test(NAME training_gui_smoke_test DIR training SOURCES training_gui_smoke_test.cpp
  LINK training_qt Qt6::Test GUI SKIP_RETURN_CODE 77)

add_screen(drafts
  CORE drafts_model.cpp
  CORE_LINK dashboard_core
  QT drafts_screen.cpp drafts_screen.hpp)
add_screen_test(NAME drafts_core_tests DIR drafts SOURCES drafts_core_test.cpp LINK drafts_core)
add_screen_test(NAME drafts_live_test DIR drafts SOURCES drafts_live_test.cpp LINK drafts_core
  LIVE_PORT_ENV RP_DRAFTS_LIVE_PORT)
add_screen_test(NAME drafts_gui_smoke_test DIR drafts SOURCES drafts_gui_smoke_test.cpp
  LINK drafts_qt Qt6::Test GUI)

add_screen(presets
  CORE presets_model.cpp
  CORE_LINK dashboard_core
  QT presets_screen.cpp presets_screen.hpp)
add_screen_test(NAME presets_core_tests DIR presets SOURCES presets_core_test.cpp LINK presets_core)
add_screen_test(NAME presets_live_test DIR presets SOURCES presets_live_test.cpp LINK presets_core
  LIVE_PORT_ENV RP_PRESETS_LIVE_PORT)
add_screen_test(NAME presets_gui_smoke_test DIR presets SOURCES presets_gui_smoke_test.cpp
  LINK presets_qt Qt6::Test GUI)

# Shared by the standalone tab and the References modal.
add_screen(deduplicator ANY_QT API_CLIENT
  CORE model.cpp model.hpp
  QT screen.cpp screen.hpp comparison.cpp comparison.hpp)
if(TARGET deduplicator_qt AND TARGET inspect_qt)
  target_link_libraries(deduplicator_qt PUBLIC inspect_qt)
  target_compile_definitions(deduplicator_qt PRIVATE DEDUP_WITH_INSPECT=1)
endif()
add_screen_test(NAME deduplicator_core_tests DIR deduplicator SOURCES core_test.cpp
  LINK deduplicator_core)
add_screen_test(NAME deduplicator_gui_smoke_test DIR deduplicator SOURCES gui_smoke_test.cpp
  LINK deduplicator_qt screen_common_qt Qt6::Test GUI AUTOMOC)

add_screen(private_catalog
  QT private_catalog_screen.cpp private_catalog_screen.hpp
     library_mal.cpp library_mal.hpp library_tags.cpp library_tags.hpp
     library_frame.cpp library_frame.hpp library_import.cpp library_import.hpp library_editor.cpp library_editor.hpp library_grid.cpp library_grid.hpp library_viewer.cpp library_viewer.hpp
     library_relations.cpp library_relations.hpp
     library_page.cpp library_page.hpp
     game_library.cpp game_library.hpp game_assets.cpp game_compare.cpp
     library_dedup.cpp library_dedup.hpp
     private_catalog_controls.hpp
     private_catalog_discovery.cpp private_catalog_discovery.hpp
     private_catalog_workspace.cpp private_catalog_workspace.hpp
  QT_LINK dashboard_api screen_common_qt Qt6::Widgets deduplicator_qt)
add_screen_test(NAME library_dedup_test DIR private_catalog SOURCES library_dedup_test.cpp
  LINK private_catalog_qt Qt6::Test GUI AUTOMOC)
add_screen_test(NAME private_catalog_gui_test DIR private_catalog SOURCES private_catalog_gui_test.cpp
  LINK private_catalog_qt Qt6::Test GUI AUTOMOC)
add_screen_test(NAME catalog_access_gui_test DIR private_catalog SOURCES catalog_access_gui_test.cpp
  LINK private_catalog_qt screen_common_qt Qt6::Test GUI AUTOMOC)
# QTest::wheelEvent, the only public way to send a window-system wheel, is Qt 6.8+.
if(TARGET Qt6::Test AND Qt6Test_VERSION VERSION_GREATER_EQUAL 6.8)
  add_screen_test(NAME library_relations_wheel_gui_test DIR private_catalog
    SOURCES library_relations_wheel_gui_test.cpp
    LINK private_catalog_qt screen_common_qt Qt6::Test GUI AUTOMOC)
endif()
if(TARGET private_catalog_qt AND BUILD_TESTING AND Python3_Interpreter_FOUND)
  add_screen_program(private_catalog_live_test DIR private_catalog SOURCES private_catalog_live_test.cpp
    LINK private_catalog_qt Qt6::Test AUTOMOC)
  add_test(NAME private_catalog_live_test
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/run_catalog_pilot.py
            --skip-without-host --dashboard $<TARGET_FILE:private_catalog_live_test>)
  set_tests_properties(private_catalog_live_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    TIMEOUT 60 SKIP_RETURN_CODE 77)
endif()

add_screen(provenance
  CORE provenance_model.cpp
  CORE_LINK dashboard_core
  QT provenance_screen.cpp provenance_screen.hpp)
add_screen_test(NAME provenance_core_tests DIR provenance SOURCES provenance_core_test.cpp
  LINK provenance_core)
add_screen_test(NAME provenance_live_test DIR provenance SOURCES provenance_live_test.cpp
  LINK provenance_core LIVE_PORT_ENV RP_PROVENANCE_LIVE_PORT)
add_screen_test(NAME provenance_gui_smoke_test DIR provenance SOURCES provenance_gui_smoke_test.cpp
  LINK provenance_qt Qt6::Test GUI)

add_screen(provenance_join
  CORE provenance_join_model.cpp
  CORE_LINK dashboard_core
  QT provenance_join_screen.cpp provenance_join_screen.hpp register.cpp register.hpp)
add_screen_test(NAME provenance_join_core_tests DIR provenance_join
  SOURCES provenance_join_core_test.cpp LINK provenance_join_core)
add_screen_test(NAME provenance_join_gui_smoke_test DIR provenance_join
  SOURCES provenance_join_gui_smoke_test.cpp LINK provenance_join_qt screen_common_qt Qt6::Test GUI)

add_screen(search
  CORE search_model.cpp
  CORE_LINK dashboard_core
  QT search_screen.cpp search_screen_query.cpp search_screen.hpp)
add_screen_test(NAME search_core_tests DIR search SOURCES search_core_test.cpp LINK search_core)
add_screen_test(NAME search_live_test DIR search SOURCES search_live_test.cpp LINK search_core
  LIVE_PORT_ENV RP_SEARCH_LIVE_PORT)
add_screen_test(NAME search_gui_smoke_test DIR search SOURCES search_gui_smoke_test.cpp
  LINK search_qt Qt6::Test GUI)

# ---- stats, economy ----------------------------------------------------------
add_screen(stats ANY_QT API_CLIENT
  CORE stats_model.cpp stats_model.hpp
  QT register.cpp register.hpp stats_screen.cpp stats_screen.hpp)
add_screen_test(NAME stats_core_tests DIR stats SOURCES stats_core_test.cpp LINK stats_core)
add_screen_test(NAME stats_gui_smoke_test DIR stats SOURCES stats_gui_smoke_test.cpp
  LINK stats_qt GUI ANY_QT)

add_screen(economy ANY_QT API_CLIENT
  CORE economy_model.cpp economy_model.hpp
  QT register.cpp register.hpp economy_screen.cpp economy_screen.hpp)
add_screen_test(NAME economy_core_tests DIR economy SOURCES economy_core_test.cpp LINK economy_core)
add_screen_test(NAME economy_gui_smoke_test DIR economy SOURCES economy_gui_smoke_test.cpp
  LINK economy_qt GUI ANY_QT)

add_screen(bot_arena ANY_QT API_CLIENT
  CORE bot_arena_model.cpp bot_arena_model.hpp
  QT register.cpp register.hpp bot_arena_screen.cpp bot_arena_screen.hpp)
add_screen_test(NAME bot_arena_core_tests DIR bot_arena SOURCES bot_arena_core_test.cpp LINK bot_arena_core)
add_screen_test(NAME bot_arena_gui_smoke_test DIR bot_arena SOURCES bot_arena_gui_smoke_test.cpp
  LINK bot_arena_qt GUI ANY_QT)

# ---- practice drills (HITL-DASH / #650) --------------------------------------
add_screen(practice_drills ANY_QT API_CLIENT
  CORE practice_drills_model.cpp practice_drills_model.hpp
  QT register.cpp register.hpp practice_drills_screen.cpp practice_drills_screen.hpp)
add_screen_test(NAME practice_drills_core_tests DIR practice_drills
  SOURCES practice_drills_core_test.cpp LINK practice_drills_core)
add_screen_test(NAME practice_drills_gui_smoke_test DIR practice_drills
  SOURCES practice_drills_gui_smoke_test.cpp LINK practice_drills_qt GUI ANY_QT)
# ---- time log (#653) ---------------------------------------------------------
add_screen(time_log ANY_QT API_CLIENT
  CORE time_log_model.cpp time_log_model.hpp
  QT register.cpp register.hpp time_log_screen.cpp time_log_screen.hpp)
add_screen_test(NAME time_log_core_tests DIR time_log SOURCES time_log_core_test.cpp LINK time_log_core)
add_screen_test(NAME time_log_gui_smoke_test DIR time_log SOURCES time_log_gui_smoke_test.cpp
  LINK time_log_qt GUI ANY_QT)

# ---- cast --------------------------------------------------------------------
# Character statistics over the control server's /cast routes. cast_core parses the
# replies with Qt's JSON types, so the whole screen needs Qt.
if(TARGET dashboard_api)
  add_screen(cast
    CORE cast_detail_parse.cpp cast_model.cpp cast_model.hpp cast_parse_common.hpp
      cast_reply.cpp cast_reply.hpp cast_types.hpp
    CORE_LINK Qt6::Core
    QT cast_bar_chart.cpp cast_card_editor_view.cpp cast_card_editor_view.hpp cast_chart.cpp
      cast_chart.hpp cast_characters_view.cpp
      cast_characters_view.hpp cast_charts.hpp cast_designer_view.cpp cast_designer_view.hpp
      cast_fetch.cpp cast_health_view.cpp cast_health_view.hpp cast_lookalikes_view.cpp
      cast_lookalikes_view.hpp cast_matrix_chart.cpp cast_overview_view.cpp
      cast_overview_view.hpp cast_profile_panel.cpp cast_profile_panel.hpp
      cast_radar.cpp cast_radar.hpp cast_relations_view.cpp cast_relations_view.hpp
      cast_scatter_chart.cpp cast_screen.cpp
      cast_screen.hpp cast_squads_view.cpp cast_squads_view.hpp cast_theme.cpp cast_theme.hpp
      cast_trait_map.cpp cast_trait_map.hpp
      cast_view_base.hpp cast_widgets.cpp cast_widgets.hpp register.cpp register.hpp)
  set(cast_fixtures_define CAST_FIXTURE_DIR="${DASHBOARD_TEST_ROOT}/screens/cast/fixtures")
  add_screen_test(NAME cast_core_tests DIR cast SOURCES cast_core_test.cpp LINK cast_core
    DEFINES ${cast_fixtures_define})
  add_screen_test(NAME cast_gui_smoke_test DIR cast SOURCES cast_gui_smoke_test.cpp
    LINK cast_qt DEFINES ${cast_fixtures_define} GUI)
  add_screen_test(NAME cast_gui_states_test DIR cast SOURCES cast_gui_states_test.cpp
    LINK cast_qt DEFINES ${cast_fixtures_define} GUI)
  add_screen_test(NAME cast_card_editor_gui_test DIR cast SOURCES cast_card_editor_gui_test.cpp
    LINK cast_qt DEFINES ${cast_fixtures_define} GUI)
  # QTest::wheelEvent, the only public way to send a window-system wheel, is Qt 6.8+.
  if(TARGET Qt6::Test AND Qt6Test_VERSION VERSION_GREATER_EQUAL 6.8)
    add_screen_test(NAME cast_gui_wheel_test DIR cast SOURCES cast_gui_wheel_test.cpp
      LINK cast_qt Qt6::Test DEFINES ${cast_fixtures_define} GUI)
  endif()
endif()

# ---- playtests ---------------------------------------------------------------
set(playtests_media_libs)
if(TARGET dashboard_api)
  find_package(Qt6 QUIET COMPONENTS Multimedia MultimediaWidgets)
  if(Qt6Multimedia_FOUND AND Qt6MultimediaWidgets_FOUND)
    set(playtests_media_libs Qt6::Multimedia Qt6::MultimediaWidgets)
  endif()
endif()
# Core: parsing, payloads and upload pre-checks.
add_screen(playtests
  CORE playtests_model.cpp playtests_model_format.cpp playtests_model.hpp
  QT register.cpp register.hpp playtests_screen.cpp playtests_screen_session.cpp playtests_screen.hpp
    media_panel.cpp media_panel_transfer.cpp media_panel.hpp
    telemetry_panel.cpp telemetry_panel.hpp compare_view.cpp compare_view.hpp qt_json.hpp
  QT_LINK screen_common_qt playtests_core Qt6::Widgets Qt6::Network ${playtests_media_libs}
  API)
if(TARGET playtests_qt AND playtests_media_libs)
  target_compile_definitions(playtests_qt PUBLIC RP_PLAYTESTS_HAS_MULTIMEDIA=1)
endif()
add_screen_test(NAME playtests_core_tests DIR playtests SOURCES playtests_core_test.cpp LINK playtests_core)
add_screen_test(NAME playtests_gui_smoke_test DIR playtests SOURCES playtests_gui_smoke_test.cpp
  LINK playtests_qt GUI)
if(TARGET playtests_qt AND BUILD_TESTING)
  # Driver for a real loopback control server; started by test/screens/playtests/run_playtests_live.py.
  add_screen_program(playtests_live_driver DIR playtests SOURCES playtests_live_driver.cpp
    LINK playtests_qt)
  add_screen_ctest(NAME playtests_live_smoke DIR playtests TIMEOUT 120 SKIP_RETURN_CODE 77
    COMMAND python3 ${DASHBOARD_TEST_ROOT}/screens/playtests/run_playtests_live.py
      --bin $<TARGET_FILE:playtests_live_driver>)
endif()

# ---- bus, telemetry ----------------------------------------------------------
add_screen(bus ANY_QT API_CLIENT
  CORE bus_model.cpp bus_model.hpp kanban_model.cpp kanban_model.hpp
  CORE_LINK dashboard_core
  QT register.cpp register.hpp bus_screen.cpp bus_screen_views.cpp bus_screen.hpp bus_row_style.cpp bus_row_style.hpp
    kanban_board.cpp kanban_board.hpp)
add_screen_test(NAME bus_core_tests DIR bus SOURCES bus_core_test.cpp LINK bus_core)
add_screen_test(NAME bus_agent_colors_tests DIR bus SOURCES agent_colors_test.cpp LINK dashboard_core)
add_screen_test(NAME bus_kanban_core_tests DIR bus SOURCES kanban_core_test.cpp LINK bus_core
  DEFINES BUS_FIXTURE_DIR="${DASHBOARD_TEST_ROOT}/screens/bus/fixtures")
add_screen_test(NAME bus_kanban_gui_smoke_test DIR bus SOURCES kanban_gui_smoke_test.cpp LINK bus_qt
  DEFINES BUS_FIXTURE_DIR="${DASHBOARD_TEST_ROOT}/screens/bus/fixtures" GUI ANY_QT)
add_screen_test(NAME bus_gui_smoke_test DIR bus SOURCES bus_gui_smoke_test.cpp LINK bus_qt GUI ANY_QT)

add_screen(telemetry ANY_QT API_CLIENT
  CORE telemetry_theme.hpp telemetry_model.cpp telemetry_model_analysis.cpp telemetry_model.hpp
    agent_traces_model.cpp agent_traces_model.hpp agent_traces_v11_model.cpp
    agent_traces_classroom_model.cpp agent_traces_classroom_model.hpp
  QT register.cpp register.hpp telemetry_screen.cpp telemetry_screen_render.cpp telemetry_screen.hpp
    telemetry_widgets.cpp telemetry_widgets_charts.cpp telemetry_widgets_detail.hpp
    telemetry_widgets.hpp
    agent_traces_tab.cpp agent_traces_tab.hpp agent_traces_watch.cpp agent_traces_watch.hpp
    agent_traces_inspector.cpp
    agent_traces_classroom.cpp agent_traces_classroom.hpp)
add_screen_test(NAME telemetry_core_tests DIR telemetry SOURCES telemetry_core_test.cpp LINK telemetry_core)
add_screen_test(NAME agent_traces_core_tests DIR telemetry SOURCES agent_traces_core_test.cpp LINK telemetry_core)
add_screen_test(NAME telemetry_gui_smoke_test DIR telemetry SOURCES telemetry_gui_smoke_test.cpp
  LINK telemetry_qt GUI ANY_QT)
add_screen_test(NAME agent_traces_gui_smoke_test DIR telemetry SOURCES agent_traces_gui_smoke_test.cpp
  LINK telemetry_qt GUI ANY_QT)
if(TARGET dashboard_api AND TARGET telemetry_gui_smoke_test)
  target_compile_definitions(telemetry_gui_smoke_test PRIVATE RP_DASHBOARD_HAS_API_CLIENT=1)
endif()
if(TARGET dashboard_api AND TARGET agent_traces_gui_smoke_test)
  target_compile_definitions(agent_traces_gui_smoke_test PRIVATE RP_DASHBOARD_HAS_API_CLIENT=1)
endif()
if(TARGET telemetry_qt)
  target_compile_definitions(telemetry_qt PRIVATE
    RP_CLASSROOM_SPRITE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../assets/classroom")
endif()
if(TARGET agent_traces_gui_smoke_test)
  target_compile_definitions(agent_traces_gui_smoke_test PRIVATE
    RP_CLASSROOM_SPRITE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../assets/classroom")
endif()

# ---- server ------------------------------------------------------------------
# Core: form and settings model, validation, uptime formatting, ServerControl interface.
add_screen(server ANY_QT API_CLIENT
  CORE server_core.cpp server_core.hpp
  CORE_LINK dashboard_core
  QT register.cpp register.hpp server_screen.cpp server_screen.hpp
  QT_LINK screen_common_qt server_core Qt6::Widgets
  API)
add_screen_test(NAME server_core_tests DIR server SOURCES server_core_test.cpp LINK server_core)
add_screen_test(NAME server_gui_smoke_test DIR server SOURCES server_gui_smoke_test.cpp
  LINK server_qt GUI ANY_QT)

# ---- stage cursor (#556 / M-UX-26 first slice) -------------------------------
add_screen(stage_cursor
  CORE stage_cursor_model.cpp stage_cursor_model.hpp
  CORE_LINK dashboard_core
  QT stage_cursor_screen.cpp stage_cursor_screen.hpp register.cpp register.hpp)
add_screen_test(NAME stage_cursor_core_tests DIR stage_cursor
  SOURCES stage_cursor_core_test.cpp LINK stage_cursor_core)
add_screen_test(NAME stage_cursor_gui_smoke_test DIR stage_cursor
  SOURCES stage_cursor_gui_smoke_test.cpp LINK stage_cursor_qt screen_common_qt GUI)

# ---- report, crawl, blind, editor --------------------------------------------
add_screen(report ANY_QT API_CLIENT
  CORE report_model.cpp report_model.hpp
  QT register.cpp register.hpp report_screen.cpp report_screen.hpp)
add_screen_test(NAME report_core_tests DIR report SOURCES report_core_test.cpp LINK report_core)
add_screen_test(NAME report_gui_smoke_test DIR report SOURCES report_gui_smoke_test.cpp
  LINK report_qt GUI ANY_QT)

add_screen(report_card ANY_QT API_CLIENT
  CORE report_card_model.cpp report_card_model.hpp
  CORE_LINK dashboard_core
  QT register.cpp register.hpp report_card_screen.cpp report_card_screen.hpp)
add_screen_test(NAME report_card_core_tests DIR report_card SOURCES report_card_core_test.cpp
  LINK report_card_core)
add_screen_test(NAME report_card_gui_smoke_test DIR report_card SOURCES report_card_gui_smoke_test.cpp
  LINK report_card_qt GUI ANY_QT)

add_screen(crawl ANY_QT API_CLIENT
  CORE crawl_model.cpp crawl_model.hpp
  CORE_LINK search_core  # the preview reply is parsed there
  QT register.cpp register.hpp crawl_screen.cpp crawl_screen_preview.cpp crawl_screen.hpp)
add_screen_test(NAME crawl_core_tests DIR crawl SOURCES crawl_core_test.cpp LINK crawl_core)
# The HTTP smoke test creates an ApiClient and needs the full dashboard API.
add_screen_test(NAME crawl_gui_smoke_test DIR crawl SOURCES crawl_gui_smoke_test.cpp
  LINK crawl_qt GUI)

add_screen(blind ANY_QT API_CLIENT
  CORE blind_model.cpp blind_model.hpp best_of_four_model.cpp best_of_four_model.hpp
  QT register.cpp register.hpp blind_screen.cpp blind_screen.hpp
    best_of_four_widget.cpp best_of_four_widget.hpp
    best_of_four_compare.cpp best_of_four_compare.hpp)
if(TARGET blind_qt)
  # Best-of-four compares candidates with the Inspect screen's own compositors.
  target_link_libraries(blind_qt PUBLIC inspect_core)
endif()
add_screen_test(NAME blind_core_tests DIR blind SOURCES blind_core_test.cpp LINK blind_core)
add_screen_test(NAME blind_gui_smoke_test DIR blind SOURCES blind_gui_smoke_test.cpp
  LINK blind_qt GUI ANY_QT)
if(TARGET dashboard_api AND TARGET blind_gui_smoke_test)
  target_compile_definitions(blind_gui_smoke_test PRIVATE RP_DASHBOARD_HAS_API_CLIENT=1)
endif()

add_screen(editor ANY_QT API_CLIENT
  CORE editor_model.cpp editor_model.hpp
  QT register.cpp register.hpp editor_screen.cpp editor_screen_notes.cpp editor_screen.hpp)
add_screen_test(NAME editor_core_tests DIR editor SOURCES editor_core_test.cpp LINK editor_core)
add_screen_test(NAME editor_gui_smoke_test DIR editor SOURCES editor_gui_smoke_test.cpp
  LINK editor_qt GUI ANY_QT)

add_subdirectory(atlas)
add_subdirectory(figure_lab)
if(TARGET studio_qt)
  find_package(Qt6 REQUIRED COMPONENTS Concurrent)
  target_sources(studio_qt PRIVATE studio/studio_workspace.hpp studio/studio_workspace.cpp
                 studio/art_lineup.hpp studio/art_lineup.cpp
                 studio/model_lineup.hpp studio/model_lineup.cpp
                 studio/studio_glb.hpp studio/studio_glb.cpp
                 studio/blender_transfer.cpp studio/card_review.cpp studio/card_review.hpp
                 studio/model_editor.hpp studio/model_editor.cpp studio/model_editor_controls.cpp
                 studio/model_stage.cpp studio/model_controls.cpp)
  target_link_libraries(studio_qt PUBLIC figure_lab_qt cast_qt Qt6::Concurrent)
  add_screen_test(NAME studio_workspace_gui_smoke DIR studio SOURCES studio_workspace_gui_smoke.cpp
    LINK studio_qt screen_common_qt GUI)
  add_screen_test(NAME studio_models_gui_smoke DIR studio SOURCES studio_models_gui_smoke.cpp
    LINK studio_qt screen_common_qt GUI)
  add_screen_test(NAME studio_edit_gui_smoke DIR studio SOURCES studio_edit_gui_smoke.cpp
    LINK studio_qt screen_common_qt GUI)
  add_test(NAME studio_blender_roundtrip COMMAND studio_edit_gui_smoke --blender)
  set_tests_properties(studio_blender_roundtrip PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen" SKIP_RETURN_CODE 77)
  add_screen_test(NAME studio_card_gui_smoke DIR studio SOURCES studio_card_gui_smoke.cpp
    LINK studio_qt screen_common_qt GUI)
  add_screen_test(NAME studio_glb_tests DIR studio SOURCES studio_glb_tests.cpp
    LINK studio_qt)
endif()
if(TARGET private_catalog_qt AND TARGET atlas_buildings_qt)
  target_link_libraries(private_catalog_qt PUBLIC atlas_buildings_qt)
  target_compile_definitions(private_catalog_qt PRIVATE RP_GAME_GLB_VIEWER)
endif()

# The Agents screens (`agents`, `ca_*`, `whiteboard`); include() keeps this directory's scope.
include(${CMAKE_CURRENT_SOURCE_DIR}/agents_screens.cmake)
