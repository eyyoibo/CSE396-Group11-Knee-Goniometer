# Console tools. The tests of whole programs contain the tool itself, with main()
# renamed to tool_main(), and a simulated board instead of the serial port.
kg_add_test(test_bench_grade SOURCES test_bench_grade.c LIBRARIES kg_tools)
kg_add_test(test_options SOURCES test_options.c LIBRARIES kg_tools)
kg_add_test(test_serial_port SOURCES test_serial_port.c LIBRARIES kg_tools)

set(KG_TOOLS_DIR ${CMAKE_SOURCE_DIR}/tools)
kg_add_test(test_bench_test
    SOURCES test_bench_test.c fake_board.c ${KG_TOOLS_DIR}/bench_test.c LIBRARIES kg_tools)
kg_add_test(test_serial_monitor
    SOURCES test_serial_monitor.c fake_board.c ${KG_TOOLS_DIR}/serial_monitor.c
    LIBRARIES kg_tools)
kg_add_test(test_synthetic_generator
    SOURCES test_synthetic_generator.c ${KG_TOOLS_DIR}/synthetic_generator.c
    LIBRARIES kg_tools)
set_source_files_properties(
    ${KG_TOOLS_DIR}/bench_test.c ${KG_TOOLS_DIR}/serial_monitor.c
    ${KG_TOOLS_DIR}/synthetic_generator.c
    PROPERTIES COMPILE_DEFINITIONS main=tool_main)
