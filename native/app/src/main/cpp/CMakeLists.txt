cmake_minimum_required(VERSION 3.18)
project(chess3d LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -O2")   # Optimised even in debug builds: the computer opponent needs the speed
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -O2")

set(GLUE_DIR ${ANDROID_NDK}/sources/android/native_app_glue)
add_library(native_app_glue STATIC ${GLUE_DIR}/android_native_app_glue.c)
target_include_directories(native_app_glue PUBLIC ${GLUE_DIR})

add_library(chess3d SHARED main.cpp)
target_compile_definitions(chess3d PRIVATE VK_USE_PLATFORM_ANDROID_KHR=1)
set_target_properties(chess3d PROPERTIES LINK_FLAGS "-u ANativeActivity_onCreate")
target_link_libraries(chess3d native_app_glue android log vulkan)
