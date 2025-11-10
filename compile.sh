#!/bin/bash

# Exit immediately if a command exits with a non-zero status.
set -e

# Clean up previous build
rm -rf build *.so

# Create build directory and enter it
mkdir build && cd build

# Run cmake
# - We find pybind11's cmake files using the python3 -m pybind11 command
# - We explicitly set the C and C++ compilers
cmake .. -Dpybind11_DIR=$(python3 -m pybind11 --cmakedir) \
 -DCMAKE_C_COMPILER=gcc \
 -DCMAKE_CXX_COMPILER=g++

# Run make to build the .so file
make

# Go back to the root directory
cd ..

echo ""
echo "✅ Build complete! The 'student_agent_module.so' file is in the 'build' directory."
echo "You can now run the game (e.g., python3 gameEngine.py --circle student_cpp --square random)"