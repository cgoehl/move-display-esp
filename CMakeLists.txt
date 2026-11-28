cmake_minimum_required(VERSION 3.16)

# The version shown in the log and in Launcher (esp_app_desc).
set(PROJECT_VER "0.3.0")

# The board, a directory in boards/: scripts/build.sh BOARD.
set(BOARD "tab5" CACHE STRING "board in boards/")
if(NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/boards/${BOARD}/board/CMakeLists.txt")
    message(FATAL_ERROR "no board '${BOARD}' in boards/")
endif()
set(EXTRA_COMPONENT_DIRS core "boards/${BOARD}/board")
set(SDKCONFIG_DEFAULTS "sdkconfig.defaults;boards/${BOARD}/sdkconfig.defaults")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# Each board pins its own components.
idf_build_set_property(DEPENDENCIES_LOCK "boards/${BOARD}/dependencies.lock")
project(move-display-${BOARD})
