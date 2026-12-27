cmake_minimum_required(VERSION 3.22)
project(pocketvr LANGUAGES C CXX)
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
add_custom_command(OUTPUT ${made}/exports.cpp ${made}/owners.inc
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../../tools/exports.py ${OPENXR_INCLUDE}/openxr/openxr.h ${made}/exports.cpp ${made}/owners.inc
  DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../../tools/exports.py ${OPENXR_INCLUDE}/openxr/openxr.h)
file(GLOB glslc ${ANDROID_NDK}/shader-tools/*/glslc ${ANDROID_NDK}/shader-tools/*/glslc.exe)
foreach(shader layer.vert layer.frag)
  add_custom_command(OUTPUT ${made}/${shader}.inc
    COMMAND ${glslc} -O -mfmt=num -o ${made}/${shader}.inc ${CMAKE_CURRENT_SOURCE_DIR}/phone/shaders/${shader}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/phone/shaders/${shader})
endforeach()

# The headset a phone stands in for, under the name games look for it by.
add_library(openxr_loader SHARED ${made}/exports.cpp ${made}/owners.inc ${made}/layer.vert.inc ${made}/layer.frag.inc
  phone/runtime.cpp phone/actions.cpp phone/layers.cpp phone/compositor_gles.cpp phone/compositor_vulkan.cpp
  phone/game_gles.cpp phone/game_vulkan.cpp phone/jni.cpp phone/rig.cpp phone/moves.cpp phone/components.cpp phone/vrapi.cpp
  phone/hands.cpp phone/hand_tracking.cpp phone/extras.cpp phone/room.cpp phone/scene.cpp phone/platform.cpp
  phone/imports.cpp phone/paths.cpp phone/tolerant.cpp phone/old_rules.cpp)
target_include_directories(openxr_loader PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${made})
target_include_directories(openxr_loader SYSTEM PRIVATE ${OPENXR_INCLUDE})
target_link_libraries(openxr_loader PRIVATE android log EGL GLESv3 vulkan mediandk)
option(FLAT_LAB "What an app store build leaves out (game_gles.cpp)" OFF)
target_compile_definitions(openxr_loader PRIVATE FLAT_LAB=$<BOOL:${FLAT_LAB}>)
target_link_options(openxr_loader PRIVATE -Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/phone/exports.map)
set_target_properties(openxr_loader PROPERTIES LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/phone/exports.map)

# The older system's name, and the parts of the C++ library its plugins took from it (old_names.cpp).
add_library(vrapi SHARED phone/old_names.cpp)
file(STRINGS phone/old_names.txt old_cxx)
file(STRINGS phone/old_unwind.txt old_unwind)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS phone/old_names.txt phone/old_unwind.txt)
if(ANDROID_ABI STREQUAL "x86_64")  # its long double goes by another letter
  list(FILTER old_cxx EXCLUDE REGEX "^_ZT[IS](PK?)?e$")
endif()
# The NDK's unwinder keeps its names to itself: a copy shows them.
file(GLOB unwinder ${ANDROID_TOOLCHAIN_ROOT}/lib/clang/*/lib/linux/${CMAKE_SYSTEM_PROCESSOR}/libunwind.a)
list(GET unwinder 0 unwinder)
set(show ${CMAKE_CURRENT_SOURCE_DIR}/../../tools/show_symbols.py)
add_custom_command(OUTPUT ${made}/libunwind_shown.a
  COMMAND ${Python3_EXECUTABLE} ${show} ${unwinder} ${made}/libunwind_shown.a ${old_unwind} DEPENDS ${show} ${unwinder} VERBATIM)
add_custom_target(unwind_shown DEPENDS ${made}/libunwind_shown.a)
add_dependencies(vrapi unwind_shown)
list(JOIN old_cxx "; " names)
list(JOIN old_unwind "; " unwind_names)
file(CONFIGURE OUTPUT ${made}/vrapi.map CONTENT "{\n  global: ${names}; ${unwind_names};\n  local: *;\n};\n")
foreach(name IN LISTS old_cxx old_unwind)
  target_link_options(vrapi PRIVATE -Wl,--undefined=${name})
endforeach()
target_link_options(vrapi PRIVATE -Wl,--version-script=${made}/vrapi.map -Wl,--no-as-needed)
target_link_libraries(vrapi PRIVATE ${made}/libunwind_shown.a openxr_loader)

add_library(absent SHARED phone/absent.cpp)
add_library(ahead SHARED phone/ahead.cpp)
target_include_directories(ahead PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
# It needs all of Android's libraries that a game may use, although it calls none: whoever looks a name up in its place finds them (ahead.cpp).
target_link_options(ahead PRIVATE -Wl,-z,global -Wl,--no-as-needed)
target_link_libraries(ahead PRIVATE log android EGL GLESv1_CM GLESv2 GLESv3 vulkan mediandk OpenSLES aaudio nativewindow jnigraphics z)
# It goes by the headset's own name inside, and by another as a file: games that only look whether that one is there go without.
add_library(hzos_absent SHARED phone/hzos.cpp)
target_link_options(hzos_absent PRIVATE -Wl,-soname,libhzos.meta.so -Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/phone/hzos.map)
set_target_properties(hzos_absent PROPERTIES NO_SONAME ON LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/phone/hzos.map)

# Our own small game: the built-in demo, and what the tests look at.
foreach(kind gles vulkan)
  add_library(demo_${kind} SHARED ${CMAKE_CURRENT_SOURCE_DIR}/../../demo/demo.cpp)
  target_include_directories(demo_${kind} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_include_directories(demo_${kind} SYSTEM PRIVATE ${OPENXR_INCLUDE})
  target_link_libraries(demo_${kind} PRIVATE android log EGL GLESv3 vulkan dl)
  set_target_properties(demo_${kind} PROPERTIES OUTPUT_NAME phonegame LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/demo-${kind})
endforeach()
target_compile_definitions(demo_vulkan PRIVATE PHONE_GAME_VULKAN=1)
# The same for the older system. It finds the functions where such games do, behind libvrapi.so.
add_library(demo_vrapi SHARED ${CMAKE_CURRENT_SOURCE_DIR}/../../demo/old_demo.cpp)
target_include_directories(demo_vrapi PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(demo_vrapi SYSTEM PRIVATE ${OPENXR_INCLUDE})
target_link_libraries(demo_vrapi PRIVATE vrapi android log EGL GLESv3)
target_link_options(demo_vrapi PRIVATE -Wl,--unresolved-symbols=ignore-all -Wl,--no-as-needed)
set_target_properties(demo_vrapi PROPERTIES OUTPUT_NAME phonegame LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/demo-vrapi)
add_library(demo_nsdk SHARED ${CMAKE_CURRENT_SOURCE_DIR}/../../demo/nsdk.cpp)
target_link_libraries(demo_nsdk PRIVATE hzos_absent)
set_target_properties(demo_nsdk PROPERTIES OUTPUT_NAME nsdk LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/demo-unity)
add_library(demo_word SHARED ${CMAKE_CURRENT_SOURCE_DIR}/../../demo/word.cpp)
target_link_libraries(demo_word PRIVATE log dl)
set_target_properties(demo_word PROPERTIES OUTPUT_NAME word LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/demo-unity)
