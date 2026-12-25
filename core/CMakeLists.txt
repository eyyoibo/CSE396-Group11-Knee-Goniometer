# libkg: the project's calculations in C11, using only libc and libm.
file(GLOB KG_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c)

# Static library for the C and C++ programs.
add_library(kg STATIC ${KG_SOURCES})
target_include_directories(kg PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(kg PRIVATE kg_compile_options)

if(UNIX)
    target_link_libraries(kg PUBLIC m)
endif()
