cmake_minimum_required(VERSION 3.12)
project(student_agent)

# Set C++ standard
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Find Python and pybind11
find_package(Python COMPONENTS Interpreter Development REQUIRED)
find_package(pybind11 REQUIRED)

# Create the module
pybind11_add_module(student_agent_module student_agent.cpp)

# Set properties
set_target_properties(student_agent_module PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO
)

# Add optimization flags
target_compile_options(student_agent_module PRIVATE
    -O3
    -Wall
    -Wextra
    -march=native
    -ffast-math
)

# Optional: Add debug symbols for development
# target_compile_options(student_agent_module PRIVATE -g)