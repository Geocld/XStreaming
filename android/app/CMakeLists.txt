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

    set(PEPARSE_DIR "${XSTREAMING_LSFG_VK_ROOT}/thirdparty/pe-parse/pe-parser-library")
    add_library(pe-parse STATIC
        "${PEPARSE_DIR}/src/buffer.cpp"
        "${PEPARSE_DIR}/src/parse.cpp"
        "${XSTREAMING_LSFG_APP_CPP_DIR}/unicode_minimal.cpp"
    )
    target_include_directories(pe-parse PUBLIC "${PEPARSE_DIR}/include")
    target_compile_features(pe-parse PUBLIC cxx_std_17)

    file(GLOB_RECURSE FRAMEGEN_WATCH_SOURCES CONFIGURE_DEPENDS
        "${XSTREAMING_LSFG_VK_ROOT}/framegen/src/*.cpp"
        "${XSTREAMING_LSFG_VK_ROOT}/framegen/src/*.hpp"
        "${XSTREAMING_LSFG_VK_ROOT}/framegen/include/*.hpp"
        "${XSTREAMING_LSFG_VK_ROOT}/framegen/public/*.hpp"
        "${XSTREAMING_LSFG_VK_ROOT}/framegen/v3.1_src/*.cpp"
        "${XSTREAMING_LSFG_VK_ROOT}/framegen/v3.1p_src/*.cpp"
    )
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        ${FRAMEGEN_WATCH_SOURCES}
    )

    add_subdirectory("${XSTREAMING_LSFG_VK_ROOT}/thirdparty/dxbc" "${CMAKE_BINARY_DIR}/dxbc" EXCLUDE_FROM_ALL)
    add_subdirectory("${XSTREAMING_LSFG_VK_ROOT}/framegen" "${CMAKE_BINARY_DIR}/framegen" EXCLUDE_FROM_ALL)

    find_library(LSFG_LOG_LIB log)
    find_library(LSFG_NEURALNETWORKS_LIB neuralnetworks)

    # Keep the system Vulkan loader in its own DSO, isolated from volk.
    option(XSTREAMING_FRAMEFLOW "Use FrameFlow for lsfg-vk.dll" ON)
    if(XSTREAMING_FRAMEFLOW)
        set(FRAMEFLOW_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/main/cpp/frameflow")
        find_program(FRAMEFLOW_GLSLC glslc HINTS
            "${ANDROID_NDK}/shader-tools/linux-x86_64"
            "${ANDROID_NDK}/shader-tools/darwin-x86_64"
            "${ANDROID_NDK}/shader-tools/windows-x86_64"
            REQUIRED NO_CMAKE_FIND_ROOT_PATH)
        add_subdirectory("${FRAMEFLOW_SOURCE}" "${CMAKE_BINARY_DIR}/frameflow" EXCLUDE_FROM_ALL)
        set_target_properties(volk PROPERTIES C_VISIBILITY_PRESET hidden)
        add_library(frameflow-android SHARED "${XSTREAMING_LSFG_APP_CPP_DIR}/frameflow_adapter.cpp")
        target_link_libraries(frameflow-android PRIVATE FrameFlow::VK ${LSFG_LOG_LIB} dl)
        option(FRAMEFLOW_DIRECT_AHB "Write predictions directly to compatible Android hardware buffers" ON)
        if(FRAMEFLOW_DIRECT_AHB)
            target_compile_definitions(frameflow-android PRIVATE FRAMEFLOW_DIRECT_AHB=1)
        endif()
        # API 26's link stub lacks this Vulkan 1.1 function. Resolve at run
        # time so a Vulkan 1.0 phone can still load the app and use fallback.
        target_compile_definitions(frameflow PRIVATE vkGetPhysicalDeviceFeatures2=frameFlowGetFeatures2)
        set_target_properties(frameflow-android frameflow PROPERTIES CXX_VISIBILITY_PRESET hidden)
        target_link_options(frameflow-android PRIVATE "-Wl,-Bsymbolic")
    endif()

    add_library(lsfg-android SHARED
        "${XSTREAMING_LSFG_APP_CPP_DIR}/lsfg_jni.cpp"
        "${XSTREAMING_LSFG_APP_CPP_DIR}/android_shader_loader.cpp"
        "${XSTREAMING_LSFG_APP_CPP_DIR}/android_vk_probe.cpp"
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
        "${PEPARSE_DIR}/include"
    )
    set(LSFG_LINK_LIBS
        lsfg-vk-framegen
        dxbc
        pe-parse
        volk
        ${LSFG_LOG_LIB}
        android
    )
    if(LSFG_NEURALNETWORKS_LIB)
        list(APPEND LSFG_LINK_LIBS ${LSFG_NEURALNETWORKS_LIB})
    endif()
    if(TARGET frameflow-android)
        target_compile_definitions(lsfg-android PRIVATE XSTREAMING_FRAMEFLOW=1)
        list(APPEND LSFG_LINK_LIBS frameflow-android)
    else()
        target_sources(lsfg-android PRIVATE "${XSTREAMING_LSFG_APP_CPP_DIR}/vulkan_dll.cpp")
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
