cmake_minimum_required(VERSION 3.25)
project(iDeskRemote VERSION 0.1.0 LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "iDeskRemote targets Windows 10/11 x64 only")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Static CRT: the exe needs no VC++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# The video core is built from ./upstream by scripts/build.ps1 before this project.
set(IDESK_UPSTREAM "${CMAKE_SOURCE_DIR}/upstream" CACHE PATH "iPhoneMirror source tree")
set(IDESK_CORE_BIN "${CMAKE_SOURCE_DIR}/build/upstream/src/Core/Release" CACHE PATH
    "Directory holding iPhoneMirror.Core.dll/.lib")

set(IDESK_COMMON_OPTIONS /W4 /permissive- /utf-8 /EHsc)
set(IDESK_COMMON_DEFINES UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)

# Pure input logic (no Win32 windowing, no device): shared by the app and its tests.
add_library(idesk_input STATIC
    app/keymap.cpp
    app/keynames.cpp
    app/pointer.cpp
    app/touch_queue.cpp)
target_include_directories(idesk_input PUBLIC app)
target_compile_options(idesk_input PRIVATE ${IDESK_COMMON_OPTIONS})
target_compile_definitions(idesk_input PRIVATE ${IDESK_COMMON_DEFINES})

add_executable(iDeskRemote WIN32
    app/main.cpp
    app/bridge.cpp
    app/gamepad.cpp
    app/overlay.cpp
    app/config.cpp
    app/ui.cpp
    app/image.cpp
    app/screenshot.cpp
    app/app.rc
    app/app.manifest)
# The icon and logo are embedded by app.rc; rebuild when the artwork changes.
set_source_files_properties(app/app.rc PROPERTIES OBJECT_DEPENDS
    "${CMAKE_SOURCE_DIR}/app/assets/app.ico;${CMAKE_SOURCE_DIR}/app/assets/logo.png")
target_compile_options(iDeskRemote PRIVATE ${IDESK_COMMON_OPTIONS})
target_compile_definitions(iDeskRemote PRIVATE ${IDESK_COMMON_DEFINES})
target_include_directories(iDeskRemote PRIVATE "${IDESK_UPSTREAM}/src/Core/include")
target_link_libraries(iDeskRemote PRIVATE idesk_input
    "${IDESK_CORE_BIN}/iPhoneMirror.Core.lib" user32 gdi32 gdiplus msimg32 winmm shell32 ole32 windowscodecs dwmapi comdlg32)

# Ship the core and its runtime DLLs beside the exe.
add_custom_command(TARGET iDeskRemote POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${IDESK_CORE_BIN}/iPhoneMirror.Core.dll"
        "${IDESK_CORE_BIN}/libusb-1.0.dll"
        $<TARGET_FILE_DIR:iDeskRemote>
    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
        "${IDESK_CORE_BIN}/Wireless" $<TARGET_FILE_DIR:iDeskRemote>/Wireless)

enable_testing()
add_executable(idesk_input_tests tests/input_tests.cpp)
target_compile_options(idesk_input_tests PRIVATE ${IDESK_COMMON_OPTIONS})
target_compile_definitions(idesk_input_tests PRIVATE ${IDESK_COMMON_DEFINES})
target_link_libraries(idesk_input_tests PRIVATE idesk_input)
add_test(NAME input_tests COMMAND idesk_input_tests)

# The SPS rewrite lives in the vendored core; test it here without a device.
add_executable(h264_tests tests/h264_tests.cpp "${IDESK_UPSTREAM}/src/Core/src/Media/H264.cpp")
target_include_directories(h264_tests PRIVATE "${IDESK_UPSTREAM}/src/Core/src")
target_compile_options(h264_tests PRIVATE ${IDESK_COMMON_OPTIONS})
add_test(NAME h264_tests COMMAND h264_tests)

# Draws the control panel off-screen into a PNG (no window is shown).
add_executable(ui_snapshot tests/ui_snapshot.cpp app/ui.cpp app/image.cpp app/screenshot.cpp app/app.rc)
target_include_directories(ui_snapshot PRIVATE app)
target_compile_options(ui_snapshot PRIVATE ${IDESK_COMMON_OPTIONS})
target_compile_definitions(ui_snapshot PRIVATE ${IDESK_COMMON_DEFINES})
target_link_libraries(ui_snapshot PRIVATE user32 gdi32 gdiplus msimg32 shell32 ole32 windowscodecs)

# Pipe-protocol check against a fake bridge; scripts/build.ps1 runs it when the
# bridge virtualenv exists.
add_executable(bridge_smoke tests/bridge_smoke.cpp app/bridge.cpp app/config.cpp)
target_compile_options(bridge_smoke PRIVATE ${IDESK_COMMON_OPTIONS})
target_compile_definitions(bridge_smoke PRIVATE ${IDESK_COMMON_DEFINES})
target_link_libraries(bridge_smoke PRIVATE idesk_input)
