# Figure Lab 3D view: a character GLB drawn on the CPU (no QML, Quick3D or OpenGL, so it runs
# in offscreen tests), the same FigureProfile warp over a ghost of the original, and slice
# readings at the bust, waist and hip bands. The GLB reader is the Atlas one
# (atlas_buildings_core, defined in screens/atlas before this folder is added).
add_screen(figure_lab_view3d DIR view3d
  CORE figure_mesh.cpp figure_mesh.hpp figure_slice.cpp figure_slice.hpp
    figure_measure.cpp figure_measure.hpp figure_raster.cpp figure_raster.hpp
    anatomy.cpp anatomy.hpp section_contours.cpp
    proportion_edit.cpp proportion_edit.hpp
    figure_stations.cpp figure_stations.hpp figure_bench.cpp figure_bench.hpp
    figure_proxy.cpp figure_proxy.hpp
  CORE_LINK figure_lab_core atlas_buildings_core
  QT figure_view3d.cpp figure_view3d_paint.cpp figure_view3d.hpp
  QT_LINK figure_lab_view3d_core screen_common_qt Qt6::Widgets)
# The raster and the slicer loop over 300k triangles per redraw; the Debug tree builds them
# without optimisation, which is several times too slow for a slider drag. Optimise this one
# library in every configuration (debug info stays).
target_compile_options(figure_lab_view3d_core PRIVATE -O2)

# The character GLBs live in the host Rogue Play checkout (game/art/models/characters). Find
# it: $ROGUE_PLAY_HOST_ROOT, then the dashboard's parents (this repository is a submodule).
# Without it the real-model tests skip (exit 77).
set(figlab_view3d_repo_dir "")
set(figlab_view3d_candidates)
if(DEFINED ENV{ROGUE_PLAY_HOST_ROOT} AND NOT "$ENV{ROGUE_PLAY_HOST_ROOT}" STREQUAL "")
  list(APPEND figlab_view3d_candidates "$ENV{ROGUE_PLAY_HOST_ROOT}")
endif()
list(APPEND figlab_view3d_candidates "${PROJECT_SOURCE_DIR}/../.." "${PROJECT_SOURCE_DIR}/../../.."
     "${PROJECT_SOURCE_DIR}/..")
foreach(figlab_view3d_c IN LISTS figlab_view3d_candidates)
  if(EXISTS "${figlab_view3d_c}/game/art/models/characters")
    get_filename_component(figlab_view3d_repo_dir "${figlab_view3d_c}" ABSOLUTE)
    break()
  endif()
endforeach()
set(figlab_view3d_define FIGLAB_REPO_ROOT="${figlab_view3d_repo_dir}")

add_screen_program(figure_lab_slice_probe DIR view3d
  SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/view3d"
  SOURCES figure_slice_probe_cli.cpp
  LINK figure_lab_view3d_core)

add_screen_test(NAME figure_lab_view3d_core_tests DIR view3d SOURCES figure_view3d_core_test.cpp
  LINK figure_lab_view3d_core)
add_screen_test(NAME figure_lab_m2_mesh_tests DIR view3d SOURCES figure_m2_mesh_test.cpp
  LINK figure_lab_view3d_core)
add_screen_test(NAME studio_anatomy_core_tests DIR view3d SOURCES anatomy_test.cpp
  LINK figure_lab_view3d_core DEFINES ${figlab_view3d_define})
add_screen_test(NAME studio_proportion_core_tests DIR view3d SOURCES proportion_edit_test.cpp
  LINK figure_lab_view3d_core)
add_screen_test(NAME figure_lab_m4_proxy_tests DIR view3d SOURCES figure_m4_proxy_test.cpp
  LINK figure_lab_view3d_core)
add_screen_test(NAME figure_lab_slice_probe_test DIR view3d SOURCES figure_slice_probe_cli_test.cpp
  DEFINES FIGLAB_SLICE_PROBE_BIN="$<TARGET_FILE:figure_lab_slice_probe>")
if(TARGET figure_lab_slice_probe_test)
  add_dependencies(figure_lab_slice_probe_test figure_lab_slice_probe)
endif()
add_screen_test(NAME figure_lab_view3d_real_glb_tests DIR view3d SOURCES figure_view3d_real_glb_test.cpp
  LINK figure_lab_view3d_core DEFINES ${figlab_view3d_define} SKIP_RETURN_CODE 77 TIMEOUT 300)
add_screen_test(NAME figure_lab_view3d_gui_smoke DIR view3d SOURCES figure_view3d_gui_smoke_test.cpp
  LINK figure_lab_view3d_qt screen_common_qt GUI)
add_screen_test(NAME figure_lab_view3d_real_render DIR view3d SOURCES figure_view3d_real_render_test.cpp
  LINK figure_lab_view3d_qt screen_common_qt DEFINES ${figlab_view3d_define} GUI
  SKIP_RETURN_CODE 77 TIMEOUT 300)
