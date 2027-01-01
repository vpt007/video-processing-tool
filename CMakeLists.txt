cmake_minimum_required(VERSION 3.16)
project(video_processing_tool LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(FFMPEG_ROOT "" CACHE PATH "FFmpeg development installation prefix")
set(GLFW_ROOT "" CACHE PATH "GLFW development installation prefix")

find_path(FFMPEG_INCLUDE_DIR libavformat/avformat.h HINTS "${FFMPEG_ROOT}" PATH_SUFFIXES include)
find_path(GLFW_INCLUDE_DIR GLFW/glfw3.h HINTS "${GLFW_ROOT}" PATH_SUFFIXES include)
find_library(GLFW_LIBRARY NAMES glfw3 glfw3dll glfw HINTS "${GLFW_ROOT}" PATH_SUFFIXES lib lib-mingw-w64)
foreach(name avformat avcodec avfilter avutil swscale swresample)
    find_library(${name}_LIBRARY NAMES ${name} HINTS "${FFMPEG_ROOT}" PATH_SUFFIXES lib)
    if(NOT ${name}_LIBRARY)
        message(FATAL_ERROR "Missing FFmpeg library: ${name}. Set FFMPEG_ROOT or CMAKE_PREFIX_PATH.")
    endif()
    list(APPEND FFMPEG_LIBRARIES "${${name}_LIBRARY}")
endforeach()
if(NOT FFMPEG_INCLUDE_DIR OR NOT GLFW_INCLUDE_DIR OR NOT GLFW_LIBRARY)
    message(FATAL_ERROR "FFmpeg and GLFW development packages are required. Set FFMPEG_ROOT and GLFW_ROOT.")
endif()

add_library(cimgui_unity STATIC src/cimgui_unity.cpp)
target_include_directories(cimgui_unity PUBLIC
    src/vendor/cimgui src/vendor/cimgui/imgui src/vendor/cimgui/imgui/backends
    "${GLFW_INCLUDE_DIR}")

add_executable(video-processing-tool src/main.c src/vendor/cJSON.c)
if(WIN32)
    set_target_properties(video-processing-tool PROPERTIES WIN32_EXECUTABLE TRUE)
endif()
target_include_directories(video-processing-tool PRIVATE
    src src/vendor src/vendor/cimgui "${GLFW_INCLUDE_DIR}" "${FFMPEG_INCLUDE_DIR}")
target_compile_definitions(video-processing-tool PRIVATE
    MINIAUDIO_IMPLEMENTATION VE_HW_ENABLE_DECODE CIMGUI_USE_GLFW CIMGUI_USE_OPENGL3)
target_link_libraries(video-processing-tool PRIVATE
    cimgui_unity "${GLFW_LIBRARY}" ${FFMPEG_LIBRARIES} pthread m)
if(WIN32)
    target_link_libraries(video-processing-tool PRIVATE
        opengl32 gdi32 dwmapi comdlg32 ole32 shell32 uuid winmm ws2_32 shlwapi version imm32 user32)
endif()

enable_testing()
add_executable(test_ve tests/test_ve.c src/ve/ve_dsl.c src/ve/ve_ops.c src/ve/ve_plan.c)
target_include_directories(test_ve PRIVATE src)
target_link_libraries(test_ve PRIVATE m)
add_test(NAME ve_unit_tests COMMAND test_ve)

option(VPT_EXPORT_TESTS "Build export integration tests (requires ffmpeg on PATH)" OFF)
if(VPT_EXPORT_TESTS)
    find_program(FFMPEG_EXECUTABLE ffmpeg HINTS "${FFMPEG_ROOT}" PATH_SUFFIXES bin)
    if(NOT FFMPEG_EXECUTABLE)
        message(FATAL_ERROR "ffmpeg executable required for export tests")
    endif()
    add_executable(test_export tests/test_export.c src/ve/ve_exec.c src/ve/ve_ops.c)
    target_compile_definitions(test_export PRIVATE VE_WITH_LIBAV)
    target_include_directories(test_export PRIVATE src "${FFMPEG_INCLUDE_DIR}")
    target_link_libraries(test_export PRIVATE ${FFMPEG_LIBRARIES} m)
    get_filename_component(FFMPEG_BIN_DIR "${FFMPEG_EXECUTABLE}" DIRECTORY)
    add_test(NAME ve_export_tests COMMAND ${CMAKE_COMMAND}
        "-DFFMPEG=${FFMPEG_EXECUTABLE}"
        "-DTEST_EXE=$<TARGET_FILE:test_export>"
        "-DTEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/export-test"
        "-DRUNTIME_DIR=${FFMPEG_BIN_DIR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/export_test.cmake")
endif()
