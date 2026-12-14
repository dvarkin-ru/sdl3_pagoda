cmake_minimum_required(VERSION 3.13)

project(pagoda_garden_app)

# main.c lives at the repository root: src -> jni -> app -> android -> root.
add_library(pagoda SHARED
    ${CMAKE_CURRENT_SOURCE_DIR}/../../../../main.c
)

target_compile_options(pagoda PRIVATE -Wall -Wextra)
target_link_libraries(pagoda PRIVATE SDL3::SDL3)