cmake_minimum_required(VERSION 3.25)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" version LIMIT_COUNT 1)
project(AppRecorder VERSION ${version} LANGUAGES CXX RC)

if(NOT MSVC OR NOT CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "x64")
  message(FATAL_ERROR "AppRecorder needs the 64-bit compiler of Visual Studio. Run build.bat, or open the x64 Native Tools prompt.")
endif()

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS VERSION)
configure_file(src/version.h.in generated/version.h @ONLY)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/bin")

add_library(engine STATIC
  src/core/files.cpp src/core/json.cpp src/core/options.cpp src/core/process.cpp src/core/settings.cpp src/core/text.cpp
  src/core/values.cpp src/core/window_list.cpp
  src/capture/image.cpp src/capture/scene.cpp src/capture/window_capture.cpp
  src/audio/audio_track.cpp src/audio/process_loopback.cpp
  src/encode/compress.cpp src/encode/frame_reader.cpp src/encode/media.cpp src/encode/mp4_writer.cpp
  src/tools/analyze.cpp src/tools/contact_sheet.cpp src/tools/screenshot.cpp src/tools/sheet_spec.cpp src/tools/test_window.cpp
  src/session/launcher.cpp src/session/record_options.cpp src/session/recorder.cpp src/session/session_store.cpp src/session/shutdown_guard.cpp
  src/gui/gui_settings.cpp src/gui/layout.cpp)
target_include_directories(engine PUBLIC src "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_definitions(engine PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00 NTDDI_VERSION=0x0A000010
  WINRT_NO_SOURCE_LOCATION)  # it would put the paths of the build PC into the programs
target_compile_options(engine PUBLIC $<$<COMPILE_LANGUAGE:CXX>:/W4 /utf-8 /permissive- /EHsc>)
target_link_libraries(engine PUBLIC
  windowsapp d3d11 dxgi dwmapi mmdevapi mfplat mfreadwrite mfuuid windowscodecs winmm gdi32 user32 shell32 ole32 oleaut32 advapi32)
target_precompile_headers(engine PRIVATE src/core/win.h)

add_executable(AppRecorder src/cli/main.cpp src/cli/commands.cpp src/cli/app.rc src/app.manifest)
target_link_libraries(AppRecorder PRIVATE engine)

add_executable(AppRecorderGui WIN32
  src/gui/main.cpp src/gui/main_window.cpp src/gui/view.cpp src/gui/preview_worker.cpp src/gui/advanced_dialog.cpp src/gui/app.rc src/app.manifest)
target_link_libraries(AppRecorderGui PRIVATE engine comctl32 comdlg32)

add_executable(apprecorder_tests tests/unit_tests.cpp)
target_link_libraries(apprecorder_tests PRIVATE engine)
set_target_properties(apprecorder_tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")

include(CTest)
if(BUILD_TESTING)
  find_package(Python3 COMPONENTS Interpreter)
  add_test(NAME unit COMMAND apprecorder_tests)
  if(Python3_FOUND)
    add_test(NAME package COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tests/package_test.py")
    add_test(NAME cli COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_test.py" "$<TARGET_FILE_DIR:AppRecorder>")
    add_test(NAME mcp COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tests/mcp_test.py")
  endif()
endif()
