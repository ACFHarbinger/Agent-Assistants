# Figure Lab screen: the subject list, the 2D canvas and the 3D view side by side, the
# proportion sliders, the readings table, proposals and the trait map, over /figure-lab/*.
#   figure_lab_qt  FigureLabScreen / FigureLabWidget, create_figure_lab_screen (register.hpp)
# Like Cast it needs Qt's JSON and the API client, so it is built only with dashboard_api.
# The canvas2d and view3d headers are each included by one adapter only
# (figure_lab_pane2d.cpp, figure_lab_pane3d.cpp).
if(TARGET dashboard_api AND TARGET figure_lab_canvas2d_qt AND TARGET figure_lab_view3d_qt)
  find_package(Qt6 REQUIRED COMPONENTS Concurrent)
  add_screen(figure_lab DIR screen
    QT art_inspector.cpp art_inspector.hpp figure_lab_api.cpp figure_lab_api.hpp figure_lab_fetch.cpp figure_lab_m3.cpp
      figure_lab_m3.hpp figure_lab_m4.cpp figure_lab_m4.hpp figure_lab_pane2d.cpp figure_lab_pane3d.cpp figure_lab_panes.hpp
      figure_lab_screen.hpp figure_lab_traitmap.cpp figure_lab_traitmap.hpp figure_lab_widget.cpp
      sketch_check_panel.cpp sketch_check_panel.hpp register.cpp register.hpp
    QT_LINK figure_lab_canvas2d_qt figure_lab_view3d_qt screen_common_qt Qt6::Widgets Qt6::Network Qt6::Concurrent
    API)

  add_screen_test(NAME figure_lab_screen_logic_tests DIR screen
    SOURCES figure_lab_screen_logic_test.cpp LINK figure_lab_qt)
  # Saves ~/RoguePlay-Data/screenshots/figure-lab/screen-smoke.png and traitmap-smoke.png.
  add_screen_test(NAME figure_lab_screen_gui_smoke DIR screen
    SOURCES figure_lab_screen_gui_smoke_test.cpp LINK figure_lab_qt GUI TIMEOUT 300)
endif()
