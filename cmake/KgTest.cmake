# kg_add_test(<name> SOURCES <files...> [LIBRARIES <targets...>])
#
# One test program: exit code 0 = passed. tests/support/kg_test.h has the CHECK
# macros and KG_GOLDEN_DIR is the folder of the reference data. The label is the
# folder of the test: "ctest --preset ucrt64 -L module2_desktop" runs one module.
function(kg_add_test name)
    cmake_parse_arguments(ARG "" "" "SOURCES;LIBRARIES" ${ARGN})
    add_executable(${name} ${ARG_SOURCES})
    target_link_libraries(${name} PRIVATE kg_compile_options ${ARG_LIBRARIES})
    target_include_directories(${name} PRIVATE ${CMAKE_SOURCE_DIR}/tests/support)
    target_compile_definitions(${name} PRIVATE
        KG_GOLDEN_DIR="${CMAKE_SOURCE_DIR}/tests/golden")
    add_test(NAME ${name} COMMAND ${name})
    list(GET ARG_SOURCES 0 source)
    get_filename_component(source ${source} ABSOLUTE)
    get_filename_component(folder ${source} DIRECTORY)
    get_filename_component(folder ${folder} NAME)
    set_tests_properties(${name} PROPERTIES LABELS ${folder})
endfunction()
