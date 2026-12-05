cmake_minimum_required(VERSION 3.24)
project(OrreWindowsRenderers LANGUAGES C CXX)

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR
   NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|amd64|x86_64|X86_64)$")
  message(FATAL_ERROR "この描画接続にはWindows x64用のC/C++ツールチェーンが必要です")
endif()
if(NOT DEFINED ORRE_RENDERER_SOURCE)
  message(FATAL_ERROR "ORRE_RENDERER_SOURCEに固定版の適応済みソースを指定してください")
endif()

get_filename_component(check "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(core "${check}/../core")
set(ext "${ORRE_RENDERER_SOURCE}/ext")
set(gx "${ext}/sms_gx")
set(SMS_GX_VULKAN OFF CACHE BOOL "" FORCE)
set(SMS_GX_METAL OFF CACHE BOOL "" FORCE)
set(SMS_GX_BUILD_TESTS OFF CACHE BOOL "" FORCE)
# ウィンドウとSDLは手元のアダプターが所有する。GX本体は渡されたGLコンテキストだけを使う。
set(CMAKE_DISABLE_FIND_PACKAGE_SDL2 ON)
set(SMS_GX_EGL_LIB "" CACHE FILEPATH "" FORCE)
set(SMS_GX_EGL_INCLUDE "" CACHE PATH "" FORCE)
add_subdirectory("${gx}" renderer)
unset(CMAKE_DISABLE_FIND_PACKAGE_SDL2)
find_package(SDL2 2.0 CONFIG QUIET)
if(NOT TARGET SDL2::SDL2)
  if(NOT EXISTS "${ORRE_SDL2_INCLUDE_DIR}/SDL.h" OR NOT EXISTS "${ORRE_SDL2_IMPORT}" OR NOT EXISTS "${ORRE_SDL2_DLL}")
    message(FATAL_ERROR "Windows x64用のSDL2をSDL2_DIR、またはORRE_SDL2_INCLUDE_DIR / ORRE_SDL2_IMPORT / ORRE_SDL2_DLLで指定してください")
  endif()
  add_library(SDL2::SDL2 SHARED IMPORTED)
  set_target_properties(SDL2::SDL2 PROPERTIES IMPORTED_IMPLIB "${ORRE_SDL2_IMPORT}"
    IMPORTED_LOCATION "${ORRE_SDL2_DLL}" INTERFACE_INCLUDE_DIRECTORIES "${ORRE_SDL2_INCLUDE_DIR}")
endif()

target_include_directories(sms_gx PRIVATE "${check}" "${gx}/third_party")
target_compile_options(sms_gx PRIVATE -include "${check}/renderer_namespace.h")
target_compile_definitions(sms_gx PRIVATE ORRE_RUNTIME_BUILD=1)

add_library(OrreWindowsRenderer STATIC
  "${check}/xd_gl_sdl.cpp" "${check}/guest_bridge.cpp" "${check}/xd_fifo.cpp"
  "${check}/xd_fifo_sdk.cpp" "${check}/xd_gx_matrices.cpp" "${check}/xd_perf.cpp"
  "${check}/host_compat.cpp" "${check}/extension_overlay.c" "${ORRE_RENDERER_SOURCE}/host/bundle.c")
target_include_directories(OrreWindowsRenderer
  PUBLIC "${check}" "${core}"
  PRIVATE "${gx}/src" "${gx}/third_party" "${gx}/port_include" "${ext}/port_headers/port_include"
    "${ext}/dolphin_sdk/include")
target_compile_features(OrreWindowsRenderer PRIVATE cxx_std_17)
target_compile_definitions(OrreWindowsRenderer PRIVATE ORRE_RUNTIME_BUILD=1 ORRE_WINDOWS_RUNTIME=1)
target_compile_options(OrreWindowsRenderer PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-include;${check}/renderer_namespace.h>")
target_link_libraries(OrreWindowsRenderer PUBLIC sms_gx SDL2::SDL2)

add_executable(OrreWindowsRendererSmoke EXCLUDE_FROM_ALL
  "${check}/../tests/windows_renderer_smoke.cpp" "${core}/guest_window.c")
target_include_directories(OrreWindowsRendererSmoke PRIVATE
  "${gx}/port_include" "${ext}/port_headers/port_include" "${ext}/dolphin_sdk/include")
target_compile_features(OrreWindowsRendererSmoke PRIVATE cxx_std_17)
target_compile_definitions(OrreWindowsRendererSmoke PRIVATE ORRE_RUNTIME_BUILD=1)
target_compile_options(OrreWindowsRendererSmoke PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-include;${check}/renderer_namespace.h>")
target_link_libraries(OrreWindowsRendererSmoke PRIVATE OrreWindowsRenderer sms_gx OrreWindowsRenderer)

file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/windows-renderer-targets.json"
     CONTENT "{\"renderer\":\"$<TARGET_FILE:OrreWindowsRenderer>\",\"gx\":\"$<TARGET_FILE:sms_gx>\",\"sdl2_import\":\"$<TARGET_LINKER_FILE:SDL2::SDL2>\",\"sdl2_dll\":\"$<TARGET_FILE:SDL2::SDL2>\",\"system\":[\"d3d11\",\"dxgi\"]}\n")
