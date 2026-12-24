# Module 3: camera pipeline (C++17, OpenCV, MediaPipe C API).
#
#   kg_vision_api   the contract, include/kg_vision/pose_stream.hpp
#   kg_vision_fake  a PoseStream without a camera, for its users and tests
#   kg_vision_core  everything that needs no OpenCV (C11): the MediaPipe loader
#   kg_vision       the real pipeline: make_pose_stream() and list_cameras()
#   live_pipeline   the program with its own window
#
# The last two need OpenCV and are left out with a message without it.
add_library(kg_vision_api INTERFACE)
target_include_directories(kg_vision_api INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)

find_package(Threads REQUIRED)
add_library(kg_vision_fake STATIC src/fake_pose_stream.cpp)
target_link_libraries(kg_vision_fake
    PUBLIC kg_vision_api
    PRIVATE kg_compile_options Threads::Threads)

# MediaPipe is loaded at run time; download_deps.cmake installs it.
add_library(kg_vision_core STATIC
    src/display_smoother.c
    src/leg_analysis.c
    src/panel_state.c
    src/pipeline_options.c
    src/pose_landmarker.c
    src/run_log.c
    src/runtime_files.c
    ${CMAKE_SOURCE_DIR}/tools/common/tool_util.c)
target_include_directories(kg_vision_core
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/tools/common)
target_link_libraries(kg_vision_core PUBLIC kg PRIVATE kg_compile_options ${CMAKE_DL_LIBS})

# 4.6 is the version of Ubuntu 24.04 and Debian 12.
find_package(OpenCV 4.6 QUIET COMPONENTS core imgproc videoio OPTIONAL_COMPONENTS highgui)
if(NOT OpenCV_FOUND)
    find_package(OpenCV 5 QUIET COMPONENTS core imgproc videoio OPTIONAL_COMPONENTS highgui)
endif()
if(NOT OpenCV_FOUND)
    message(STATUS "OpenCV not found: the camera pipeline (kg_vision) is not built")
    return()
endif()

add_library(kg_vision STATIC
    src/camera_capture.cpp
    src/camera_pose_stream.cpp
    src/frame_quality.cpp
    src/frame_view.cpp
    src/live_loop.cpp
    src/overlay.cpp
    src/pose_tracker.cpp
    src/side_panel.cpp
    src/video_quality.cpp
    src/video_recorder.cpp)
target_link_libraries(kg_vision
    PUBLIC kg_vision_api kg_vision_core opencv_core opencv_imgproc opencv_videoio
    PRIVATE kg_compile_options Threads::Threads)

# On Windows the program has a window of its own: see win32_window.h.
if(WIN32)
    add_executable(live_pipeline src/live_pipeline.cpp src/win32_window.c)
    target_link_libraries(live_pipeline PRIVATE kg_vision kg_compile_options gdi32 user32)
elseif(TARGET opencv_highgui)
    add_executable(live_pipeline src/live_pipeline.cpp)
    target_link_libraries(live_pipeline PRIVATE kg_vision kg_compile_options opencv_highgui)
endif()

# analyze_camera_run reads the image quality of an older run from its video.
# Without OpenCV it reports "no sharpness / brightness data" for such a run.
target_compile_definitions(analyze_camera_run PRIVATE KG_HAVE_OPENCV)
target_link_libraries(analyze_camera_run PRIVATE kg_vision)

# MSYS2's OpenCV has no Media Foundation backend, which some cameras need for
# their full frame rate. OpenCV loads it from a DLL next to the program; it is
# built here from OpenCV's own source, fetched by download_deps.cmake. Without
# it the cameras are opened through DirectShow.
set(KG_MSMF_SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/runtime/opencv_msmf/modules)
if(MINGW AND OpenCV_VERSION VERSION_EQUAL 5.1.0
   AND EXISTS ${KG_MSMF_SOURCE}/videoio/src/cap_msmf.cpp)
    file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/msmf/cvconfig.h "/* set by the definitions */\n")
    add_library(kg_opencv_msmf MODULE ${KG_MSMF_SOURCE}/videoio/src/cap_msmf.cpp)
    set_target_properties(kg_opencv_msmf PROPERTIES
        PREFIX "" OUTPUT_NAME opencv_videoio_msmf510_64)
    target_include_directories(kg_opencv_msmf PRIVATE
        ${CMAKE_CURRENT_BINARY_DIR}/msmf ${KG_MSMF_SOURCE}/videoio/src
        ${KG_MSMF_SOURCE}/videoio/include ${KG_MSMF_SOURCE}/core/include)
    target_compile_definitions(kg_opencv_msmf PRIVATE
        BUILD_PLUGIN __OPENCV_BUILD HAVE_MSMF NDEBUG _WIN32_WINNT=0x0A00 WINVER=0x0A00)
    target_compile_options(kg_opencv_msmf PRIVATE
        -w -include ${CMAKE_CURRENT_SOURCE_DIR}/src/mingw_msmf_compat.h)
    target_link_libraries(kg_opencv_msmf PRIVATE opencv_core opencv_imgproc opencv_videoio
        mfplat mf mfuuid strmiids mfreadwrite dxgi shlwapi ole32 oleaut32 propsys uuid)
elseif(MINGW)
    message(STATUS "Media Foundation backend not built: cameras use DirectShow. "
                   "Get it with: cmake -P module3_vision/download_deps.cmake")
endif()
