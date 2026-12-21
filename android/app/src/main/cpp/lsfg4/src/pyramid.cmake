# SPDX-License-Identifier: GPL-3.0-only
# The shader below is an independent RGBA8 mip builder. Build it only for
# Android, using the shader compiler that ships with the NDK.
function(ff4_android_pyramid target)
  find_program(FF4_GLSLC glslc HINTS
    "${ANDROID_NDK}/shader-tools/linux-x86_64"
    "${ANDROID_NDK}/shader-tools/darwin-x86_64"
    "${ANDROID_NDK}/shader-tools/windows-x86_64" REQUIRED)
  set(comp "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/pyramid.comp")
  set(inc "${CMAKE_CURRENT_BINARY_DIR}/ff4_pyramid.inc")
  add_custom_command(OUTPUT "${inc}"
    COMMAND "${FF4_GLSLC}" --target-env=vulkan1.1 -O -mfmt=c "${comp}" -o "${inc}"
    DEPENDS "${comp}" VERBATIM)
  set(guard "${CMAKE_CURRENT_BINARY_DIR}/ff4_edge.inc")
  set(edge "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/stable_edge.comp")
  add_custom_command(OUTPUT "${guard}"
    COMMAND "${FF4_GLSLC}" --target-env=vulkan1.1 -O -mfmt=c "${edge}" -o "${guard}"
    DEPENDS "${edge}" VERBATIM)
  target_sources(${target} PRIVATE "${inc}" "${guard}")
  target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
  target_compile_definitions(${target} PRIVATE FF4_ANDROID_PYRAMID=1)
endfunction()
