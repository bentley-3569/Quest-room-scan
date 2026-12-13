cmake_minimum_required(VERSION 3.22.1)

project(neon_room C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# Android NDK paths
# ---------------------------------------------------------------------------
# The CMake Android toolchain defines ANDROID_NDK. Some AGP versions only set
# CMAKE_ANDROID_NDK, so accept both.
if(NOT DEFINED ANDROID_NDK AND DEFINED CMAKE_ANDROID_NDK)
    set(ANDROID_NDK "${CMAKE_ANDROID_NDK}")
endif()
set(APP_GLUE_DIR "${ANDROID_NDK}/sources/android/native_app_glue")
if(NOT EXISTS "${APP_GLUE_DIR}/android_native_app_glue.c")
    message(FATAL_ERROR "android_native_app_glue not found in ${APP_GLUE_DIR}")
endif()

# ---------------------------------------------------------------------------
# Android native app glue (window / lifecycle plumbing for android_main)
# ---------------------------------------------------------------------------
add_library(native_app_glue STATIC "${APP_GLUE_DIR}/android_native_app_glue.c")
target_include_directories(native_app_glue PUBLIC "${APP_GLUE_DIR}")
target_link_libraries(native_app_glue PUBLIC android log)

# ---------------------------------------------------------------------------
# OpenXR loader
# ---------------------------------------------------------------------------
# Provided by the prefab package of the AAR declared in app/build.gradle:
#   implementation 'org.khronos.openxr:openxr_loader_for_android:1.1.65'
# The same AAR supplies the official openxr.h headers, so no headers are
# vendored in this repository.
find_package(OpenXR REQUIRED)

# ---------------------------------------------------------------------------
# The VR application
# ---------------------------------------------------------------------------
# Rendering, room mesh loading and player/input live in separate translation
# units so later milestones (scanner ray, multiplayer) can grow independently.
add_library(neon_room SHARED
    main.cpp
    XrApp.cpp
    Player.cpp
    RoomMeshLoader.cpp
    Renderer.cpp
    AndroidPermissions.cpp
    DebugLog.cpp
    DebugHttpServer.cpp
)

target_include_directories(neon_room PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

# XR_USE_PLATFORM_ANDROID enables XrInstanceCreateInfoAndroidKHR and the
# Android JavaVM/Activity plumbing. XR_USE_GRAPHICS_API_OPENGL_ES enables
# XrGraphicsBindingOpenGLESAndroidKHR.
target_compile_definitions(neon_room PRIVATE
    XR_USE_PLATFORM_ANDROID
    XR_USE_GRAPHICS_API_OPENGL_ES
)

target_compile_options(neon_room PRIVATE
    -Wall -Wextra
    -Wno-unused-parameter
    # OpenXR structs are filled with {XR_TYPE_...} and the rest zeroed on purpose.
    -Wno-missing-field-initializers
)

target_link_libraries(neon_room PRIVATE
    OpenXR::openxr_loader
    native_app_glue
    EGL
    GLESv3
    android
    log
)

# NativeActivity calls ANativeActivity_onCreate -> android_main. Keep the symbol
# even though no C++ code references it directly.
set_target_properties(neon_room PROPERTIES
    LINK_FLAGS "-u ANativeActivity_onCreate"
)

# The APK loads libneon_room.so (see android.app.lib_name in AndroidManifest.xml).
