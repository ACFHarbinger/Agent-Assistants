# Figure Lab core: the proportion model shared by the 2D canvas and the 3D view, plus the
# M2 honest-number rules (groups, hashes, flip test, corridor, proportions) and the M3
# adjust / compare / lineup / versions rules. Qt-free.
add_screen(figure_lab DIR core
  CORE figure_profile.cpp figure_profile.hpp honest.cpp honest.hpp m3.cpp m3.hpp m4.cpp m4.hpp
    sketch_proportion.cpp sketch_proportion.hpp)
add_screen_test(NAME figure_lab_core_tests DIR core SOURCES figure_profile_test.cpp
  LINK figure_lab_core)
add_screen_test(NAME figure_lab_honest_tests DIR core SOURCES honest_test.cpp
  LINK figure_lab_core)
add_screen_test(NAME figure_lab_m3_tests DIR core SOURCES m3_test.cpp
  LINK figure_lab_core)
add_screen_test(NAME figure_lab_m4_tests DIR core SOURCES m4_test.cpp
  LINK figure_lab_core)
add_screen_test(NAME figure_lab_sketch_proportion_tests DIR core SOURCES sketch_proportion_test.cpp
  LINK figure_lab_core)
