# Module 1: the firmware's packet and angle maths, plus its config.h.
kg_add_test(test_packet_core
    SOURCES module1_hardware_encoder/test_packet_core.c
    LIBRARIES kg)
target_include_directories(test_packet_core PRIVATE
    ${CMAKE_SOURCE_DIR}/module1_hardware_encoder/include)

# libkg: every tests/core/test_<name>.c is one program.
file(GLOB KG_CORE_TESTS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/core/test_*.c)
foreach(source IN LISTS KG_CORE_TESTS)
    get_filename_component(name ${source} NAME_WE)
    kg_add_test(${name} SOURCES ${source} LIBRARIES kg)
endforeach()

# The reports: every tests/report/test_<name>.c is one program.
if(TARGET kg_report)
    file(GLOB KG_REPORT_TESTS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/report/test_*.c)
    foreach(source IN LISTS KG_REPORT_TESTS)
        get_filename_component(name ${source} NAME_WE)
        kg_add_test(${name} SOURCES ${source} LIBRARIES kg_report)
    endforeach()
endif()

add_subdirectory(tools)
add_subdirectory(module3_vision)
add_subdirectory(module2_desktop)
