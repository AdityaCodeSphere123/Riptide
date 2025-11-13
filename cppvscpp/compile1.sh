#!/usr/bin/env bash
set -euo pipefail

# Backup original CMakeLists.txt
mv CMakeLists.txt CMakeLists.orig
mv CMakeLists1.txt CMakeLists.txt

# Create a clean build directory
rm -rf build1
mkdir -p build1
cd build1

# Run CMake with correct quoting to handle spaces in paths
cmake .. -Dpybind11_DIR="$(python3 -m pybind11 --cmakedir)" \
    -DCMAKE_C_COMPILER=gcc \
    -DCMAKE_CXX_COMPILER=g++

# Build the module
make -j"$(nproc || echo 4)"

# Return to root and restore CMakeLists
cd ..
mv CMakeLists.txt CMakeLists1.txt
mv CMakeLists.orig CMakeLists.txt
