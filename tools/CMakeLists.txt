# Console tools (C11). Every tools/<name>.c becomes one program; code used by
# more than one tool, or by its tests, goes to tools/common/ (library kg_tools).
file(GLOB KG_TOOL_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.c)
file(GLOB KG_TOOL_COMMON CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/common/*.c)

set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)

add_library(kg_tools STATIC ${KG_TOOL_COMMON})
target_include_directories(kg_tools PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/common)
target_link_libraries(kg_tools PUBLIC kg Threads::Threads PRIVATE kg_compile_options)
if(WIN32)
    target_link_libraries(kg_tools PUBLIC setupapi ws2_32)
endif()

foreach(source IN LISTS KG_TOOL_SOURCES)
    get_filename_component(name ${source} NAME_WE)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE kg_tools kg_compile_options)
    if(MINGW)
        # The programs start without the MSYS2 folder on PATH.
        target_link_options(${name} PRIVATE -static)
    endif()
endforeach()
