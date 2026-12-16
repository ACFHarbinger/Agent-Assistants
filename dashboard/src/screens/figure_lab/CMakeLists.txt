# Figure Lab (VIZ-STUDIO): measure concept art and 3D models against the character cards,
# and preview other proportions. Each part has its own folder and its own .cmake file here, so
# the parts can be written separately:
#   core.cmake      core/      the proportion model both views apply (Qt-free)
#   canvas2d.cmake  canvas2d/  the 2D canvas over concept art
#   view3d.cmake    view3d/    the 3D view over character GLBs
#   screen.cmake    screen/    the screen that puts them together and talks to /figure-lab/*
include(${CMAKE_CURRENT_LIST_DIR}/core.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/canvas2d.cmake OPTIONAL)
include(${CMAKE_CURRENT_LIST_DIR}/view3d.cmake OPTIONAL)
include(${CMAKE_CURRENT_LIST_DIR}/screen.cmake OPTIONAL)
