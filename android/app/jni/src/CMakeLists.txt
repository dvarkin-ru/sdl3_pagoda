cmake_minimum_required(VERSION 3.13)

project(pagoda_garden_app)

# main.c lives at the repository root: src -> jni -> app -> android -> root.
# The library must be named "main" (libmain.so): SDLActivity.getLibraries()
# loads "SDL3" and "main" by those exact names.
add_library(main SHARED
    ${CMAKE_CURRENT_SOURCE_DIR}/../../../../main.c
)

target_compile_options(main PRIVATE -Wall -Wextra)
target_link_libraries(main PRIVATE SDL3::SDL3)