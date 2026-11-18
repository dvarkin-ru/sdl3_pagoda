CC = gcc
CFLAGS = -Wall -Wextra -std=c99
LIBS = -lSDL3

# Find SDL3 library and include directories
SDL3_INCLUDE = $(shell pkg-config --cflags sdl3 2>/dev/null || echo "-I/usr/include/SDL3")
SDL3_LIB = $(shell pkg-config --libs sdl3 2>/dev/null || echo "-L/usr/lib -lSDL3")

# Target executable
TARGET = sdl3_gpu_demo

# Source files
SOURCES = main.c

# Object files
OBJECTS = $(SOURCES:.c=.o)

# Default target
all: $(TARGET)

# Link the executable
$(TARGET): $(OBJECTS)
	$(CC) $(OBJECTS) -o $(TARGET) $(SDL3_LIB) $(LIBS)

# Compile source files to object files
%.o: %.c
	$(CC) $(CFLAGS) $(SDL3_INCLUDE) -c $< -o $@

# Clean build files
clean:
	rm -f $(OBJECTS) $(TARGET)

# Run the demo
run: $(TARGET)
	./$(TARGET)

# Install dependencies (if possible)
install-deps:
	@echo "Please install SDL3 development libraries:"
	@echo "Ubuntu/Debian: sudo apt-get install libsdl3-dev"
	@echo "Fedora: sudo dnf install SDL3-devel"
	@echo "macOS: brew install sdl3"

.PHONY: all clean run install-deps
