#!/bin/bash

# Colors for output
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
RED='\033[0;31m'
NC='\033[0m' # No Color

echo -e "${GREEN}========================================${NC}"
echo -e "${GREEN}Rivers and Stones Bot - Setup & Run Script${NC}"
echo -e "${GREEN}========================================${NC}"

# Step 1: Check if virtual environment exists
if [ ! -d "venv" ]; then
    echo -e "${YELLOW}Creating virtual environment...${NC}"
    python3 -m venv venv
fi

# Step 2: Activate virtual environment
echo -e "${YELLOW}Activating virtual environment...${NC}"
source venv/bin/activate

# Step 3: Install dependencies
echo -e "${YELLOW}Installing pybind11...${NC}"
python -m pip install pybind11 --quiet

# Step 4: Clean previous builds
echo -e "${YELLOW}Cleaning previous builds...${NC}"
rm -rf build
rm -f *.so

# Step 5: Create build directory
echo -e "${YELLOW}Creating build directory...${NC}"
mkdir build
cd build

# Step 6: Run CMake
echo -e "${YELLOW}Running CMake...${NC}"
cmake .. -Dpybind11_DIR=$(python3 -m pybind11 --cmakedir) \
    -DCMAKE_C_COMPILER=gcc \
    -DCMAKE_CXX_COMPILER=g++ \
    -DCMAKE_BUILD_TYPE=Release

# Step 7: Compile
echo -e "${YELLOW}Compiling the bot...${NC}"
# Use nproc if available, otherwise fall back to macOS sysctl
if command -v nproc >/dev/null 2>&1; then
    NPROC=$(nproc)
else
    NPROC=$(sysctl -n hw.ncpu 2>/dev/null || echo 1)
fi
make -j"${NPROC}"

# Step 8: Copy the module to the parent directory
echo -e "${YELLOW}Copying module to game directory...${NC}"
cp *.so ../

# Return to main directory
cd ..

# Step 9: Display success message
echo -e "${GREEN}========================================${NC}"
echo -e "${GREEN}Build completed successfully!${NC}"
echo -e "${GREEN}========================================${NC}"

# Step 10: Ask if user wants to run the game
echo -e "${YELLOW}Do you want to run the game now? (y/n)${NC}"
read -r response

if [[ "$response" == "y" || "$response" == "Y" ]]; then
    echo -e "${GREEN}Starting the game...${NC}"
    echo -e "${YELLOW}Running: python3 gameEngine.py --mode aivai --circle student_cpp --square student_cpp${NC}"
    # This command now correctly loads your C++ bot
    python3 gameEngine.py --mode aivai --circle student_cpp --square student_cpp
else
    echo -e "${GREEN}Setup complete! You can run the game later with:${NC}"
    echo -e "${YELLOW}python3 gameEngine.py --mode aivai --circle student_cpp --square student_cpp${NC}"
fi