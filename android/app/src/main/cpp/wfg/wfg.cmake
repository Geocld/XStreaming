set(WFG_DIR "${CMAKE_CURRENT_LIST_DIR}")
set(WFG_GEN "${CMAKE_CURRENT_BINARY_DIR}/generated/wfg")

file(GLOB WFG_STAGES CONFIGURE_DEPENDS
    "${WFG_DIR}/upstream/include/shaders/*.comp"
)

set(WFG_GENERATED_HEADERS "${WFG_GEN}/vk_dispatch.h")
foreach(shader IN LISTS WFG_STAGES)
    get_filename_component(name "${shader}" NAME_WE)
    list(APPEND WFG_GENERATED_HEADERS
        "${WFG_GEN}/shaders/${name}_comp.spv.h"
    )
endforeach()

add_custom_command(
    OUTPUT ${WFG_GENERATED_HEADERS}
    COMMAND "${Python3_EXECUTABLE}" -B
        "${WFG_DIR}/build_wfg.py"
        "${WFG_GLSLC}"
        "${WFG_GEN}"
    DEPENDS
        ${WFG_STAGES}
        "${WFG_DIR}/hud.glsl"
        "${WFG_DIR}/upstream/src/vkr_dis.c"
        "${WFG_DIR}/build_wfg.py"
    VERBATIM
)

if(NOT TARGET volk)
    message(FATAL_ERROR "The shared Vulkan loader target 'volk' is required by WFG")
endif()

find_library(WFG_LOG_LIB log)

add_library(wfg-android SHARED
    ${WFG_GENERATED_HEADERS}
    "${WFG_DIR}/upstream/src/vkr_dis.c"
    "${WFG_DIR}/wfg_dispatch.c"
    "${WFG_DIR}/stream_wfg.cpp"
    "${WFG_DIR}/wfg_render_loop.cpp"
    "${WFG_DIR}/wfg_jni.cpp"
)

target_include_directories(wfg-android PRIVATE
    "${WFG_GEN}"
    "${WFG_DIR}"
    "${WFG_DIR}/upstream/include"
)

target_compile_definitions(wfg-android PRIVATE VK_USE_PLATFORM_ANDROID_KHR=1)
target_compile_features(wfg-android PRIVATE cxx_std_20)
target_link_libraries(wfg-android PRIVATE
    volk
    ${WFG_LOG_LIB}
    android
)
