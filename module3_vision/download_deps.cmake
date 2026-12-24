# Downloads what the camera pipeline needs at run time and may not be stored in
# the repository, into module3_vision/runtime/ (git-ignored):
#
#   libmediapipe.dll / .so      MediaPipe 0.10.35, from the official Python wheel
#   pose_landmarker_full.task   the pose model
#   opencv_msmf/                Windows: source of OpenCV's Media Foundation
#                               backend, which the MSYS2 package lacks
#
# Usage, from any folder:
#
#   cmake -P module3_vision/download_deps.cmake
#   cmake -DVARIANT=lite -P module3_vision/download_deps.cmake    (or heavy)
#
# Every file has a fixed version and is refused unless its SHA-256 matches. A
# file that is already there with the right content is not downloaded again.
# Licences: docs/porting/vision_mobile.md.
cmake_minimum_required(VERSION 3.21)

set(DEST ${CMAKE_CURRENT_LIST_DIR}/runtime)
set(PYPI https://files.pythonhosted.org/packages)
set(MODELS https://storage.googleapis.com/mediapipe-models/pose_landmarker)
set(OPENCV https://raw.githubusercontent.com/opencv/opencv/5.1.0)

if(NOT DEFINED VARIANT)
    set(VARIANT full)
endif()

# fetch(<url> <file> <sha256>)
function(fetch url file sha256)
    get_filename_component(name ${file} NAME)
    if(EXISTS ${file})
        file(SHA256 ${file} present)
        if(present STREQUAL sha256)
            message(STATUS "Already present: ${name}")
            return()
        endif()
    endif()
    message(STATUS "Downloading ${url}")
    set(part ${file}.part)
    file(DOWNLOAD ${url} ${part} TLS_VERIFY ON STATUS status INACTIVITY_TIMEOUT 60)
    list(GET status 0 code)
    list(GET status 1 text)
    if(NOT code EQUAL 0)
        file(REMOVE ${part})
        message(FATAL_ERROR "Download of ${name} failed: ${text}")
    endif()
    file(SHA256 ${part} actual)
    if(NOT actual STREQUAL sha256)
        file(REMOVE ${part})
        message(FATAL_ERROR "${name} is not the expected file and was deleted.\n"
                            "  expected SHA-256 ${sha256}\n  got              ${actual}")
    endif()
    file(RENAME ${part} ${file})
endfunction()

# ------------------------------------------------------------ MediaPipe library
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
    set(library libmediapipe.dll)
    set(library_sha256 aa8e6c1b618c30cd3a6ad584dee1b2f2c99c3f3025d683bada36e1566d9092b7)
    set(wheel 5b/f6/763477e9aeed98accc984ed6ee3f11a21a0c5fd1d1c6586b8d07067748ff/mediapipe-0.10.35-py3-none-win_amd64.whl)
    set(wheel_sha256 b08f001cf3c3cd0d88d9ed68f3368dc8a4913f568281a93117f083115aa672ba)
elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
    set(library libmediapipe.so)
    set(library_sha256 7ba887d5e09d87440b3713816ec02897d6a849eadf2325c9aabe3707cbdac86b)
    set(wheel 32/8f/1bc57dbc9b7b03c8f875aac23380ec57e9002cc02fe6720045fb263f3966/mediapipe-0.10.35-py3-none-manylinux_2_28_x86_64.whl)
    set(wheel_sha256 db9a579df48cffe9570cd3e93f6a5d2dd089a1103b846c60c5b5de8a21c38db0)
else()
    message(FATAL_ERROR "No MediaPipe library is known for ${CMAKE_HOST_SYSTEM_NAME}.")
endif()

file(MAKE_DIRECTORY ${DEST})
set(present "")
if(EXISTS ${DEST}/${library})
    file(SHA256 ${DEST}/${library} present)
endif()
if(present STREQUAL library_sha256)
    message(STATUS "Already present: ${library}")
else()
    set(archive ${DEST}/mediapipe.whl)
    set(unpacked ${DEST}/unpacked)
    fetch(${PYPI}/${wheel} ${archive} ${wheel_sha256})
    file(ARCHIVE_EXTRACT INPUT ${archive} DESTINATION ${unpacked}
         PATTERNS mediapipe/tasks/c/${library})
    file(SHA256 ${unpacked}/mediapipe/tasks/c/${library} present)
    if(NOT present STREQUAL library_sha256)
        message(FATAL_ERROR "Unexpected ${library} in the MediaPipe wheel: SHA-256 ${present}")
    endif()
    file(RENAME ${unpacked}/mediapipe/tasks/c/${library} ${DEST}/${library})
    file(REMOVE_RECURSE ${unpacked})
    file(REMOVE ${archive})
endif()

# ------------------------------------------------------------------- pose model
# The numbered version "1" on the server is another file than "latest", which the
# project uses; ?generation= pins the exact copy.
if(VARIANT STREQUAL "full")
    set(generation 1682642787774579)
    set(model_sha256 4eaa5eb7a98365221087693fcc286334cf0858e2eb6e15b506aa4a7ecdcec4ad)
elseif(VARIANT STREQUAL "lite")
    set(generation 1682624738331272)
    set(model_sha256 59929e1d1ee95287735ddd833b19cf4ac46d29bc7afddbbf6753c459690d574a)
elseif(VARIANT STREQUAL "heavy")
    set(generation 1682642785588631)
    set(model_sha256 64437af838a65d18e5ba7a0d39b465540069bc8aae8308de3e318aad31fcbc7b)
else()
    message(FATAL_ERROR "VARIANT must be lite, full or heavy.")
endif()
set(model pose_landmarker_${VARIANT})
fetch("${MODELS}/${model}/float16/latest/${model}.task?generation=${generation}"
      ${DEST}/${model}.task ${model_sha256})

# --------------------------------------------- OpenCV's Media Foundation backend
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
    foreach(entry
        "modules/videoio/src/cap_msmf.cpp|d590c366e8ec2a3f8f39cb662bf6016358d5163f4bd9442a744f6fee6cb64236"
        "modules/videoio/src/precomp.hpp|e5aaf7f75dc72fde7daf37a4208ac786996cb92c6af76c1de5dbc18500d009ad"
        "modules/videoio/src/cap_interface.hpp|2ea1bba69b2465ad93c7da4f5cae01f0dd68a5e4d615680be4f96d88e3e7949b"
        "modules/videoio/src/plugin_capture_api.hpp|e29257d068449d65c5efae3c2e5dbadd41a69afb74ff6f146ad5848446347e75"
        "modules/videoio/src/plugin_writer_api.hpp|3c075a5da3fa66cb954b9eaa164e1b1b9fe0af7ef19ac426dfe1ad212658274c"
        "modules/videoio/include/opencv2/videoio/utils.private.hpp|fae0721a70815121d7a1a124108a3314a14aa344376c7d95608f9f916ccc73a3"
        "modules/core/include/opencv2/core/utils/configuration.private.hpp|ee1ad185d4500def5c9b2de6c202128d2b39bbfc30235d311817776e4203f375"
        "modules/core/include/opencv2/core/llapi/llapi.h|6e88f44979ceabf8e93ce3a0ed7dc89d72ebe09728bb8c3f78ea6ac2e823afdf"
        "LICENSE|cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30")
        string(REPLACE "|" ";" entry ${entry})
        list(GET entry 0 path)
        list(GET entry 1 sha256)
        get_filename_component(folder ${DEST}/opencv_msmf/${path} DIRECTORY)
        file(MAKE_DIRECTORY ${folder})
        fetch(${OPENCV}/${path} ${DEST}/opencv_msmf/${path} ${sha256})
    endforeach()
endif()

message(STATUS "Ready: ${DEST}")
