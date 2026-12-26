# libkg and the app's C layer as one Android library, libkgmobile.so.
#
# Not part of the project's root CMakeLists.txt: Gradle runs this file with the
# Android NDK. The options are those of cmake/KgCompileOptions.cmake.
cmake_minimum_required(VERSION 3.22)
project(kgmobile LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

get_filename_component(KG_CORE ${CMAKE_CURRENT_SOURCE_DIR}/../../../../core ABSOLUTE)
get_filename_component(KG_MOBILE ${CMAKE_CURRENT_SOURCE_DIR}/../cpp ABSOLUTE)
file(GLOB KG_SOURCES CONFIGURE_DEPENDS ${KG_CORE}/src/*.c)

add_library(kgmobile SHARED ${KG_SOURCES}
    ${KG_MOBILE}/kg_mobile.c
    ${KG_MOBILE}/kg_mobile_board.c
    ${KG_MOBILE}/kg_mobile_body.c
    ${KG_MOBILE}/kg_mobile_movement.c
    ${KG_MOBILE}/kg_mobile_jni.c)
target_include_directories(kgmobile PRIVATE ${KG_CORE}/include ${KG_MOBILE})
# No fused multiply-add: ARM must give the same results as the computers.
target_compile_options(kgmobile PRIVATE
    -Wall -Wextra -Werror -ffp-contract=off -fvisibility=hidden -ffunction-sections)
target_link_options(kgmobile PRIVATE -Wl,--gc-sections)
target_link_libraries(kgmobile PRIVATE m)
