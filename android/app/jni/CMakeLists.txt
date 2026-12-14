cmake_minimum_required(VERSION 3.13)

project(pagoda_garden)

# The SDL3 source tree is provided through the SDL3_DIR variable (see
# android/app/build.gradle, which forwards the SDL3_DIR environment
# variable). It is built as a subdirectory so libSDL3.so ends up inside
# the APK next to the game library.
if(NOT DEFINED SDL3_DIR OR SDL3_DIR STREQUAL "")
    message(FATAL_ERROR
        "SDL3_DIR is not set. Export SDL3_DIR pointing at the SDL3 "
        "source tree (e.g. ~/Android/sdl3-src) before running gradlew.")
endif()

add_subdirectory(${SDL3_DIR} sdl3-build)

# The game itself (main.c at the repository root).
add_subdirectory(src)