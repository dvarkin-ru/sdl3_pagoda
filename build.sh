#!/bin/bash

# Build script for SDL3 GPU Demo

echo "Building SDL3 GPU Demo..."

# Check if gcc is available
if ! command -v gcc &> /dev/null; then
    echo "Error: GCC compiler not found"
    exit 1
fi

# Check if pkg-config is available
if ! command -v pkg-config &> /dev/null; then
    echo "Warning: pkg-config not found, will use default paths"
fi

# Try to compile the program
echo "Compiling main.c..."
gcc -Wall -Wextra -std=c99 $(pkg-config --cflags sdl3 2>/dev/null || echo "-I/usr/include/SDL3") main.c -o sdl3_gpu_demo $(pkg-config --libs sdl3 2>/dev/null || echo "-L/usr/lib -lSDL3") -lSDL3

# Check if compilation was successful
if [ $? -eq 0 ]; then
    echo "Build successful!"
    echo "Run with: ./sdl3_gpu_demo"
else
    echo "Build failed!"
    exit 1
fi
