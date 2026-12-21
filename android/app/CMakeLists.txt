cmake_minimum_required(VERSION 3.22.1)

project(xstreaming-native)

set(XSTREAMING_LSFG_VENDOR_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/src/main/cpp/lsfg_vendor")
set(XSTREAMING_LSFG_APP_CPP_DIR "${XSTREAMING_LSFG_VENDOR_ROOT}/app")
set(XSTREAMING_LSFG_VK_ROOT "${XSTREAMING_LSFG_VENDOR_ROOT}")

if(EXISTS "${XSTREAMING_LSFG_APP_CPP_DIR}/lsfg_jni.cpp")
    set(XSTREAMING_LSFG_VULKAN_HEADERS_DIR "${XSTREAMING_LSFG_VK_ROOT}/thirdparty/vulkan-headers")
    include_directories(BEFORE "${XSTREAMING_LSFG_VULKAN_HEADERS_DIR}")

    add_library(volk STATIC "${XSTREAMING_LSFG_VK_ROOT}/thirdparty/volk/volk.c")
    target_include_directories(volk PUBLIC
        "${XSTREAMING_LSFG_VK_ROOT}/thirdparty/volk"
        "${XSTREAMING_LSFG_VULKAN_HEADERS_DIR}"
    )
    target_compile_definitions(volk PUBLIC VK_USE_PLATFORM_ANDROID_KHR=1)

    add_subdirectory("${XSTREAMING_LSFG_VK_ROOT}/thirdparty/dxbc" "${CMAKE_BINARY_DIR}/dxbc" EXCLUDE_FROM_ALL)
    find_library(LSFG_LOG_LIB log REQUIRED)
    find_library(LSFG_NEURALNETWORKS_LIB neuralnetworks)
    # Keep libvulkan isolated from the renderer's private volk symbols.
    set(LSFG4_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src/main/cpp/lsfg4")
    set_target_properties(volk PROPERTIES C_VISIBILITY_PRESET hidden)
    set_target_properties(dxbc PROPERTIES CXX_VISIBILITY_PRESET hidden)
    add_library(lsfg4-vk SHARED "${XSTREAMING_LSFG_APP_CPP_DIR}/lsfg4_adapter.cpp")
    include("${LSFG4_DIR}/src/pyramid.cmake")
    ff4_android_pyramid(lsfg4-vk)
    target_compile_features(lsfg4-vk PRIVATE cxx_std_20)
    target_include_directories(lsfg4-vk PRIVATE "${LSFG4_DIR}/src" "${LSFG4_DIR}/include"
        "${LSFG4_DIR}/third_party/picosha2")
    set_target_properties(lsfg4-vk PROPERTIES CXX_VISIBILITY_PRESET hidden)
    target_link_options(lsfg4-vk PRIVATE "-Wl,-Bsymbolic")
    set(FRAMEFLOW_GLSLC "${FF4_GLSLC}")
    add_subdirectory(src/main/cpp/frameflow)
    target_compile_definitions(frameflow PRIVATE vkGetPhysicalDeviceFeatures2=frameFlowGetFeatures2)
    set_target_properties(frameflow PROPERTIES CXX_VISIBILITY_PRESET hidden)
    target_sources(lsfg4-vk PRIVATE "${XSTREAMING_LSFG_APP_CPP_DIR}/frameflow_adapter.cpp")
    target_compile_definitions(lsfg4-vk PRIVATE FRAMEFLOW_DIRECT_AHB=1)
    target_link_libraries(lsfg4-vk PRIVATE FrameFlow::VK vulkan dxbc ${LSFG_LOG_LIB} dl)

    add_library(lsfg-android SHARED
        "${XSTREAMING_LSFG_APP_CPP_DIR}/lsfg_jni.cpp"
        "${XSTREAMING_LSFG_APP_CPP_DIR}/android_vk_session.cpp"
        "${XSTREAMING_LSFG_APP_CPP_DIR}/ahb_image_bridge.cpp"
        "${XSTREAMING_LSFG_APP_CPP_DIR}/gpu_postprocess.cpp"
        "${XSTREAMING_LSFG_APP_CPP_DIR}/lsfg_render_loop.cpp"
        "${XSTREAMING_LSFG_APP_CPP_DIR}/nnapi_stub.cpp"
        "${XSTREAMING_LSFG_APP_CPP_DIR}/cpu_postprocess.cpp"
        "${XSTREAMING_LSFG_APP_CPP_DIR}/crash_reporter.cpp"
    )
    target_compile_features(lsfg-android PRIVATE cxx_std_20)
    target_include_directories(lsfg-android PRIVATE
        "${XSTREAMING_LSFG_APP_CPP_DIR}"
        "${XSTREAMING_LSFG_VULKAN_HEADERS_DIR}"
        "${XSTREAMING_LSFG_VK_ROOT}/thirdparty/volk"
    )
    set(LSFG_LINK_LIBS lsfg4-vk volk ${LSFG_LOG_LIB} android)
    if(LSFG_NEURALNETWORKS_LIB)
        list(APPEND LSFG_LINK_LIBS ${LSFG_NEURALNETWORKS_LIB})
    endif()
    target_link_libraries(lsfg-android PRIVATE ${LSFG_LINK_LIBS})
endif()

set(XSTREAMING_WFG_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src/main/cpp/wfg")
if(EXISTS "${XSTREAMING_WFG_DIR}/upstream/src/vkr_dis.c")
    find_package(Python3 3.7 REQUIRED COMPONENTS Interpreter)
    find_program(WFG_GLSLC glslc HINTS
        "${ANDROID_NDK}/shader-tools/linux-x86_64"
        "${ANDROID_NDK}/shader-tools/darwin-x86_64"
        "${ANDROID_NDK}/shader-tools/windows-x86_64"
    )
    if(NOT WFG_GLSLC)
        message(FATAL_ERROR "NDK shader-tools or PATH glslc is required to build WFG shaders")
    endif()
    include("${XSTREAMING_WFG_DIR}/wfg.cmake")
endif()
