# kg_report: the exported reports as text and as an Excel workbook, in C11.
#
# Apart from libkg because it allocates memory and needs libxlsxwriter; the
# firmware uses neither. The phone app compiles the same files with the Android
# NDK and as WebAssembly (module4_mobile_app/modules/knee-goniometer).
find_path(XLSXWRITER_INCLUDE_DIR xlsxwriter.h)
find_library(XLSXWRITER_LIBRARY xlsxwriter)
if(NOT XLSXWRITER_INCLUDE_DIR OR NOT XLSXWRITER_LIBRARY)
    message(STATUS "libxlsxwriter not found: kg_report and the desktop program are not built")
    return()
endif()

file(GLOB KG_REPORT_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c)
add_library(kg_report STATIC ${KG_REPORT_SOURCES})
target_include_directories(kg_report PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_include_directories(kg_report SYSTEM PRIVATE ${XLSXWRITER_INCLUDE_DIR})
target_link_libraries(kg_report PUBLIC kg ${XLSXWRITER_LIBRARY} PRIVATE kg_compile_options)
