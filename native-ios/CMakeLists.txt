cmake_minimum_required(VERSION 3.24)
project(OrreNativeProbe VERSION 0.11.0 LANGUAGES C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
option(ORRE_INTEGRATED_RENDERER "既存Metal描画部を本人専用の実機検証アプリへ組み込む" OFF)
option(ORRE_INTEGRATED_GAME_GX "原作初期化とGX描画の検証を本人専用アプリへ追加する" OFF)
option(ORRE_INTEGRATED_FIFO "分離FIFOと32bit SDK出力を本人専用アプリへ追加する" OFF)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
get_filename_component(ORRE_WORKSPACE_DEFAULT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(ORRE_WORKSPACE "${ORRE_WORKSPACE_DEFAULT}" CACHE PATH "取得済みOrre開発環境のルート")
set(ORRE_PORT "${ORRE_WORKSPACE}/repos/pokemon-colosseum" CACHE PATH "固定コミットの移植本体")
find_program(ORRE_CLANG NAMES clang-19 clang REQUIRED)
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  enable_language(OBJC)
  enable_language(ASM)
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
  DEPENDS probes/guest_probe.c probes/bridge_probe.c tools/build_game_objects.py tools/build_guest_probe.py tools/rewrite_ios_ir.py tools/extra_data.py
    "${ORRE_PORT}/tools/befix.py" "${ORRE_GAME_SUBSET}/symbols.json" "${ORRE_GAME_SUBSET}/include/dolphin/types.h"
    "${ORRE_GAME_SUBSET}/src/hsd/random.c" "${ORRE_GAME_SUBSET}/src/game/gs_math_random_exact_800E0C54.c"
  VERBATIM)
set_source_files_properties(${ORRE_PROBE_OBJECTS} PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
set(ORRE_EXTRA_OBJECT "${CMAKE_CURRENT_BINARY_DIR}/extra-probe/extra.o")
set(ORRE_EXTRA_REGISTRY "${CMAKE_CURRENT_BINARY_DIR}/extra-probe/registry.c")
add_custom_command(OUTPUT "${ORRE_EXTRA_OBJECT}" "${ORRE_EXTRA_REGISTRY}"
  COMMAND "${Python3_EXECUTABLE}" -X utf8 "${CMAKE_CURRENT_SOURCE_DIR}/tools/build_extra_probe.py"
    --clang "${ORRE_CLANG}" --port "${ORRE_PORT}" --native "${CMAKE_CURRENT_SOURCE_DIR}"
    --target "${ORRE_PROBE_TARGET}" --output "${CMAKE_CURRENT_BINARY_DIR}/extra-probe"
  DEPENDS probes/extra_probe.c tools/build_extra_probe.py tools/extra_data.py tools/rewrite_ios_ir.py "${ORRE_PORT}/tools/befix.py"
  VERBATIM)
set_source_files_properties("${ORRE_EXTRA_OBJECT}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
set_source_files_properties("${ORRE_EXTRA_REGISTRY}" PROPERTIES GENERATED TRUE)
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  set(ORRE_VARIADIC_OBJECT "${CMAKE_CURRENT_BINARY_DIR}/variadic-probe/extra.o")
  set(ORRE_VARIADIC_REGISTRY "${CMAKE_CURRENT_BINARY_DIR}/variadic-probe/registry.c")
  add_custom_command(OUTPUT "${ORRE_VARIADIC_OBJECT}" "${ORRE_VARIADIC_REGISTRY}"
    COMMAND "${Python3_EXECUTABLE}" -X utf8 "${CMAKE_CURRENT_SOURCE_DIR}/tools/build_extra_probe.py"
      --clang "${ORRE_CLANG}" --port "${ORRE_PORT}" --native "${CMAKE_CURRENT_SOURCE_DIR}"
      --target "${ORRE_PROBE_TARGET}" --output "${CMAKE_CURRENT_BINARY_DIR}/variadic-probe" --variadic-probe
    DEPENDS probes/variadic_probe.c tools/build_extra_probe.py tools/extra_data.py tools/rewrite_ios_ir.py "${ORRE_PORT}/tools/befix.py"
    VERBATIM)
  set_source_files_properties("${ORRE_VARIADIC_OBJECT}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
  set_source_files_properties("${ORRE_VARIADIC_REGISTRY}" PROPERTIES GENERATED TRUE)
  set(ORRE_RUNTIME_OBJECT "${CMAKE_CURRENT_BINARY_DIR}/runtime-probe/extra.o")
  set(ORRE_RUNTIME_REGISTRY "${CMAKE_CURRENT_BINARY_DIR}/runtime-probe/registry.c")
  add_custom_command(OUTPUT "${ORRE_RUNTIME_OBJECT}" "${ORRE_RUNTIME_REGISTRY}"
    COMMAND "${Python3_EXECUTABLE}" -X utf8 "${CMAKE_CURRENT_SOURCE_DIR}/tools/build_extra_probe.py"
      --clang "${ORRE_CLANG}" --port "${ORRE_PORT}" --native "${CMAKE_CURRENT_SOURCE_DIR}"
      --target "${ORRE_PROBE_TARGET}" --output "${CMAKE_CURRENT_BINARY_DIR}/runtime-probe" --runtime-probe
    DEPENDS probes/runtime_probe.c tools/build_extra_probe.py tools/extra_data.py tools/rewrite_ios_ir.py "${ORRE_PORT}/tools/befix.py"
    VERBATIM)
  set_source_files_properties("${ORRE_RUNTIME_OBJECT}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
  set_source_files_properties("${ORRE_RUNTIME_REGISTRY}" PROPERTIES GENERATED TRUE)
  set(ORRE_THREAD_PROBES)
  foreach(kind thread os_threads idle video gx_copy gx_geometry)
    string(REPLACE "_" "-" flag "${kind}")
    set(obj "${CMAKE_CURRENT_BINARY_DIR}/${kind}-probe/extra.o")
    set(registry "${CMAKE_CURRENT_BINARY_DIR}/${kind}-probe/registry.c")
    add_custom_command(OUTPUT "${obj}" "${registry}"
      COMMAND "${Python3_EXECUTABLE}" -X utf8 "${CMAKE_CURRENT_SOURCE_DIR}/tools/build_extra_probe.py"
        --clang "${ORRE_CLANG}" --port "${ORRE_PORT}" --native "${CMAKE_CURRENT_SOURCE_DIR}"
        --target "${ORRE_PROBE_TARGET}" --output "${CMAKE_CURRENT_BINARY_DIR}/${kind}-probe" "--${flag}-probe"
      DEPENDS "probes/${kind}_probe.c" tools/build_extra_probe.py tools/extra_data.py tools/rewrite_ios_ir.py "${ORRE_PORT}/tools/befix.py"
      VERBATIM)
    set_source_files_properties("${obj}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
    set_source_files_properties("${registry}" PROPERTIES GENERATED TRUE)
    list(APPEND ORRE_THREAD_PROBES "${obj}" "${registry}")
  endforeach()
  set(ORRE_RUNTIME_FIXTURE "${CMAKE_CURRENT_BINARY_DIR}/runtime_fixture.iso")
  add_custom_command(OUTPUT "${ORRE_RUNTIME_FIXTURE}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/generate_runtime_fixture.py" --output "${ORRE_RUNTIME_FIXTURE}"
    DEPENDS tools/generate_runtime_fixture.py tests/test_disc_reference.py tools/disc_reference.py
    VERBATIM)
  set_source_files_properties("${ORRE_RUNTIME_FIXTURE}" PROPERTIES GENERATED TRUE MACOSX_PACKAGE_LOCATION Resources)
  set(ORRE_PREVIEW_LIBRARY "${CMAKE_CURRENT_BINARY_DIR}/orre_preview.metallib")
  add_custom_command(OUTPUT "${ORRE_PREVIEW_LIBRARY}"
    COMMAND xcrun --sdk iphoneos metal -std=ios-metal2.3 -mios-version-min=17.4 -c "${CMAKE_CURRENT_SOURCE_DIR}/app/preview.metal" -o "${CMAKE_CURRENT_BINARY_DIR}/orre_preview.air"
    COMMAND xcrun --sdk iphoneos metallib "${CMAKE_CURRENT_BINARY_DIR}/orre_preview.air" -o "${ORRE_PREVIEW_LIBRARY}"
    DEPENDS app/preview.metal VERBATIM)
  set_source_files_properties("${ORRE_PREVIEW_LIBRARY}" PROPERTIES GENERATED TRUE MACOSX_PACKAGE_LOCATION Resources)
endif()
set(ORRE_ZSTD "${ORRE_WORKSPACE}/build/native-ios-zstd/source" CACHE PATH "固定版Zstandard展開専用ソース")
if(NOT EXISTS "${ORRE_ZSTD}/ZSTD_LICENSE.txt")
  message(FATAL_ERROR "先にtools/fetch_zstd.pyで固定版Zstandardを取得してください")
endif()
file(GLOB ORRE_ZSTD_SOURCES CONFIGURE_DEPENDS "${ORRE_ZSTD}/lib/common/*.c" "${ORRE_ZSTD}/lib/decompress/*.c")
add_library(orre_zstd STATIC ${ORRE_ZSTD_SOURCES})
target_include_directories(orre_zstd PUBLIC "${ORRE_ZSTD}/lib")
target_compile_definitions(orre_zstd PRIVATE ZSTD_DISABLE_ASM ZSTD_LEGACY_SUPPORT=0)
add_library(orre_disc_reader STATIC core/disc_reader.c)
target_include_directories(orre_disc_reader PUBLIC core)
target_compile_options(orre_disc_reader PRIVATE -Wall -Wextra -Werror -Wno-deprecated-declarations)
target_link_libraries(orre_disc_reader PUBLIC orre_zstd)
if(WIN32)
  target_link_libraries(orre_disc_reader PUBLIC bcrypt)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  set(ORRE_THIRD_PARTY_NOTICE "${ORRE_GAME_SUBSET}/PKMN_COLOSSEUM_LICENSE.txt")
  set(ORRE_ZSTD_NOTICE "${ORRE_ZSTD}/ZSTD_LICENSE.txt")
  set_source_files_properties("${ORRE_THIRD_PARTY_NOTICE}" "${ORRE_ZSTD_NOTICE}" "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  add_executable(OrreNativeProbe MACOSX_BUNDLE app/main.m core/guest_window.c core/guest_stack.c core/guest_stack_arm64.S core/extra_image.c core/game_subset.c core/disc_header.c tests/extra_image_runner.c tests/guest_stack_runner.c ${ORRE_PROBE_OBJECTS} "${ORRE_EXTRA_OBJECT}" "${ORRE_EXTRA_REGISTRY}" "${ORRE_VARIADIC_OBJECT}" "${ORRE_VARIADIC_REGISTRY}" "${ORRE_THIRD_PARTY_NOTICE}" "${ORRE_ZSTD_NOTICE}" LICENSE)
  target_sources(OrreNativeProbe PRIVATE core/guest_access.c core/runtime_core.c core/host_clock.c core/dvd_services.c core/function_dispatch.c
    tests/runtime_services_runner.c "${ORRE_RUNTIME_OBJECT}" "${ORRE_RUNTIME_REGISTRY}" "${ORRE_RUNTIME_FIXTURE}")
  target_compile_definitions(OrreNativeProbe PRIVATE ORRE_CONVERTED_RUNTIME_PROBE)
  target_sources(OrreNativeProbe PRIVATE core/thread_stack.c core/native_thread.c core/os_threads.c
    tests/thread_stacks_runner.c tests/os_threads_runner.c ${ORRE_THREAD_PROBES})
  target_compile_definitions(OrreNativeProbe PRIVATE ORRE_CONVERTED_THREAD_PROBE ORRE_CONVERTED_OS_THREADS_PROBE)
  target_sources(OrreNativeProbe PRIVATE core/os_context.c core/os_alarm.c tests/alarms_runner.c tests/idle_runner.c tests/full_probe_runner.c)
  target_compile_definitions(OrreNativeProbe PRIVATE ORRE_CONVERTED_IDLE_PROBE)
  target_sources(OrreNativeProbe PRIVATE core/video.c core/xfb.c tests/video_runner.c "${ORRE_PREVIEW_LIBRARY}")
  target_compile_definitions(OrreNativeProbe PRIVATE ORRE_CONVERTED_VIDEO_PROBE ORRE_CONVERTED_GX_COPY_PROBE)
  target_sources(OrreNativeProbe PRIVATE core/gx_copy.c core/gx_geometry.c tests/gx_copy_runner.c tests/gx_geometry_runner.c)
  target_compile_definitions(OrreNativeProbe PRIVATE ORRE_CONVERTED_GX_GEOMETRY_PROBE)
  target_include_directories(OrreNativeProbe PRIVATE core)
  target_compile_options(OrreNativeProbe PRIVATE "$<$<COMPILE_LANGUAGE:OBJC>:-fobjc-arc>")
  target_link_libraries(OrreNativeProbe PRIVATE orre_disc_reader "-framework UIKit" "-framework Foundation" "-framework CoreGraphics" "-framework Metal" "-framework MetalKit" "-framework UniformTypeIdentifiers")
  if(ORRE_INTEGRATED_RENDERER)
    enable_language(CXX)
    if(NOT DEFINED ORRE_RENDERER_SOURCE)
      message(FATAL_ERROR "照合・適応済みの既存描画ソースを指定してください")
    endif()
    set(ORRE_RENDERER_BRIDGE ON CACHE BOOL "" FORCE)
    add_subdirectory(renderer-check renderer-private EXCLUDE_FROM_ALL)
    target_sources(OrreNativeProbe PRIVATE renderer-check/renderer_view.mm renderer-check/gpu_probe.mm
      renderer-check/extension_overlay.c
      renderer-check/synthetic_scene.cpp renderer-check/guest_bridge.cpp renderer-check/host_compat.cpp
      "${ORRE_RENDERER_SOURCE}/host/bundle.c")
    set_source_files_properties(renderer-check/renderer_view.mm renderer-check/gpu_probe.mm
      PROPERTIES LANGUAGE CXX COMPILE_OPTIONS "-xobjective-c++;-fobjc-arc")
    target_compile_features(OrreNativeProbe PRIVATE cxx_std_17)
    target_compile_definitions(OrreNativeProbe PRIVATE ORRE_INTEGRATED_RENDERER=1)
    target_include_directories(OrreNativeProbe PRIVATE renderer-check "${ORRE_RENDERER_SOURCE}/ext/sms_gx/src"
      "${ORRE_RENDERER_SOURCE}/ext/sms_gx/third_party")
    target_link_libraries(OrreNativeProbe PRIVATE sms_gx)
    target_link_options(OrreNativeProbe PRIVATE "LINKER:-force_load,$<TARGET_FILE:sms_gx>" "LINKER:-undefined,error")
    if(ORRE_INTEGRATED_GAME_GX)
      if(NOT DEFINED ORRE_DEVICE_GX_ABI OR NOT DEFINED ORRE_DEVICE_GAME_GX)
        message(FATAL_ERROR "原作GX検証はクラウドで照合済みのiPhone用生成物を指定してください")
      endif()
      target_sources(OrreNativeProbe PRIVATE renderer-check/game_gx_probe.mm renderer-check/game_gx_core.cpp renderer-check/game_gx_bridge.cpp renderer-check/gx_abi_bridge.cpp
        "${ORRE_DEVICE_GX_ABI}/gx_wrappers.cpp" "${ORRE_DEVICE_GAME_GX}/matrix_host.cpp" "${ORRE_DEVICE_GAME_GX}/original_gsmtx.o"
        "${ORRE_DEVICE_GAME_GX}/game_gx_probe.o" "${ORRE_DEVICE_GAME_GX}/game_registry.c")
      set_source_files_properties(renderer-check/game_gx_probe.mm PROPERTIES LANGUAGE CXX COMPILE_OPTIONS "-xobjective-c++;-fobjc-arc")
      target_compile_definitions(OrreNativeProbe PRIVATE ORRE_INTEGRATED_GAME_GX=1)
      target_include_directories(OrreNativeProbe PRIVATE "${ORRE_RENDERER_SOURCE}/ext/port_headers/port_include"
        "${ORRE_RENDERER_SOURCE}/ext/sms_gx/port_include" "${ORRE_RENDERER_SOURCE}/ext/dolphin_sdk/include")
      if(ORRE_INTEGRATED_FIFO)
        if(NOT DEFINED ORRE_DEVICE_FIFO OR NOT DEFINED ORRE_DEVICE_FIFO_SDK)
          message(FATAL_ERROR "FIFO検証は照合済みの静的生成物が必要です")
        endif()
        target_compile_definitions(OrreNativeProbe PRIVATE ORRE_INTEGRATED_FIFO=1 ORRE_FIFO_SDK=1)
        target_sources(OrreNativeProbe PRIVATE renderer-check/xd_fifo.cpp renderer-check/xd_fifo_sdk.cpp
          renderer-check/fifo_test.cpp renderer-check/fifo_sdk_test.cpp renderer-check/fifo_sdk_events.cpp renderer-check/fifo_device.cpp
          "${ORRE_DEVICE_FIFO}/extra.o" "${ORRE_DEVICE_FIFO_SDK}/extra.o")
      endif()
    endif()
  endif()
  set_target_properties(OrreNativeProbe PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/app/Info.plist.in"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "dev.orre.nativeprobe"
    XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "NO"
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1"
    XCODE_ATTRIBUTE_ENABLE_BITCODE "NO")
  if(ORRE_INTEGRATED_RENDERER)
    set_target_properties(OrreNativeProbe PROPERTIES
      MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/app/Info-renderer.plist.in"
      XCODE_ATTRIBUTE_DEAD_CODE_STRIPPING "NO"
      XCODE_ATTRIBUTE_STRIP_INSTALLED_PRODUCT "NO")
  endif()
  if(ORRE_INTEGRATED_GAME_GX)
    if(NOT ORRE_INTEGRATED_RENDERER)
      message(FATAL_ERROR "原作GX検証は本人専用の既存Metal描画構成が必要です")
    endif()
    set_target_properties(OrreNativeProbe PROPERTIES MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/app/Info-game-gx.plist.in")
  endif()
  if(ORRE_INTEGRATED_FIFO)
    if(NOT ORRE_INTEGRATED_GAME_GX)
      message(FATAL_ERROR "FIFO統合は原作初期化/GXの本人専用構成が必要です")
    endif()
    set_target_properties(OrreNativeProbe PROPERTIES MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/app/Info-fifo.plist.in")
  endif()
else()
  add_executable(orre_native_host_check tests/game_subset_runner.c core/guest_window.c core/extra_image.c core/game_subset.c core/disc_header.c ${ORRE_PROBE_OBJECTS})
  target_include_directories(orre_native_host_check PRIVATE core)
  target_compile_options(orre_native_host_check PRIVATE -Wall -Wextra -Werror -finput-charset=UTF-8 -fexec-charset=UTF-8)
  enable_testing()
  add_test(NAME 静的変換とデータ領域の実行試験 COMMAND orre_native_host_check)
  add_executable(orre_disc_reader_check tests/disc_reader_runner.c)
  target_link_libraries(orre_disc_reader_check PRIVATE orre_disc_reader)
  add_test(NAME RVZ読み取り基盤の自己検証 COMMAND orre_disc_reader_check)
  add_executable(orre_extra_check core/guest_window.c core/extra_image.c tests/extra_image_runner.c
    "${ORRE_EXTRA_OBJECT}" "${ORRE_EXTRA_REGISTRY}" "${CMAKE_CURRENT_BINARY_DIR}/game-objects/basic.o")
  target_include_directories(orre_extra_check PRIVATE core)
  target_compile_definitions(orre_extra_check PRIVATE ORRE_EXTRA_TEST_STANDALONE)
  add_test(NAME 追加配置と初期化の実行試験 COMMAND orre_extra_check)
  add_executable(orre_stack_check core/guest_window.c core/guest_stack.c tests/guest_stack_runner.c
    "${CMAKE_CURRENT_BINARY_DIR}/game-objects/basic.o")
  target_include_directories(orre_stack_check PRIVATE core)
  target_compile_definitions(orre_stack_check PRIVATE ORRE_STACK_TEST_STANDALONE)
  add_test(NAME スタック状態の拒否試験 COMMAND orre_stack_check)
  add_executable(orre_thread_memory_check core/guest_window.c core/guest_access.c core/thread_stack.c core/native_thread.c tests/thread_stacks_runner.c)
  target_include_directories(orre_thread_memory_check PRIVATE core)
  target_compile_definitions(orre_thread_memory_check PRIVATE ORRE_RUNTIME_BUILD ORRE_THREAD_TEST_STANDALONE)
  add_test(NAME スレッド用メモリーの保護と解放 COMMAND orre_thread_memory_check)
  add_executable(orre_alarm_check core/guest_window.c core/guest_access.c core/runtime_core.c core/host_clock.c
    core/extra_image.c core/function_dispatch.c core/os_context.c core/os_alarm.c tests/alarms_runner.c)
  target_include_directories(orre_alarm_check PRIVATE core)
  target_compile_definitions(orre_alarm_check PRIVATE ORRE_RUNTIME_BUILD ORRE_ALARM_TEST_STANDALONE)
  add_test(NAME アラーム通知と文脈の復元 COMMAND orre_alarm_check)
  add_executable(orre_video_check core/guest_window.c core/guest_access.c core/runtime_core.c core/host_clock.c
    core/extra_image.c core/function_dispatch.c core/os_context.c core/os_threads.c core/thread_stack.c core/native_thread.c
    core/video.c core/xfb.c tests/video_runner.c)
  target_include_directories(orre_video_check PRIVATE core)
  target_compile_definitions(orre_video_check PRIVATE ORRE_RUNTIME_BUILD ORRE_VIDEO_TEST_STANDALONE)
  add_test(NAME 画面更新通知とXFB色変換 COMMAND orre_video_check)
  add_executable(orre_gx_copy_check core/guest_window.c core/guest_access.c core/runtime_core.c core/host_clock.c
    core/extra_image.c core/function_dispatch.c core/os_context.c core/os_threads.c core/thread_stack.c core/native_thread.c
    core/video.c core/xfb.c core/gx_copy.c core/gx_geometry.c tests/gx_copy_runner.c)
  target_include_directories(orre_gx_copy_check PRIVATE core)
  target_compile_definitions(orre_gx_copy_check PRIVATE ORRE_RUNTIME_BUILD ORRE_GX_COPY_TEST_STANDALONE)
  add_test(NAME EFBコピーと完了通知 COMMAND orre_gx_copy_check)
  add_executable(orre_gx_geometry_check core/guest_window.c core/guest_access.c core/runtime_core.c core/host_clock.c
    core/extra_image.c core/function_dispatch.c core/os_context.c core/os_threads.c core/thread_stack.c core/native_thread.c
    core/video.c core/xfb.c core/gx_copy.c core/gx_geometry.c tests/gx_geometry_runner.c)
  target_include_directories(orre_gx_geometry_check PRIVATE core)
  target_compile_definitions(orre_gx_geometry_check PRIVATE ORRE_RUNTIME_BUILD ORRE_GX_GEOMETRY_TEST_STANDALONE)
  add_test(NAME 頂点列の読取と三角形展開 COMMAND orre_gx_geometry_check)
endif()
