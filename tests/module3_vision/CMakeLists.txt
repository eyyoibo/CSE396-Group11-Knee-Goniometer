# Module 3 tests.
kg_add_test(test_fake_pose_stream
    SOURCES test_fake_pose_stream.cpp
    LIBRARIES kg_vision_fake)

# The part of the pipeline that needs no OpenCV.
foreach(name pose_landmarker leg_analysis display_smoother panel_state run_log)
    kg_add_test(test_${name} SOURCES test_${name}.c LIBRARIES kg_vision_core)
    target_include_directories(test_${name} PRIVATE ${CMAKE_SOURCE_DIR}/tests/core)
endforeach()

# The part with OpenCV, with fake cameras and a fake pose detection.
if(TARGET kg_vision)
    foreach(name camera_capture drawing live_loop)
        kg_add_test(test_${name} SOURCES test_${name}.cpp LIBRARIES kg_vision)
    endforeach()
endif()

# Camera analysis tools (tools/analyze_static_holds.c, tools/analyze_camera_run.c).
set(KG_TOOLS_COMMON ${CMAKE_SOURCE_DIR}/tools/common)
kg_add_test(test_static_holds
    SOURCES test_static_holds.c
            ${KG_TOOLS_COMMON}/static_holds.c ${KG_TOOLS_COMMON}/holds_plot.c
            ${KG_TOOLS_COMMON}/png_canvas.c ${KG_TOOLS_COMMON}/tool_util.c
    LIBRARIES kg)
kg_add_test(test_camera_run
    SOURCES test_camera_run.c
            ${KG_TOOLS_COMMON}/camera_run.c ${KG_TOOLS_COMMON}/json_reader.c
            ${KG_TOOLS_COMMON}/tool_util.c
    LIBRARIES kg)
target_include_directories(test_static_holds PRIVATE ${KG_TOOLS_COMMON})
target_include_directories(test_camera_run PRIVATE ${KG_TOOLS_COMMON})
