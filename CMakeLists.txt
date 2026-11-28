cmake_minimum_required(VERSION 3.21)

# IL2-XR-Fix: OpenXR API layer for IL-2 Sturmovik (via OpenComposite).
# Based on https://github.com/mbucchia/OpenXR-Layer-Template (framework/ is the template's code, unchanged
# except for the per-executable log file name in entry.cpp).

project(IL2XRFix LANGUAGES CXX)

set(LAYER_NAME "XR_APILAYER_NOVENDOR_il2_xr_fix" CACHE STRING "OpenXR API layer name")

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Build 64-bit only (IL-2 is a 64-bit game): use -A x64")
endif()

find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter)

include(FetchContent)
# Same role as the template's fmt NuGet package.
FetchContent_Declare(fmt
    URL https://github.com/fmtlib/fmt/releases/download/10.2.1/fmt-10.2.1.zip
    URL_HASH SHA256=312151a2d13c8327f5c9c586ac6cf7cddc1658e8f53edae0ec56509c8fa516c9
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(fmt)

set(EXT ${CMAKE_SOURCE_DIR}/external)
set(LAYER_DIR ${CMAKE_SOURCE_DIR}/layer)
set(FW_DIR ${LAYER_DIR}/framework)

foreach(dep OpenXR-SDK OpenXR-SDK-Source OpenXR-MixedReality)
    if(NOT EXISTS ${EXT}/${dep})
        message(FATAL_ERROR "Missing ${EXT}/${dep} (run: git submodule update --init; see docs/DEVELOPING.md)")
    endif()
endforeach()

# The template's dispatch code generator (runs from xr.xml in OpenXR-SDK-Source, driven by layer_apis.py).
add_custom_command(
    OUTPUT ${FW_DIR}/dispatch.gen.h ${FW_DIR}/dispatch.gen.cpp
    COMMAND ${Python3_EXECUTABLE} ${FW_DIR}/dispatch_generator.py
    DEPENDS ${FW_DIR}/dispatch_generator.py ${FW_DIR}/layer_apis.py
    WORKING_DIRECTORY ${FW_DIR}
    COMMENT "Generating OpenXR dispatch code (dispatch_generator.py)")

add_library(${LAYER_NAME} SHARED
    ${LAYER_DIR}/layer.cpp
    ${LAYER_DIR}/layer.h
    ${LAYER_DIR}/fov_reshape.h
    ${LAYER_DIR}/pch.h
    ${LAYER_DIR}/module.def
    ${FW_DIR}/dispatch.cpp
    ${FW_DIR}/dispatch.h
    ${FW_DIR}/dispatch.gen.cpp
    ${FW_DIR}/dispatch.gen.h
    ${FW_DIR}/entry.cpp
    ${FW_DIR}/log.cpp
    ${FW_DIR}/log.h
    ${FW_DIR}/util.h)

target_precompile_headers(${LAYER_NAME} PRIVATE ${LAYER_DIR}/pch.h)
target_compile_features(${LAYER_NAME} PRIVATE cxx_std_17)
target_compile_definitions(${LAYER_NAME} PRIVATE
    LAYER_NAME="${LAYER_NAME}" _WINDOWS _USRDLL _CRT_SECURE_NO_WARNINGS)
target_compile_options(${LAYER_NAME} PRIVATE /W3 /MP /utf-8)
# Keep the builder's absolute paths (user name, etc.) out of __FILE__ strings in the shipped DLL.
file(TO_NATIVE_PATH "${CMAKE_SOURCE_DIR}/" SOURCE_PREFIX_NATIVE)
target_compile_options(${LAYER_NAME} PRIVATE "/d1trimfile:${SOURCE_PREFIX_NATIVE}")
target_include_directories(${LAYER_NAME} PRIVATE
    ${LAYER_DIR}
    ${FW_DIR}
    ${EXT}/OpenXR-SDK/include
    ${EXT}/OpenXR-SDK/src/common
    ${EXT}/OpenXR-MixedReality/Shared/XrUtility)
target_link_libraries(${LAYER_NAME} PRIVATE fmt::fmt-header-only)
# Static CRT, so the DLL has no runtime dependency next to the game.
set_property(TARGET ${LAYER_NAME} PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set_target_properties(${LAYER_NAME} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin/$<CONFIG>
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin/$<CONFIG>)

# Manifest next to the DLL (the template's json with the placeholder replaced).
file(READ ${LAYER_DIR}/openxr-api-layer.json MANIFEST)
string(REPLACE "XR_APILAYER_name" "${LAYER_NAME}" MANIFEST "${MANIFEST}")
string(REPLACE "An API layer template" "IL2-XR-Fix: gives both eyes the same vertical FOV (IL-2 shared-frustum fix)" MANIFEST "${MANIFEST}")
file(GENERATE OUTPUT ${CMAKE_SOURCE_DIR}/bin/$<CONFIG>/${LAYER_NAME}.json CONTENT "${MANIFEST}")

# Default settings.ini, copied only if not already there (so your edits survive rebuilds).
add_custom_command(TARGET ${LAYER_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -DSRC=${LAYER_DIR}/settings.ini -DDST=$<TARGET_FILE_DIR:${LAYER_NAME}>/settings.ini
            -P ${CMAKE_SOURCE_DIR}/cmake/copy_if_absent.cmake)

# Unit test for the FOV reshaping (no headset needed): ctest -C Release --test-dir build
enable_testing()
add_executable(fov_reshape_test tests/fov_reshape_test.cpp)
target_compile_features(fov_reshape_test PRIVATE cxx_std_17)
target_include_directories(fov_reshape_test PRIVATE ${LAYER_DIR} ${EXT}/OpenXR-SDK/include)
target_compile_definitions(fov_reshape_test PRIVATE XR_NO_PROTOTYPES)
add_test(NAME fov_reshape COMMAND fov_reshape_test)
