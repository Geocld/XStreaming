# Android snapshot of FrameFlow-VK, including the layered local reverse pass.
add_library(frameflow STATIC src/engine.cpp src/resources.cpp)
add_library(FrameFlow::VK ALIAS frameflow)
target_compile_features(frameflow PUBLIC cxx_std_17)
target_link_libraries(frameflow PUBLIC vulkan)
target_compile_definitions(frameflow PRIVATE FRAMEFLOW_STATIC_GUARD FRAMEFLOW_LOCAL_REVERSE)

set(guard_dir "${CMAKE_CURRENT_BINARY_DIR}/guard")
file(MAKE_DIRECTORY "${guard_dir}")
target_include_directories(frameflow PUBLIC include PRIVATE thirdparty/picosha2 "${guard_dir}")

function(frameflow_shader name source)
    set(inc "${guard_dir}/${name}.inc")
    add_custom_command(OUTPUT "${inc}"
        COMMAND "${FRAMEFLOW_GLSLC}" --target-env=vulkan1.1 -O -mfmt=c
                "${CMAKE_CURRENT_SOURCE_DIR}/src/${source}.comp" -o "${inc}"
        DEPENDS "src/${source}.comp" VERBATIM)
    target_sources(frameflow PRIVATE "${inc}")
endfunction()

frameflow_shader(static_guard layers_guard)
foreach(stage region_select region_crop region_merge)
    frameflow_shader(${stage} ${stage})
endforeach()
