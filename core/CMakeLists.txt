# libkg: the project's calculations in C11, using only libc and libm.
file(GLOB KG_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c)

# Static library for the C and C++ programs.
add_library(kg STATIC ${KG_SOURCES})
target_include_directories(kg PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(kg PRIVATE kg_compile_options)

# Shared library for the temporary Python bridge (shared/libkg.py).
add_library(kg_shared SHARED ${KG_SOURCES})
target_include_directories(kg_shared PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(kg_shared PRIVATE kg_compile_options)
set_target_properties(kg_shared PROPERTIES PREFIX "lib" OUTPUT_NAME "kg")
if(MINGW)
    # Python loads the DLL without the MSYS2 folder on PATH.
    target_link_options(kg_shared PRIVATE -static-libgcc)
endif()

if(UNIX)
    target_link_libraries(kg PUBLIC m)
    target_link_libraries(kg_shared PUBLIC m)
endif()
