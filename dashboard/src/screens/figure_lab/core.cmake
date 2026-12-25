# Figure Lab core: the proportion model shared by the 2D canvas and the 3D view, plus the
# M2 honest-number rules (groups, hashes, flip test, corridor, proportions). Qt-free.
add_screen(figure_lab DIR core
  CORE figure_profile.cpp figure_profile.hpp honest.cpp honest.hpp)
add_screen_test(NAME figure_lab_core_tests DIR core SOURCES figure_profile_test.cpp
  LINK figure_lab_core)
add_screen_test(NAME figure_lab_honest_tests DIR core SOURCES honest_test.cpp
  LINK figure_lab_core)
