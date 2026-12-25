# Knee Goniometer - host programs (libkg, console tools, desktop app, vision).
#
# The ESP32 firmware is built by PlatformIO (module1_hardware_encoder/) and the
# phone app by Expo (module4_mobile_app/); neither uses this file.
#
#   Windows (MSYS2 UCRT64):  cmake --preset ucrt64 && cmake --build --preset ucrt64
#   Linux:                   cmake --preset linux  && cmake --build --preset linux
#   Tests:                   ctest --preset ucrt64   (or linux)
#
# New files in core/src, tools and tests/core are picked up automatically, so
# adding one does not need a change here.
cmake_minimum_required(VERSION 3.21)
project(KneeGoniometer LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Programs and DLLs share one folder, so they find each other on Windows.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

list(APPEND CMAKE_MODULE_PATH ${CMAKE_SOURCE_DIR}/cmake)
include(KgCompileOptions)
include(KgTest)

enable_testing()

add_subdirectory(core)
add_subdirectory(core/report)
add_subdirectory(tools)
add_subdirectory(module3_vision)
add_subdirectory(module2_desktop)
add_subdirectory(tests)
