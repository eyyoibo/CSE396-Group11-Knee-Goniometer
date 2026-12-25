# Module 2: desktop application (C++17, Qt 6 Widgets; C11 where no Qt is needed).
#
#   kg_desktop_device    serial link, simulated board, camera thread
#   kg_desktop_plot      the chart widget, also used for the exported pictures
#   kg_desktop_session   profiles, recordings and exports
#   kg_desktop_figure    the 2D figure
#   kg_desktop_view3d    the 3D figure (OpenGL)
#   kg_desktop_movement  movements to copy, with a score
#   knee_goniometer      the program
#
# Every .c and .cpp file in src/<part>/ belongs to that part.
find_package(Qt6 6.4 QUIET COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets)
if(NOT Qt6_FOUND)
    message(STATUS "Qt 6 not found: the desktop application is not built")
    return()
endif()
find_path(XLSXWRITER_INCLUDE_DIR xlsxwriter.h)
find_library(XLSXWRITER_LIBRARY xlsxwriter)
if(NOT XLSXWRITER_INCLUDE_DIR OR NOT XLSXWRITER_LIBRARY)
    message(STATUS "libxlsxwriter not found: the desktop application is not built")
    return()
endif()

function(kg_desktop_part name)
    cmake_parse_arguments(ARG "" "" "LIBRARIES" ${ARGN})
    file(GLOB sources CONFIGURE_DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/src/${name}/*.c
        ${CMAKE_CURRENT_SOURCE_DIR}/src/${name}/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/${name}/*.hpp)
    if(NOT sources)
        return()
    endif()
    add_library(kg_desktop_${name} STATIC ${sources})
    set_target_properties(kg_desktop_${name} PROPERTIES AUTOMOC ON)
    target_include_directories(kg_desktop_${name} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(kg_desktop_${name}
        PUBLIC kg Qt6::Core Qt6::Gui Qt6::Widgets ${ARG_LIBRARIES}
        PRIVATE kg_compile_options)
endfunction()

kg_desktop_part(device LIBRARIES kg_tools kg_vision_api)
kg_desktop_part(plot)
kg_desktop_part(session LIBRARIES kg_desktop_plot ${XLSXWRITER_LIBRARY})
kg_desktop_part(figure)
kg_desktop_part(view3d LIBRARIES Qt6::OpenGL Qt6::OpenGLWidgets)
if(TARGET kg_desktop_view3d AND TARGET kg_desktop_figure)
    kg_desktop_part(movement LIBRARIES kg_desktop_plot kg_desktop_view3d kg_desktop_figure)
endif()
if(TARGET kg_desktop_session)
    target_include_directories(kg_desktop_session SYSTEM PRIVATE ${XLSXWRITER_INCLUDE_DIR})
endif()

# The window. It needs every part above and the camera (OpenCV).
foreach(part device plot session figure view3d movement)
    if(NOT TARGET kg_desktop_${part})
        message(STATUS "kg_desktop_${part} is missing: the desktop program is not built")
        return()
    endif()
endforeach()
kg_desktop_part(app LIBRARIES kg_desktop_device kg_desktop_plot kg_desktop_session
    kg_desktop_figure kg_desktop_view3d kg_desktop_movement)
get_target_property(app_sources kg_desktop_app SOURCES)
list(FILTER app_sources EXCLUDE REGEX "/main\\.cpp$")
set_target_properties(kg_desktop_app PROPERTIES SOURCES "${app_sources}")

if(NOT TARGET kg_vision)
    message(STATUS "OpenCV not found: the desktop program is not built")
    return()
endif()
add_executable(knee_goniometer src/app/main.cpp)
target_link_libraries(knee_goniometer PRIVATE kg_desktop_app kg_vision kg_compile_options)
qt_add_resources(knee_goniometer character PREFIX "/" BASE assets FILES assets/character.kgm)
set_target_properties(knee_goniometer PROPERTIES WIN32_EXECUTABLE ON)
