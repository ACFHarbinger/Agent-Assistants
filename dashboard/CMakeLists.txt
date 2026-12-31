cmake_minimum_required(VERSION 3.22)
# Union dashboard: Rogue Play's art screens and Agent-Assistants' Agents screens in one app,
# over one control server (default port 8878). The RP_* option names are kept so the trees
# merge cleanly; UPSTREAM.md lists what differs from Rogue Play at the pin.
project(ca_dashboard LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(RP_DASHBOARD_REQUIRE_QT "Fail CMake configure if Qt6 Widgets/Network/OpenGLWidgets are missing" OFF)
option(RP_DASHBOARD_ENABLE_QT "Enable Qt 6 targets when Qt6 is installed" ON)

# Opt-in sanitizers (verification-suite roadmap L6), off by default. Example:
#   -DRP_SANITIZE="address;undefined"   (or the `asan` preset)
# Applied with add_*_options before any target so every target and screen
# subdirectory picks it up. See dashboard/tools/static-analysis/README.md.
set(RP_SANITIZE "" CACHE STRING "Sanitizers to enable, e.g. address;undefined (empty = off)")
if(RP_SANITIZE)
  list(JOIN RP_SANITIZE "," _rp_sanitize)
  message(STATUS "Dashboard sanitizers: -fsanitize=${_rp_sanitize}")
  add_compile_options(-fsanitize=${_rp_sanitize} -fno-omit-frame-pointer)
  add_link_options(-fsanitize=${_rp_sanitize})
endif()

include(CTest)
include(cmake/DashboardScreen.cmake)
include(cmake/DashboardIcons.cmake)

# ---------------------------------------------------------------------------
# 1. Qt-free core library (`dashboard_core`) — always builds & runs under ctest.
# ---------------------------------------------------------------------------
add_library(dashboard_core STATIC
  src/core/agent_colors.cpp
  src/core/account.cpp
  src/core/auth.cpp
  src/core/ca_control.cpp
  src/core/command_palette.cpp
  src/core/contact_sheet_triage.cpp
  src/core/global_shortcuts.cpp
  src/core/job_list.cpp
  src/core/json/json_util.cpp
  src/core/layout_keys.cpp
  src/core/local_account.cpp
  src/core/local_account_catalog.cpp
  src/core/nav_desks.cpp
  src/core/nav_registry.cpp
  src/core/preference_catalog.cpp
  src/core/server_config.cpp
  src/core/server_config_hosts.cpp
  src/core/settings_store.cpp
  src/core/settings_store_values.cpp
  src/core/settings_transfer.cpp
  src/core/status_bar_model.cpp
  src/core/reminder_status.cpp
  src/core/taskbar_overflow.cpp
  src/core/theme.cpp
  src/core/theme_metrics.cpp
  src/core/theme_palette.cpp
  src/core/theme_qss_controls.cpp
  src/core/theme_qss_shell.cpp
  src/core/theme_stylesheet.cpp
  src/core/theme_settings.cpp
  src/core/url_policy.cpp
  src/core/workflow_recipes.cpp
)
# Compile the control board's canonical aliases into the standalone dashboard.
set(alias_file "${CMAKE_CURRENT_SOURCE_DIR}/../control/src/board/client/agent_aliases.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${alias_file}")
file(READ "${alias_file}" aliases)
string(JSON alias_count LENGTH "${aliases}")
set(alias_entries "")
math(EXPR last_alias "${alias_count} - 1")
foreach(i RANGE 0 ${last_alias})
  string(JSON alias MEMBER "${aliases}" ${i})
  string(JSON name GET "${aliases}" "${alias}")
  string(APPEND alias_entries "  {R\"alias(${alias})alias\", R\"alias(${name})alias\"},\n")
endforeach()
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/agent_aliases.inc" CONTENT "${alias_entries}")
target_include_directories(dashboard_core PUBLIC ${DASHBOARD_INCLUDE_ROOT} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_options(dashboard_core PRIVATE -Wall -Wextra -Wpedantic)

if(BUILD_TESTING)
  add_executable(dashboard_core_tests test/core/core_test.cpp)
  target_link_libraries(dashboard_core_tests PRIVATE dashboard_core)
  target_compile_options(dashboard_core_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME dashboard_core_tests COMMAND dashboard_core_tests)

  add_executable(settings_store_tests test/core/settings_store_test.cpp)
  target_link_libraries(settings_store_tests PRIVATE dashboard_core)
  target_compile_options(settings_store_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME settings_store_tests COMMAND settings_store_tests)

  add_executable(core_json_tests test/core/core_json_test.cpp)
  target_link_libraries(core_json_tests PRIVATE dashboard_core)
  target_compile_options(core_json_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME core_json_tests COMMAND core_json_tests)
  set_tests_properties(core_json_tests PROPERTIES SKIP_RETURN_CODE 77)

  add_executable(status_bar_model_tests test/core/status_bar_model_test.cpp)
  target_link_libraries(status_bar_model_tests PRIVATE dashboard_core)
  target_compile_options(status_bar_model_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME status_bar_model_tests COMMAND status_bar_model_tests)

  add_executable(reminder_status_tests test/core/reminder_status_test.cpp)
  target_link_libraries(reminder_status_tests PRIVATE dashboard_core)
  target_compile_options(reminder_status_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME reminder_status_tests COMMAND reminder_status_tests)

  add_executable(taskbar_overflow_tests test/core/taskbar_overflow_test.cpp)
  target_link_libraries(taskbar_overflow_tests PRIVATE dashboard_core)
  target_compile_options(taskbar_overflow_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME taskbar_overflow_tests COMMAND taskbar_overflow_tests)

  add_executable(account_core_tests test/core/account_test.cpp)
  target_link_libraries(account_core_tests PRIVATE dashboard_core)
  target_compile_options(account_core_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME account_core_tests COMMAND account_core_tests)

  add_executable(local_account_tests test/core/local_account_test.cpp)
  target_link_libraries(local_account_tests PRIVATE dashboard_core)
  target_compile_options(local_account_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME local_account_tests COMMAND local_account_tests)

  add_executable(ca_control_tests test/core/ca_control_test.cpp)
  target_link_libraries(ca_control_tests PRIVATE dashboard_core)
  target_compile_options(ca_control_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME ca_control_tests COMMAND ca_control_tests)

  add_executable(theme_tests test/core/theme_test.cpp)
  target_link_libraries(theme_tests PRIVATE dashboard_core)
  target_compile_options(theme_tests PRIVATE -Wall -Wextra -Wpedantic)
  # It also reads the screen sources, to keep literal colours out of them.
  target_compile_definitions(theme_tests PRIVATE
    DASHBOARD_SCREENS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/src/screens")
  add_test(NAME theme_tests COMMAND theme_tests)

  add_executable(theme_stylesheet_pin_tests test/core/theme_stylesheet_pin_test.cpp)
  target_link_libraries(theme_stylesheet_pin_tests PRIVATE dashboard_core)
  target_compile_options(theme_stylesheet_pin_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME theme_stylesheet_pin_tests COMMAND theme_stylesheet_pin_tests)

  add_executable(nav_desks_tests test/core/nav_desks_test.cpp)
  target_link_libraries(nav_desks_tests PRIVATE dashboard_core)
  target_compile_options(nav_desks_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME nav_desks_tests COMMAND nav_desks_tests)

  add_executable(job_list_tests test/core/job_list_test.cpp)
  target_link_libraries(job_list_tests PRIVATE dashboard_core)
  target_compile_options(job_list_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME job_list_tests COMMAND job_list_tests)

  add_executable(theme_metrics_tests test/core/theme_metrics_test.cpp)
  target_link_libraries(theme_metrics_tests PRIVATE dashboard_core)
  target_compile_options(theme_metrics_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME theme_metrics_tests COMMAND theme_metrics_tests)

  add_executable(settings_parity_tests test/core/settings_parity_test.cpp)
  target_link_libraries(settings_parity_tests PRIVATE dashboard_core)
  target_compile_options(settings_parity_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME settings_parity_tests COMMAND settings_parity_tests)

  add_executable(workflow_recipes_test test/core/workflow_recipes_test.cpp)
  target_link_libraries(workflow_recipes_test PRIVATE dashboard_core)
  target_compile_options(workflow_recipes_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME workflow_recipes_test COMMAND workflow_recipes_test)

  add_executable(contact_sheet_triage_test test/core/contact_sheet_triage_test.cpp)
  target_link_libraries(contact_sheet_triage_test PRIVATE dashboard_core)
  target_compile_options(contact_sheet_triage_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME contact_sheet_triage_test COMMAND contact_sheet_triage_test)

  # Every verbatim file under dashboard/ still matches Rogue Play at the pin (UPSTREAM.md).
  # Prints "skipped" and passes when the RP repo or the pinned commit is not available.
  find_package(Python3 COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME upstream_drift
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_upstream_drift.py
                     --root ${CMAKE_CURRENT_SOURCE_DIR})
    # The checker itself, on scratch trees (needs git; skips without it).
    add_test(NAME upstream_drift_selftest
             COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tools/test_check_upstream_drift.py)
    add_test(NAME catalog_pilot_tests
             COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tools/test_run_catalog_pilot.py)
    # The census of style values written as literals (tools/style_literals.py), on small inputs.
    add_test(NAME style_literals_selftest
             COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tools/test_style_literals.py)
  endif()
endif()

# ---------------------------------------------------------------------------
# 2. Qt 6 discovery + loopback HTTP client (`dashboard_api`).
#    Requires: sudo apt install qt6-base-dev qt6-multimedia-dev libmpv-dev ninja-build pkg-config
# ---------------------------------------------------------------------------
if(RP_DASHBOARD_ENABLE_QT)
  if(RP_DASHBOARD_REQUIRE_QT)
    find_package(Qt6 REQUIRED COMPONENTS Widgets Network OpenGLWidgets)
  else()
    find_package(Qt6 QUIET COMPONENTS Widgets Network OpenGLWidgets)
  endif()
else()
  set(Qt6_FOUND FALSE)
endif()

if(RP_DASHBOARD_ENABLE_QT AND Qt6_FOUND)
  find_package(Qt6 QUIET OPTIONAL_COMPONENTS Quick QuickWidgets Quick3D Quick3DAssetUtils)
  if(TARGET Qt6::Quick AND TARGET Qt6::QuickWidgets AND TARGET Qt6::Quick3D)
    set(RP_DASHBOARD_HAS_QT_QUICK3D TRUE)
  else()
    set(RP_DASHBOARD_HAS_QT_QUICK3D FALSE)
  endif()

  add_library(dashboard_api STATIC
    src/net/api_client.cpp
    src/net/api_client.hpp
  )
  set_target_properties(dashboard_api PROPERTIES AUTOMOC ON)
  target_link_libraries(dashboard_api PUBLIC dashboard_core Qt6::Core Qt6::Network)
  target_compile_options(dashboard_api PRIVATE -Wall -Wextra -Wpedantic)
  if(BUILD_TESTING)
    add_executable(private_cache_test test/app/private_cache_test.cpp)
    target_link_libraries(private_cache_test PRIVATE dashboard_api)
    add_test(NAME private_cache_test COMMAND private_cache_test)
    add_executable(api_client_owner_test test/app/api_client_owner_test.cpp)
    target_link_libraries(api_client_owner_test PRIVATE dashboard_api Qt6::Core)
    target_include_directories(api_client_owner_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/test)
    target_compile_options(api_client_owner_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME api_client_owner_test COMMAND api_client_owner_test)
    add_executable(api_client_timeout_test test/app/api_client_timeout_test.cpp)
    target_link_libraries(api_client_timeout_test PRIVATE dashboard_api Qt6::Core)
    target_include_directories(api_client_timeout_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/test)
    target_compile_options(api_client_timeout_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME api_client_timeout_test COMMAND api_client_timeout_test)
  endif()
endif()

# ---------------------------------------------------------------------------
# 3. Screens (src/screens/CMakeLists.txt; helpers in cmake/DashboardScreen.cmake).
# ---------------------------------------------------------------------------
add_subdirectory(src/screens screens)

# ---------------------------------------------------------------------------
# 4. Qt 6 Widgets dashboard shell & executable (`dashboard_shell`, `ca_dashboard`).
# ---------------------------------------------------------------------------
if(RP_DASHBOARD_ENABLE_QT AND Qt6_FOUND)
  add_library(dashboard_shell STATIC
    src/app/account_badge.cpp
    src/app/account_badge.hpp
    src/app/account_session.cpp
    src/app/account_session.hpp
    src/app/login_dialog.cpp
    src/app/login_dialog.hpp
    src/app/local_login_window.cpp
    src/app/local_login_window.hpp
    src/net/account_probe.cpp
    src/net/account_probe.hpp
    src/net/token_store.cpp
    src/net/token_store.hpp
    src/app/command_palette_dialog.cpp
    src/app/command_palette_dialog.hpp
    src/app/launcher_server_control.cpp
    src/app/launcher_server_control.hpp
    src/app/main_window.cpp
    src/app/main_window_activity.cpp
    src/app/main_window_commands.cpp
    src/app/main_window_desks.cpp
    src/app/main_window_navigation.cpp
    src/app/main_window_screens.cpp
    src/app/main_window_session.cpp
    src/app/main_window_status.cpp
    src/app/main_window_runs.cpp
    src/app/main_window_settings.cpp
    src/app/main_window_ui.cpp
    src/app/session_state.cpp
    src/app/session_state.hpp
    src/app/session_widget_state.cpp
    src/app/application_settings.cpp
    src/app/application_settings_dialog.cpp
    src/app/application_settings_dialog.hpp
    src/app/application_settings_pages.cpp
    src/app/application_settings_appearance.cpp
    src/app/application_settings_system.cpp
    src/app/background_canvas.cpp
    src/app/background_canvas.hpp
    src/app/dashboard_logging.cpp
    src/app/dashboard_logging.hpp
    src/app/main_window.hpp
    src/app/job_list_panel.cpp
    src/app/job_list_panel.hpp
    src/app/pipeline_status_strip.cpp
    src/app/pipeline_status_strip.hpp
    src/app/server_launcher.cpp
    src/app/server_launcher.hpp
    src/app/shortcut_help_dialog.cpp
    src/app/shortcut_help_dialog.hpp
    src/app/single_instance.cpp
    src/app/single_instance.hpp
    src/app/task_tray_widget.cpp
    src/app/task_tray_widget.hpp
  )
  set_target_properties(dashboard_shell PROPERTIES AUTOMOC ON)
  target_link_libraries(dashboard_shell PUBLIC
    dashboard_api
    screen_common_qt
    extract_player_qt
    extract_side_qt
    stitch_qt
    stitch_lineage_qt
    stitch_repair_qt
    review_qt
    tasks_qt
    overview_qt
    jobs_qt
    hpo_qt
    research_qt
    workbench_qt
    telemetry_qt
    server_qt
    bench_review_qt
    library_qt
    hints_qt
    lore_editor_qt
    paintover_qt
    daily_sketch_qt
    curate_qt
    dataset_qt
    caption_review_qt
    ballots_qt
    today_qt
    inspect_qt
    gallery_qt
    media_qt
    studio_qt
    training_qt
    drafts_qt
    presets_qt
    provenance_qt
    provenance_join_qt
    private_catalog_qt
    search_qt
    stats_qt
    cast_qt
    figure_lab_qt
    economy_qt
    bot_arena_qt
    practice_drills_qt
    time_log_qt
    playtests_qt
    bus_qt
    report_qt
    stage_cursor_qt
    report_card_qt
    crawl_qt
    deduplicator_qt
    blind_qt
    editor_qt
    atlas_shell_qt
    agents_qt
    Qt6::Widgets
  )
  target_compile_options(dashboard_shell PRIVATE -Wall -Wextra -Wpedantic)
  # Saved sign-ins go to the system keyring. Without QtKeychain the dashboard still builds
  # and keeps a token for the run only (net/token_store).
  find_package(Qt6Keychain QUIET)
  if(Qt6Keychain_FOUND)
    target_link_libraries(dashboard_shell PRIVATE Qt6Keychain::Qt6Keychain)
    target_compile_definitions(dashboard_shell PRIVATE RP_HAS_QTKEYCHAIN=1)
  else()
    message(STATUS "Qt6Keychain not found: saved sign-ins are off (sudo apt install qtkeychain-qt6-dev)")
  endif()

  add_executable(ca_dashboard src/app/main.cpp)
  target_link_libraries(ca_dashboard PRIVATE dashboard_shell)
  target_compile_options(ca_dashboard PRIVATE -Wall -Wextra -Wpedantic)

  if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_executable(dashboard_extract_navigation_test test/app/extract_navigation_test.cpp)
    set_target_properties(dashboard_extract_navigation_test PROPERTIES AUTOMOC ON)
    target_link_libraries(dashboard_extract_navigation_test PRIVATE dashboard_shell Qt6::Test)
    target_include_directories(dashboard_extract_navigation_test PRIVATE ${DASHBOARD_TEST_ROOT})
    add_test(NAME dashboard_extract_navigation COMMAND dashboard_extract_navigation_test)
    set_tests_properties(dashboard_extract_navigation PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(pipeline_strip_test test/app/pipeline_strip_test.cpp)
    target_link_libraries(pipeline_strip_test PRIVATE dashboard_api screen_common_qt Qt6::Widgets)
    target_sources(pipeline_strip_test PRIVATE
      src/app/job_list_panel.cpp src/app/job_list_panel.hpp
      src/app/pipeline_status_strip.cpp src/app/pipeline_status_strip.hpp)
    set_target_properties(pipeline_strip_test PROPERTIES AUTOMOC ON)
    target_include_directories(pipeline_strip_test PRIVATE ${DASHBOARD_TEST_ROOT} ${DASHBOARD_INCLUDE_ROOT})
    target_compile_options(pipeline_strip_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME pipeline_strip_test COMMAND pipeline_strip_test)
    set_tests_properties(pipeline_strip_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(stitch_handoff_regression_test test/screens/stitch/stitch_handoff_regression_test.cpp)
    target_link_libraries(stitch_handoff_regression_test PRIVATE stitch_qt screen_common_qt Qt6::Widgets)
    target_include_directories(stitch_handoff_regression_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(stitch_handoff_regression_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME stitch_handoff_regression_test COMMAND stitch_handoff_regression_test)
    set_tests_properties(stitch_handoff_regression_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(dataset_race_test test/screens/dataset/dataset_race_test.cpp)
    target_link_libraries(dataset_race_test PRIVATE dataset_qt screen_common_qt Qt6::Widgets)
    target_include_directories(dataset_race_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(dataset_race_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME dataset_race_test COMMAND dataset_race_test)
    set_tests_properties(dataset_race_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(deduplicator_handoff_test test/screens/deduplicator/handoff_test.cpp)
    target_link_libraries(deduplicator_handoff_test PRIVATE deduplicator_qt screen_common_qt Qt6::Widgets)
    target_include_directories(deduplicator_handoff_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(deduplicator_handoff_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME deduplicator_handoff_test COMMAND deduplicator_handoff_test)
    set_tests_properties(deduplicator_handoff_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(auto_panels_test test/screens/extract/auto_panels_test.cpp)
    target_link_libraries(auto_panels_test PRIVATE extract_side_qt screen_common_qt Qt6::Widgets)
    target_include_directories(auto_panels_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(auto_panels_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME auto_panels_test COMMAND auto_panels_test)
    set_tests_properties(auto_panels_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(image_limits_test test/app/image_limits_test.cpp)
    set_target_properties(image_limits_test PROPERTIES AUTOMOC ON)
    target_link_libraries(image_limits_test PRIVATE dashboard_shell Qt6::Test)
    add_test(NAME image_limits_test COMMAND image_limits_test)
    set_tests_properties(image_limits_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(dashboard_gui_smoke test/app/gui_smoke_test.cpp)
    target_link_libraries(dashboard_gui_smoke PRIVATE dashboard_shell)
    target_include_directories(dashboard_gui_smoke PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(dashboard_gui_smoke PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME dashboard_gui_smoke COMMAND dashboard_gui_smoke)
    set_tests_properties(dashboard_gui_smoke PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # The Agents screen group in the same shell (ca-home, the Server screen, control health
    # against fake /health servers, the CA nav entries). Rogue Play's screens are the one above.
    add_executable(dashboard_ca_gui_smoke test/app/ca_gui_smoke_test.cpp)
    target_link_libraries(dashboard_ca_gui_smoke PRIVATE dashboard_shell)
    target_include_directories(dashboard_ca_gui_smoke PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(dashboard_ca_gui_smoke PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME dashboard_ca_gui_smoke COMMAND dashboard_ca_gui_smoke)
    set_tests_properties(dashboard_ca_gui_smoke PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(settings_parity_gui_tests test/app/settings_parity_gui_test.cpp)
    target_link_libraries(settings_parity_gui_tests PRIVATE dashboard_shell)
    target_include_directories(settings_parity_gui_tests PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(settings_parity_gui_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME settings_parity_gui_tests COMMAND settings_parity_gui_tests)
    set_tests_properties(settings_parity_gui_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(session_restore_gui_tests test/app/session_restore_gui_test.cpp)
    target_link_libraries(session_restore_gui_tests PRIVATE dashboard_shell)
    target_include_directories(session_restore_gui_tests PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(session_restore_gui_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME session_restore_gui_tests COMMAND session_restore_gui_tests)
    set_tests_properties(session_restore_gui_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Which screens the sidebar offers and where every link form lands (#544).
    add_executable(navigation_contract_gui_test test/app/navigation_contract_gui_test.cpp)
    target_link_libraries(navigation_contract_gui_test PRIVATE dashboard_shell)
    target_include_directories(navigation_contract_gui_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(navigation_contract_gui_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME navigation_contract_gui_test COMMAND navigation_contract_gui_test)
    set_tests_properties(navigation_contract_gui_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # The sidebar's desks: selector, lists, badges, jumps, filter, saved choice (#636).
    add_executable(nav_desks_gui_test test/app/nav_desks_gui_test.cpp)
    target_link_libraries(nav_desks_gui_test PRIVATE dashboard_shell)
    target_include_directories(nav_desks_gui_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(nav_desks_gui_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nav_desks_gui_test COMMAND nav_desks_gui_test)
    set_tests_properties(nav_desks_gui_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(main_window_closed_reply_gui_test test/app/main_window_closed_reply_gui_test.cpp)
    target_link_libraries(main_window_closed_reply_gui_test PRIVATE dashboard_shell)
    target_include_directories(main_window_closed_reply_gui_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(main_window_closed_reply_gui_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME main_window_closed_reply_gui_test COMMAND main_window_closed_reply_gui_test)
    set_tests_properties(main_window_closed_reply_gui_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # The open-tasks tray covers nothing until it has a task to show.
    add_executable(task_tray_gui_test test/app/task_tray_gui_test.cpp)
    target_link_libraries(task_tray_gui_test PRIVATE dashboard_shell)
    target_include_directories(task_tray_gui_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(task_tray_gui_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME task_tray_gui_test COMMAND task_tray_gui_test)
    set_tests_properties(task_tray_gui_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(nav_desks_restart_gui_test test/app/nav_desks_restart_gui_test.cpp)
    target_link_libraries(nav_desks_restart_gui_test PRIVATE dashboard_shell)
    target_include_directories(nav_desks_restart_gui_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(nav_desks_restart_gui_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nav_desks_restart_gui_test COMMAND nav_desks_restart_gui_test)
    set_tests_properties(nav_desks_restart_gui_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # The list behind the job strip, on its own and in the window (#636).
    add_executable(job_list_gui_test test/app/job_list_gui_test.cpp)
    target_link_libraries(job_list_gui_test PRIVATE dashboard_shell)
    target_include_directories(job_list_gui_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(job_list_gui_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME job_list_gui_test COMMAND job_list_gui_test)
    set_tests_properties(job_list_gui_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(job_list_window_gui_test test/app/job_list_window_gui_test.cpp)
    target_link_libraries(job_list_window_gui_test PRIVATE dashboard_shell)
    target_include_directories(job_list_window_gui_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(job_list_window_gui_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME job_list_window_gui_test COMMAND job_list_window_gui_test)
    set_tests_properties(job_list_window_gui_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # The command palette and the shortcut help follow the window's theme (#546, #562).
    add_executable(shell_dialogs_theme_gui_test test/app/shell_dialogs_theme_gui_test.cpp)
    target_link_libraries(shell_dialogs_theme_gui_test PRIVATE dashboard_shell)
    target_include_directories(shell_dialogs_theme_gui_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(shell_dialogs_theme_gui_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME shell_dialogs_theme_gui_test COMMAND shell_dialogs_theme_gui_test)
    set_tests_properties(shell_dialogs_theme_gui_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Pictures of every screen for a before-and-after comparison. Run by hand, not a test.
    add_executable(screen_capture test/app/screen_capture.cpp test/app/screen_capture_atlas.cpp
                 test/app/screen_capture_looks.cpp)
    target_link_libraries(screen_capture PRIVATE dashboard_shell)
    target_include_directories(screen_capture PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(screen_capture PRIVATE -Wall -Wextra -Wpedantic)
    # What --atlas fills the Atlas from: fixtures the tests already use, nothing of the host's.
    set(CAPTURE_SAMPLES "${CMAKE_CURRENT_SOURCE_DIR}/test/screens/atlas/shell/fixtures")
    set(CAPTURE_LORE "${CMAKE_CURRENT_SOURCE_DIR}/../control/test/fixtures/lore_index_v0.json")
    target_compile_definitions(screen_capture PRIVATE
        RP_CAPTURE_LORE_INDEX="${CAPTURE_LORE}" RP_CAPTURE_ATLAS_SAMPLES="${CAPTURE_SAMPLES}")

    # A widget can ask its window for the theme's sizes (#546).
    add_executable(theme_sizes_gui_test test/app/theme_sizes_gui_test.cpp)
    target_link_libraries(theme_sizes_gui_test PRIVATE dashboard_shell)
    target_include_directories(theme_sizes_gui_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(theme_sizes_gui_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME theme_sizes_gui_test COMMAND theme_sizes_gui_test)
    set_tests_properties(theme_sizes_gui_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Every gap of every screen follows the density, whoever set it.
    add_executable(density_gaps_gui_test test/app/density_gaps_gui_test.cpp)
    target_link_libraries(density_gaps_gui_test PRIVATE dashboard_shell)
    target_include_directories(density_gaps_gui_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(density_gaps_gui_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME density_gaps_gui_test COMMAND density_gaps_gui_test)
    set_tests_properties(density_gaps_gui_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(hybrid_chrome_test test/ui/hybrid_chrome_test.cpp)
    target_link_libraries(hybrid_chrome_test PRIVATE screen_common_qt Qt6::Widgets)
    target_include_directories(hybrid_chrome_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(hybrid_chrome_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME hybrid_chrome_test COMMAND hybrid_chrome_test)
    set_tests_properties(hybrid_chrome_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(hub_charts_test test/ui/hub_charts_test.cpp)
    target_link_libraries(hub_charts_test PRIVATE screen_common_qt Qt6::Widgets)
    target_include_directories(hub_charts_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(hub_charts_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME hub_charts_test COMMAND hub_charts_test)
    set_tests_properties(hub_charts_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(background_job_test test/ui/background_job_test.cpp)
    target_link_libraries(background_job_test PRIVATE screen_common_qt)
    target_include_directories(background_job_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(background_job_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME background_job_test COMMAND background_job_test)

    add_executable(image_viewers_async_test test/ui/image_viewers_async_test.cpp)
    target_link_libraries(image_viewers_async_test PRIVATE review_qt media_qt gallery_qt)
    target_include_directories(image_viewers_async_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(image_viewers_async_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME image_viewers_async_test COMMAND image_viewers_async_test)
    set_tests_properties(image_viewers_async_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(middle_autoscroll_gui_test test/ui/middle_autoscroll_gui_test.cpp)
    target_link_libraries(middle_autoscroll_gui_test PRIVATE screen_common_qt Qt6::Widgets Qt6::Test)
    target_include_directories(middle_autoscroll_gui_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(middle_autoscroll_gui_test PRIVATE -Wall -Wextra -Wpedantic)
    set_target_properties(middle_autoscroll_gui_test PROPERTIES AUTOMOC ON)
    add_test(NAME middle_autoscroll_gui_test COMMAND middle_autoscroll_gui_test)
    set_tests_properties(middle_autoscroll_gui_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Lane 29: start/attach/stop/crash-restart of the control server child
    # process against a fake `src.main` (skips when python3 is absent).
    add_executable(dashboard_server_launcher_test test/app/server_launcher_test.cpp)
    target_link_libraries(dashboard_server_launcher_test PRIVATE dashboard_shell)
    target_include_directories(dashboard_server_launcher_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(dashboard_server_launcher_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME dashboard_server_launcher_test COMMAND dashboard_server_launcher_test)
    set_tests_properties(dashboard_server_launcher_test PROPERTIES
                         ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120
                         SKIP_RETURN_CODE 77)

    # Keyring handling with the session bus unreachable (skips without QtKeychain).
    add_executable(token_store_test test/app/token_store_test.cpp)
    target_link_libraries(token_store_test PRIVATE dashboard_shell)
    target_compile_options(token_store_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME token_store_test COMMAND token_store_test)
    set_tests_properties(token_store_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 200)

    add_executable(local_login_gui_test test/app/local_login_gui_test.cpp)
    target_link_libraries(local_login_gui_test PRIVATE dashboard_shell Qt6::Test)
    target_include_directories(local_login_gui_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(local_login_gui_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME local_login_gui_test COMMAND local_login_gui_test)
    set_tests_properties(local_login_gui_test PROPERTIES
                         ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

    # Sign-in, switch, log out and rejected tokens against a throwaway control server.
    # Only the autostart test adds this directory to Qt's plugin search path.
    add_library(local_login_driver MODULE test/app/local_login_driver.cpp test/app/local_login_driver.json)
    target_link_libraries(local_login_driver PRIVATE Qt6::Widgets)
    set_target_properties(local_login_driver PROPERTIES AUTOMOC ON
      LIBRARY_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:ca_dashboard>/account-test-plugins/generic")
    add_executable(account_session_test test/app/account_session_test.cpp)
    add_dependencies(account_session_test local_login_driver ca_dashboard)
    target_link_libraries(account_session_test PRIVATE dashboard_shell)
    target_include_directories(account_session_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(account_session_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME account_session_test
             COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/test/app/run_account_session_test.py
                     --bin $<TARGET_FILE:account_session_test> --app $<TARGET_FILE:ca_dashboard>)
    set_tests_properties(account_session_test PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)

    # #257: Offscreen end-to-end test over seeded throwaway sandbox flows on a spare port.
    add_executable(dashboard_sandbox_e2e test/app/sandbox_e2e_test.cpp)
    target_link_libraries(dashboard_sandbox_e2e PRIVATE dashboard_shell)
    target_include_directories(dashboard_sandbox_e2e PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(dashboard_sandbox_e2e PRIVATE -Wall -Wextra -Wpedantic)
    add_test(
      NAME dashboard_sandbox_e2e
      COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/test/app/run_sandbox_e2e.py
              --bin $<TARGET_FILE:dashboard_sandbox_e2e>
    )
    set_tests_properties(dashboard_sandbox_e2e PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)

    # One test per screen: open it against a throwaway control server on a spare port,
    # without and with an accounts store; no request may be answered 401.
    add_executable(screen_token_test test/app/screen_token_test.cpp)
    target_link_libraries(screen_token_test PRIVATE dashboard_shell)
    target_include_directories(screen_token_test PRIVATE ${DASHBOARD_TEST_ROOT})
    target_compile_options(screen_token_test PRIVATE -Wall -Wextra -Wpedantic)
    set(_screen_token_player "")
    if(TARGET extract_player_qt)
      target_link_libraries(screen_token_test PRIVATE extract_player_qt)
      target_compile_definitions(screen_token_test PRIVATE SCREEN_TOKEN_HAS_PLAYER=1)
      set(_screen_token_player --player)
    endif()
    foreach(_screen review drafts presets provenance search training tasks overview jobs
                    library curate dataset gallery inspect media studio stitch
                    stitch-workspace research)
      add_test(
        NAME screen_token_${_screen}
        COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/test/app/run_screen_token_test.py
                --bin $<TARGET_FILE:screen_token_test> --screen ${_screen} ${_screen_token_player}
      )
      set_tests_properties(screen_token_${_screen} PROPERTIES TIMEOUT 240 SKIP_RETURN_CODE 77)
    endforeach()
  endif()
else()
  message(WARNING
    "Qt6 Widgets/Network/OpenGLWidgets not found or disabled — built Qt-free dashboard_core, screen cores, and ctest targets only. "
    "Install prerequisites for the GUI app: "
    "sudo apt install qt6-base-dev qt6-multimedia-dev libmpv-dev ninja-build pkg-config"
  )
endif()

# ---------------------------------------------------------------------------
# Keeps test programs off live control servers: every program built from test/ also gets
# test/support/no_live_control.cpp, which points CA_CONTROL_URL at a closed port of its own
# and refuses a live port named by the operator (see no_live_control.hpp). Deferred, so it
# sees the targets of every folder.
# ---------------------------------------------------------------------------
function(dashboard_guard_test_programs directory)
  get_property(targets DIRECTORY "${directory}" PROPERTY BUILDSYSTEM_TARGETS)
  foreach(target IN LISTS targets)
    get_target_property(type ${target} TYPE)
    get_target_property(sources ${target} SOURCES)
    if(type STREQUAL "EXECUTABLE" AND sources MATCHES "(^|;|${PROJECT_SOURCE_DIR}/)test/")
      target_sources(${target} PRIVATE "${PROJECT_SOURCE_DIR}/test/support/no_live_control.cpp")
      target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/test")
    endif()
  endforeach()
  get_property(folders DIRECTORY "${directory}" PROPERTY SUBDIRECTORIES)
  foreach(folder IN LISTS folders)
    dashboard_guard_test_programs("${folder}")
  endforeach()
endfunction()

if(BUILD_TESTING)
  add_executable(no_live_control_test test/support/no_live_control_test.cpp)
  target_link_libraries(no_live_control_test PRIVATE dashboard_core)
  target_compile_options(no_live_control_test PRIVATE -Wall -Wextra -Wpedantic)
  # It starts from the URL it must never be left with.
  add_test(NAME no_live_control_test COMMAND no_live_control_test)
  set_tests_properties(no_live_control_test PROPERTIES ENVIRONMENT
    "CA_CONTROL_URL=http://127.0.0.1:8878;ROGUE_PLAY_CONTROL_URL=http://127.0.0.1:8877")
  add_test(NAME no_live_control_refuses_test COMMAND no_live_control_test --port 8878)
  set_tests_properties(no_live_control_refuses_test PROPERTIES PASS_REGULAR_EXPRESSION "refusing to run")
  add_test(NAME no_live_control_runner_test COMMAND no_live_control_test)
  set_tests_properties(no_live_control_runner_test PROPERTIES ENVIRONMENT
    "CA_CONTROL_URL=http://127.0.0.1:8878;CA_TEST_CONTROL_URL=http://127.0.0.1:9")
  cmake_language(DEFER CALL dashboard_guard_test_programs "${PROJECT_SOURCE_DIR}")
endif()

# ---------------------------------------------------------------------------
# Sanitizer exception for the Qt WebEngine tests (overseer's call, 2026-12-01).
# Creating a QWebEngineProfile makes ASan report a sized new/delete mismatch
# inside libQt6WebEngineCore (Chromium), which is third-party code we cannot
# fix and LSan suppressions cannot cover. Only these tests turn that one check
# off; every other test, and every other check in these tests, stays on.
# Third-party leaks they hit are in tools/static-analysis/lsan.supp.
# ---------------------------------------------------------------------------
if(BUILD_TESTING AND RP_SANITIZE MATCHES "address")
  # Chromium also probes and then dlcloses every Vulkan driver (Mesa, gfxstream, ...);
  # a driver's one-time init leaks a block whose module is gone by exit, so LSan
  # cannot name it or suppress it. Pointing the loader at no driver avoids the probe.
  set(_rp_no_nd_mismatch "ASAN_OPTIONS=string_append::new_delete_type_mismatch=0"
                         "VK_DRIVER_FILES=set:/nonexistent/rp-asan-no-vulkan.json")
  if(TARGET dashboard_gui_smoke)
    set_property(TEST dashboard_gui_smoke APPEND PROPERTY ENVIRONMENT_MODIFICATION "${_rp_no_nd_mismatch}")
  endif()
  set(_rp_research_webengine_tests)
  foreach(_t research_gui_smoke_test bench_gui_smoke_test)
    if(TARGET ${_t})
      list(APPEND _rp_research_webengine_tests ${_t})
    endif()
  endforeach()
  if(TARGET bench_web_smoke_test)
    list(APPEND _rp_research_webengine_tests bench_web_smoke_test bench_web_lab_smoke_test
      bench_web_insights_smoke_test)
  endif()
  if(_rp_research_webengine_tests)
    set_property(TEST ${_rp_research_webengine_tests} DIRECTORY src/screens/research APPEND PROPERTY
      ENVIRONMENT_MODIFICATION "${_rp_no_nd_mismatch}")
  endif()
endif()
