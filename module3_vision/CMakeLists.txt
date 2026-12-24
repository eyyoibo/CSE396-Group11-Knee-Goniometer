# Module 3: camera pipeline (C++17, OpenCV, MediaPipe C API).
#
#   kg_vision_api   the contract, include/kg_vision/pose_stream.hpp
#   kg_vision_fake  a PoseStream without a camera, for its users and tests
#   kg_vision_core  everything that needs no OpenCV (C11): the MediaPipe loader
#   kg_vision       TODO(vision): the real pipeline; it implements
#                   make_pose_stream() and list_cameras() and links
#                   kg_vision_api, kg and OpenCV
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

# analyze_camera_run reads the image quality of an older run from its video.
# Without OpenCV it reports "no sharpness / brightness data" for such a run.
find_package(OpenCV QUIET COMPONENTS core imgproc videoio)
if(OpenCV_FOUND)
    add_library(kg_video_quality STATIC src/video_quality.cpp)
    target_include_directories(kg_video_quality PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_include_directories(kg_video_quality SYSTEM PRIVATE ${OpenCV_INCLUDE_DIRS})
    target_link_libraries(kg_video_quality PRIVATE kg_compile_options ${OpenCV_LIBS})
    target_compile_definitions(analyze_camera_run PRIVATE KG_HAVE_OPENCV)
    target_link_libraries(analyze_camera_run PRIVATE kg_video_quality)
endif()
