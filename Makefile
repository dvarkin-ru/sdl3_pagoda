# Makefile for the SDL3 + SDL_gpu demo
#
# Build requires the SDL3 development headers and libraries, and the
# glslang-tools package that provides the `glslc` compiler.
#
# Usage:
#   make            # builds sdl3_gpu_demo
#   make run        # runs the demo
#   make clean      # cleans build artifacts
#   make install-deps

CC = gcc
CFLAGS = -Wall -Wextra -std=c99
LIBS = -lm

# Find SDL3 library and include directories
SDL3_INCLUDE = $(shell pkg-config --cflags sdl3 2>/dev/null || echo "-I/usr/include/SDL3")
SDL3_LIB = $(shell pkg-config --libs sdl3 2>/dev/null || echo "-L/usr/lib -lSDL3")

# Target executable
TARGET = sdl3_gpu_demo

# Source files
SOURCES = main.c
OBJECTS = $(SOURCES:.c=.o)

# Shader files
SHADERS_DIR = shaders
VERT_GLSL = $(SHADERS_DIR)/vert.vert
FRAG_GLSL = $(SHADERS_DIR)/frag.frag
VERT_SPV = $(SHADERS_DIR)/vert.spv
FRAG_SPV = $(SHADERS_DIR)/frag.spv
EMBEDDED_INC = $(SHADERS_DIR)/embedded_spv.inc

# Detect glslc
GLSC = $(shell which glslc 2>/dev/null || echo "glslangValidator")

# Default target

all: $(TARGET)

# Build the executable
$(TARGET): $(OBJECTS)
	$(CC) $(OBJECTS) -o $(TARGET) $(SDL3_LIB) $(LIBS)

# Compile source files to object files
%.o: %.c
	$(CC) $(CFLAGS) $(SDL3_INCLUDE) -c $< -o $@

# Generate the SPIR-V binaries from GLSL

# Clean build files
clean:
	rm -f $(OBJECTS) $(TARGET) $(EMBEDDED_INC) $(VERT_SPV) $(FRAG_SPV)

# Run the demo
run: $(TARGET)
	./$(TARGET)

# Install dependencies (if possible)
install-deps:
	@echo "Please install SDL3 development libraries:"
	@echo "Ubuntu/Debian: sudo apt-get install libsdl3-dev"
	@echo "Fedora: sudo dnf install SDL3-devel"
	@echo "macOS: brew install sdl3"
	@echo "SDL shader compiler:"
	@echo "Ubuntu/Debian: sudo apt-get install glslang-tools"
	@echo "Fedora: sudo dnf install glslang-tools"
	@echo "macOS: brew install glslang"

.PHONY: all clean run install-deps
