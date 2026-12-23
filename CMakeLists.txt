# The following lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)

option(WALL_E_WIFI_AB_FORCE_NONE "Disable Wi-Fi modem sleep on the WALL-E V1.1 build" ON)
option(LEFT_PAIR_TEST "Build the WALL-E V1.1 left-pair bench firmware" OFF)
option(FOUR_WHEEL_DRIVE "Enable the WALL-E V1.1 powered remote" OFF)
option(DIRECT_PULSE_TEST "Apply the selected PWM immediately in the WALL-E bench pulse mode" OFF)
if(DIRECT_PULSE_TEST AND NOT FOUR_WHEEL_DRIVE)
    message(FATAL_ERROR "DIRECT_PULSE_TEST requires FOUR_WHEEL_DRIVE")
endif()
if(LEFT_PAIR_TEST AND FOUR_WHEEL_DRIVE)
    message(FATAL_ERROR "Choose one WALL-E drive mode")
endif()

# Project-local Windows command-line length compatibility.
if(CMAKE_HOST_WIN32)
    set(CMAKE_NINJA_FORCE_RESPONSE_FILE ON CACHE BOOL "Use Ninja response files" FORCE)
endif()

# Add this line to disable the specific warning
add_compile_options(-Wno-missing-field-initializers)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# "Trim" the build. Include the minimal set of components, main, and anything it depends on.
idf_build_set_property(MINIMAL_BUILD ON)

set(PROJECT_VER "2.5.2")
project(xiaozhi)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/wall_e_lvgl_oom.cmake")
