# Console tools (C11). Every tools/<name>.c becomes one program; code used by
# more than one tool goes to tools/common/.
file(GLOB KG_TOOL_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.c)
file(GLOB KG_TOOL_COMMON CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/common/*.c)

foreach(source IN LISTS KG_TOOL_SOURCES)
    get_filename_component(name ${source} NAME_WE)
    add_executable(${name} ${source} ${KG_TOOL_COMMON})
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/common)
    target_link_libraries(${name} PRIVATE kg kg_compile_options)
endforeach()
