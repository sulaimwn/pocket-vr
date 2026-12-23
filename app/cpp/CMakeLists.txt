cmake_minimum_required(VERSION 3.22)
project(flatplay LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(OPENXR_INCLUDE "" CACHE PATH "Khronos' OpenXR-SDK include folder")
add_compile_options(-Wall -Wextra -Wno-missing-field-initializers -Wno-unused-parameter)
add_link_options(-Wl,-z,max-page-size=16384 -Wl,--no-undefined)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(made ${CMAKE_CURRENT_BINARY_DIR}/made)
file(MAKE_DIRECTORY ${made})
add_custom_command(OUTPUT ${made}/exports.cpp
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../../tools/exports.py ${OPENXR_INCLUDE}/openxr/openxr.h ${made}/exports.cpp
  DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../../tools/exports.py ${OPENXR_INCLUDE}/openxr/openxr.h)
file(GLOB glslc ${ANDROID_NDK}/shader-tools/*/glslc ${ANDROID_NDK}/shader-tools/*/glslc.exe)
foreach(shader layer.vert layer.frag)
  add_custom_command(OUTPUT ${made}/${shader}.inc
    COMMAND ${glslc} -O -mfmt=num -o ${made}/${shader}.inc ${CMAKE_CURRENT_SOURCE_DIR}/phone/shaders/${shader}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/phone/shaders/${shader})
endforeach()

# The headset a phone stands in for, under the name games look for it by.
add_library(openxr_loader SHARED ${made}/exports.cpp ${made}/layer.vert.inc ${made}/layer.frag.inc
  phone/runtime.cpp phone/actions.cpp phone/layers.cpp phone/compositor_gles.cpp phone/compositor_vulkan.cpp
  phone/game_gles.cpp phone/jni.cpp phone/rig.cpp phone/components.cpp)
target_include_directories(openxr_loader PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${made})
target_include_directories(openxr_loader SYSTEM PRIVATE ${OPENXR_INCLUDE})
target_link_libraries(openxr_loader PRIVATE android log EGL GLESv3 vulkan)
option(FLAT_LAB "What an app store build leaves out (game_gles.cpp)" OFF)
target_compile_definitions(openxr_loader PRIVATE FLAT_LAB=$<BOOL:${FLAT_LAB}>)
target_link_options(openxr_loader PRIVATE -Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/phone/exports.map)

# Our own small game: the built-in demo, and what the tests look at.
foreach(kind gles vulkan)
  add_library(demo_${kind} SHARED ${CMAKE_CURRENT_SOURCE_DIR}/../../demo/demo.cpp)
  target_include_directories(demo_${kind} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_include_directories(demo_${kind} SYSTEM PRIVATE ${OPENXR_INCLUDE})
  target_link_libraries(demo_${kind} PRIVATE android log EGL GLESv3 vulkan dl)
  set_target_properties(demo_${kind} PROPERTIES OUTPUT_NAME phonegame LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/demo-${kind})
endforeach()
target_compile_definitions(demo_vulkan PRIVATE PHONE_GAME_VULKAN=1)
