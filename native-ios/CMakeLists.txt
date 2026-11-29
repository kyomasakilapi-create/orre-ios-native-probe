cmake_minimum_required(VERSION 3.24)
project(OrreNativeProbe VERSION 0.2.0 LANGUAGES C)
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
set(ORRE_GAME_SUBSET "${ORRE_WORKSPACE}/build/native-ios-game-subset/source" CACHE PATH "固定版公開ソースの限定単位")
if(NOT EXISTS "${ORRE_GAME_SUBSET}/symbols.json")
  message(FATAL_ERROR "先にtools/fetch_game_subset.pyで固定版公開ソースを取得してください")
endif()
set(ORRE_PROBE_OBJECTS)
foreach(name basic hsd_random gs_random bridge)
  list(APPEND ORRE_PROBE_OBJECTS "${CMAKE_CURRENT_BINARY_DIR}/game-objects/${name}.o")
endforeach()
add_custom_command(OUTPUT ${ORRE_PROBE_OBJECTS}
  COMMAND "${Python3_EXECUTABLE}" -X utf8 "${CMAKE_CURRENT_SOURCE_DIR}/tools/build_game_objects.py"
    --clang "${ORRE_CLANG}" --upstream "${ORRE_PORT}" --subset "${ORRE_GAME_SUBSET}"
    --target "${ORRE_PROBE_TARGET}" --output "${CMAKE_CURRENT_BINARY_DIR}/game-objects"
  DEPENDS probes/guest_probe.c probes/bridge_probe.c tools/build_game_objects.py tools/build_guest_probe.py tools/rewrite_ios_ir.py
    "${ORRE_PORT}/tools/befix.py" "${ORRE_GAME_SUBSET}/symbols.json" "${ORRE_GAME_SUBSET}/include/dolphin/types.h"
    "${ORRE_GAME_SUBSET}/src/hsd/random.c" "${ORRE_GAME_SUBSET}/src/game/gs_math_random_exact_800E0C54.c"
  VERBATIM)
set_source_files_properties(${ORRE_PROBE_OBJECTS} PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  set(ORRE_THIRD_PARTY_NOTICE "${ORRE_GAME_SUBSET}/PKMN_COLOSSEUM_LICENSE.txt")
  set_source_files_properties("${ORRE_THIRD_PARTY_NOTICE}" "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  add_executable(OrreNativeProbe MACOSX_BUNDLE app/main.m core/guest_window.c core/game_subset.c core/disc_header.c ${ORRE_PROBE_OBJECTS} "${ORRE_THIRD_PARTY_NOTICE}" LICENSE)
  target_include_directories(OrreNativeProbe PRIVATE core)
  target_compile_options(OrreNativeProbe PRIVATE "$<$<COMPILE_LANGUAGE:OBJC>:-fobjc-arc>")
  target_link_libraries(OrreNativeProbe PRIVATE "-framework UIKit" "-framework Foundation" "-framework CoreGraphics" "-framework Metal" "-framework MetalKit" "-framework UniformTypeIdentifiers")
  set_target_properties(OrreNativeProbe PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/app/Info.plist.in"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "dev.orre.nativeprobe"
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1"
    XCODE_ATTRIBUTE_ENABLE_BITCODE "NO")
else()
  add_executable(orre_native_host_check tests/game_subset_runner.c core/guest_window.c core/game_subset.c core/disc_header.c ${ORRE_PROBE_OBJECTS})
  target_include_directories(orre_native_host_check PRIVATE core)
  target_compile_options(orre_native_host_check PRIVATE -Wall -Wextra -Werror -finput-charset=UTF-8 -fexec-charset=UTF-8)
  enable_testing()
  add_test(NAME 静的変換とデータ領域の実行試験 COMMAND orre_native_host_check)
endif()
