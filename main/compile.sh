#!/bin/bash

# Compile script for student agent C++ module

# Create build directory
mkdir -p build
cd build

# Try to locate pybind11's CMake directory using the active Python
PYBIND11_DIR=""
if command -v python3 >/dev/null 2>&1; then
	PYBIND11_DIR=$(python3 -m pybind11 --cmakedir 2>/dev/null || true)
fi

if [ -z "$PYBIND11_DIR" ]; then
	echo "pybind11 CMake directory not found. Attempting to install pybind11 via pip..."
	if command -v python3 >/dev/null 2>&1; then
		python3 -m pip install --user pybind11 || true
		PYBIND11_DIR=$(python3 -m pybind11 --cmakedir 2>/dev/null || true)
	fi
fi

# Run CMake to generate build files. If we found pybind11, pass it to CMake so find_package can locate it.
if [ -n "$PYBIND11_DIR" ]; then
	echo "Using pybind11 cmake dir: $PYBIND11_DIR"
	cmake -Dpybind11_DIR="$PYBIND11_DIR" ..
else
	echo "Warning: pybind11 not found. CMake may fail."
	cmake ..
fi

# Build the module
cmake --build . --config Release

# Copy the module to parent directory
# the Python wrapper imports the module from build/

echo "Compilation complete!"