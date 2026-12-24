# kg_add_test(<name> SOURCES <files...> [LIBRARIES <targets...>])
#
# One test program: exit code 0 = passed. tests/support/kg_test.h has the CHECK
# macros and KG_GOLDEN_DIR is the folder of the reference data.
function(kg_add_test name)
    cmake_parse_arguments(ARG "" "" "SOURCES;LIBRARIES" ${ARGN})
    add_executable(${name} ${ARG_SOURCES})
    target_link_libraries(${name} PRIVATE kg_compile_options ${ARG_LIBRARIES})
    target_include_directories(${name} PRIVATE ${CMAKE_SOURCE_DIR}/tests/support)
    target_compile_definitions(${name} PRIVATE
        KG_GOLDEN_DIR="${CMAKE_SOURCE_DIR}/tests/golden")
    add_test(NAME ${name} COMMAND ${name})
endfunction()
