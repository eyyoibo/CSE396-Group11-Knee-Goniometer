# The reports of core/report as an Android library, libkgreport.so.
#
# Run by Gradle with the Android NDK, which has zlib. libxlsxwriter (BSD licence)
# is fetched in a fixed version and works in memory here, without files.
cmake_minimum_required(VERSION 3.22)
project(kgreport LANGUAGES C)

include(FetchContent)
FetchContent_Declare(libxlsxwriter
    URL https://github.com/jmcnamara/libxlsxwriter/archive/refs/tags/v1.2.5.tar.gz
    URL_HASH SHA256=41b7d307d7b579dada6a007b97b0b74d2e3068e1cf3f8b4a7774421873477215
    SOURCE_SUBDIR none) # its own CMakeLists.txt is not used
FetchContent_MakeAvailable(libxlsxwriter)

file(GLOB XLSX_SOURCES ${libxlsxwriter_SOURCE_DIR}/src/*.c)
add_library(xlsxwriter STATIC ${XLSX_SOURCES}
    ${libxlsxwriter_SOURCE_DIR}/third_party/minizip/ioapi.c
    ${libxlsxwriter_SOURCE_DIR}/third_party/minizip/zip.c
    ${libxlsxwriter_SOURCE_DIR}/third_party/md5/md5.c)
target_include_directories(xlsxwriter
    PUBLIC ${libxlsxwriter_SOURCE_DIR}/include
    PRIVATE ${libxlsxwriter_SOURCE_DIR}/third_party/minizip)
target_compile_definitions(xlsxwriter PRIVATE USE_FMEMOPEN USE_STANDARD_TMPFILE NOCRYPT)
target_compile_options(xlsxwriter PRIVATE -w -fvisibility=hidden -ffunction-sections)
set_target_properties(xlsxwriter PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(xlsxwriter PUBLIC z)

get_filename_component(KG_CORE ${CMAKE_CURRENT_SOURCE_DIR}/../../../../core ABSOLUTE)
file(GLOB KG_SOURCES CONFIGURE_DEPENDS ${KG_CORE}/src/*.c ${KG_CORE}/report/src/*.c)
add_library(kgreport SHARED ${KG_SOURCES} session_report_jni.c)
set_target_properties(kgreport PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(kgreport PRIVATE ${KG_CORE}/include ${KG_CORE}/report/include)
target_compile_options(kgreport PRIVATE
    -Wall -Wextra -Werror -ffp-contract=off -fvisibility=hidden -ffunction-sections)
target_link_options(kgreport PRIVATE -Wl,--gc-sections)
target_link_libraries(kgreport PRIVATE xlsxwriter m)
