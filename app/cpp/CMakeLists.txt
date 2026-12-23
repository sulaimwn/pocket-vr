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
  phone/game_gles.cpp phone/jni.cpp phone/rig.cpp phone/components.cpp phone/vrapi.cpp)
target_include_directories(openxr_loader PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${made})
target_include_directories(openxr_loader SYSTEM PRIVATE ${OPENXR_INCLUDE})
target_link_libraries(openxr_loader PRIVATE android log EGL GLESv3 vulkan)
option(FLAT_LAB "What an app store build leaves out (game_gles.cpp)" OFF)
target_compile_definitions(openxr_loader PRIVATE FLAT_LAB=$<BOOL:${FLAT_LAB}>)
target_link_options(openxr_loader PRIVATE -Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/phone/exports.map)

# The older system's name, and the parts of the C++ library its plugins took from it (old_names.cpp).
add_library(vrapi SHARED phone/old_names.cpp)
set(old_cxx __dynamic_cast __cxa_allocate_exception __cxa_begin_catch __cxa_current_primary_exception __cxa_decrement_exception_refcount
  __cxa_end_catch __cxa_free_exception __cxa_increment_exception_refcount __cxa_rethrow __cxa_rethrow_primary_exception __cxa_throw
  __cxa_uncaught_exceptions __cxa_pure_virtual __gxx_personality_v0 __cxa_allocate_dependent_exception __cxa_free_dependent_exception
  __cxa_call_unexpected __cxa_current_exception_type __cxa_demangle __cxa_get_globals __cxa_get_globals_fast _ZNSt9exceptionD2Ev
  _ZSt9terminatev _ZTISt9exception _ZTIv _ZTVN10__cxxabiv117__class_type_infoE _ZTVN10__cxxabiv120__si_class_type_infoE
  _ZTVN10__cxxabiv121__vmi_class_type_infoE _ZTISt8bad_cast _ZTVSt8bad_cast _ZNSt8bad_castD1Ev _ZTISt9bad_alloc _ZTVSt9bad_alloc
  _ZNSt9bad_allocD1Ev _ZTISt10bad_typeid _ZTVSt10bad_typeid _ZNSt10bad_typeidD1Ev _ZTISt20bad_array_new_length
  _ZTVSt20bad_array_new_length _ZNSt20bad_array_new_lengthD1Ev _ZTISt16bad_array_length _ZTVSt16bad_array_length _ZNSt16bad_array_lengthD1Ev)
set(old_unwind _Unwind_Resume _Unwind_RaiseException _Unwind_DeleteException)
# The NDK's unwinder keeps its names to itself: a copy shows them.
file(GLOB unwinder ${ANDROID_TOOLCHAIN_ROOT}/lib/clang/*/lib/linux/${CMAKE_SYSTEM_PROCESSOR}/libunwind.a)
list(GET unwinder 0 unwinder)
list(TRANSFORM old_unwind REPLACE "(.+)" "--set-symbol-visibility=\\1=default" OUTPUT_VARIABLE shown)
add_custom_command(OUTPUT ${made}/libunwind_shown.a COMMAND ${CMAKE_OBJCOPY} ${shown} ${unwinder} ${made}/libunwind_shown.a DEPENDS ${unwinder} VERBATIM)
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

add_library(no_camera SHARED phone/no_camera.cpp)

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
