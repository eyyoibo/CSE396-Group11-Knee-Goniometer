# Module 2 tests: test_<part>_<name>.c or .cpp uses the library of that part.
if(NOT TARGET kg_desktop_device)
    return()
endif()
# The Qt targets found in module2_desktop/ are not visible in this folder.
find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets Test)
foreach(part device plot session figure view3d movement app)
    file(GLOB sources CONFIGURE_DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/test_${part}_*.c
        ${CMAKE_CURRENT_SOURCE_DIR}/test_${part}_*.cpp)
    foreach(source IN LISTS sources)
        get_filename_component(name ${source} NAME_WE)
        kg_add_test(${name} SOURCES ${source} LIBRARIES kg_desktop_${part})
        if(part MATCHES "^(device|app)$")
            target_link_libraries(${name} PRIVATE kg_vision_fake)
        endif()
        if(part STREQUAL "app")
            target_link_libraries(${name} PRIVATE Qt6::Test)
        endif()
        target_compile_definitions(${name} PRIVATE
            KG_DESKTOP_ASSETS="${CMAKE_SOURCE_DIR}/module2_desktop/assets")
        set_tests_properties(${name} PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
    endforeach()
endforeach()
