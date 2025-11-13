#!/usr/bin/env bash
set -euo pipefail

# Clean build
rm -rf build
mkdir -p build

# Ask pybind11 where its CMake package lives
PYBIND11_DIR="$(python3 -m pybind11 --cmakedir)"
echo "pybind11_DIR = ${PYBIND11_DIR}"

# Option A: pass it as a quoted cache var
cmake -S . -B build -Dpybind11_DIR="${PYBIND11_DIR}" -DCMAKE_BUILD_TYPE=Release

# Option B (alternative): put it on CMAKE_PREFIX_PATH instead of -Dpybind11_DIR
# cmake -S . -B build1 -DCMAKE_PREFIX_PATH="${PYBIND11_DIR}" -DCMAKE_BUILD_TYPE=Release

cmake --build build -j"$(nproc || echo 4)"
