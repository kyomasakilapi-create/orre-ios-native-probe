cmake_minimum_required(VERSION 3.24)
project(OrreNativeProbe VERSION 0.1.0 LANGUAGES C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
get_filename_component(ORRE_WORKSPACE_DEFAULT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(ORRE_WORKSPACE "${ORRE_WORKSPACE_DEFAULT}" CACHE PATH "取得済みOrre開発環境のルート")
set(ORRE_PORT "${ORRE_WORKSPACE}/repos/pokemon-colosseum" CACHE PATH "固定コミットの移植本体")
find_program(ORRE_CLANG NAMES clang-19 clang REQUIRED)
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  enable_language(OBJC)
  if(NOT CMAKE_OSX_ARCHITECTURES STREQUAL "arm64")
    message(FATAL_ERROR "この段階は実機arm64専用です。CMAKE_OSX_ARCHITECTURES=arm64を指定してください")
  endif()
  set(ORRE_PROBE_TARGET "arm64-apple-ios17.4.0")
elseif(WIN32)
  set(ORRE_PROBE_TARGET "x86_64-w64-windows-gnu")
else()
  message(FATAL_ERROR "現在の実装はWindowsの検証とiOS実機のビルドが対象です")
endif()
set(ORRE_PROBE_OBJECT "${CMAKE_CURRENT_BINARY_DIR}/guest_probe.o")
add_custom_command(OUTPUT "${ORRE_PROBE_OBJECT}"
  COMMAND "${Python3_EXECUTABLE}" -X utf8 "${CMAKE_CURRENT_SOURCE_DIR}/tools/build_guest_probe.py"
    --clang "${ORRE_CLANG}" --upstream "${ORRE_PORT}"
    --source "${CMAKE_CURRENT_SOURCE_DIR}/probes/guest_probe.c"
    --target "${ORRE_PROBE_TARGET}" --output "${ORRE_PROBE_OBJECT}"
  DEPENDS probes/guest_probe.c tools/build_guest_probe.py tools/rewrite_ios_ir.py "${ORRE_PORT}/tools/befix.py"
  VERBATIM)
set_source_files_properties("${ORRE_PROBE_OBJECT}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(OrreNativeProbe MACOSX_BUNDLE app/main.m core/guest_window.c "${ORRE_PROBE_OBJECT}")
  target_include_directories(OrreNativeProbe PRIVATE core)
  target_compile_options(OrreNativeProbe PRIVATE "$<$<COMPILE_LANGUAGE:OBJC>:-fobjc-arc>")
  target_link_libraries(OrreNativeProbe PRIVATE "-framework UIKit" "-framework Foundation" "-framework CoreGraphics" "-framework Metal" "-framework MetalKit" "-framework UniformTypeIdentifiers")
  set_target_properties(OrreNativeProbe PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/app/Info.plist.in"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "dev.orre.nativeprobe"
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1"
    XCODE_ATTRIBUTE_ENABLE_BITCODE "NO")
else()
  add_executable(orre_native_host_check tests/probe_runner.c core/guest_window.c "${ORRE_PROBE_OBJECT}")
  target_include_directories(orre_native_host_check PRIVATE core)
  target_compile_options(orre_native_host_check PRIVATE -Wall -Wextra -Werror -finput-charset=UTF-8 -fexec-charset=UTF-8)
  enable_testing()
  add_test(NAME 静的変換とデータ領域の実行試験 COMMAND orre_native_host_check)
endif()
