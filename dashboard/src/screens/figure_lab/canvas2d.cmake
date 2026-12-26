# Figure Lab 2D canvas: concept art with landmark lines, edge handles, the warp preview over a
# ghost of the original, and readings against the card.
#   figure_lab_canvas2d_core  Qt-free: landmarks, readings, frozen ruler, pixel budget, row warp,
#                             alpha edge fit
#   figure_lab_canvas2d_qt    FigureCanvas2D (QPainter widget) and the landmark JSON
add_screen(figure_lab_canvas2d DIR canvas2d
  CORE canvas2d_model.cpp canvas2d_model.hpp canvas2d_warp.cpp canvas2d_warp.hpp
    art_comparison.cpp art_comparison.hpp
  CORE_LINK figure_lab_core
  QT figure_canvas2d.cpp figure_canvas2d_paint.cpp figure_canvas2d_input.cpp canvas2d_json.cpp
    figure_canvas2d.hpp
  QT_LINK figure_lab_canvas2d_core Qt6::Widgets)

add_screen_test(NAME figure_lab_canvas2d_core_tests DIR canvas2d SOURCES canvas2d_core_test.cpp
  LINK figure_lab_canvas2d_core)
# Saves ~/RoguePlay-Data/screenshots/figure-lab/canvas2d-smoke.png (outside the repo).
add_screen_test(NAME figure_lab_canvas2d_gui_smoke_test DIR canvas2d
  SOURCES canvas2d_gui_smoke_test.cpp
  LINK figure_lab_canvas2d_qt screen_common_qt GUI)
