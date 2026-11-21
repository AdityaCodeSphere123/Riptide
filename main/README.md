#  C++ Sample Files

It contains following files. You are allowed to create the files of your own. But player file must be named at student_agent.py

- student_agent_cpp.py - Serves as a wrapper between python and c++.
- student_agent.cpp - Can be used to write your c++ code.
- CMakeLists.txt - CMake file

## Dependencies
pybind11

## Installation
```sh
pip install pybind11
```

## Setting up the C++ Agent

```sh
mkdir build && cd build
cmake .. -Dpybind11_DIR=$(python3 -m pybind11 --cmakedir) \
 -DCMAKE_C_COMPILER=gcc \
 -DCMAKE_CXX_COMPILER=g++
```
Run:

```sh
make
cd ..
```

## Running for a C++ program.

You need to use student_cpp rather than student for this case.

```sh
python gameEngine.py --mode aivai --circle random --square student_cpp
```

## Strong C++ bot (rules.cpp / search.cpp / student_agent.cpp)

- `rules.cpp` - compact board and exact game rules (verified against `gameEngine.py` by `tools/test_rules.py`)
- `search.cpp` - iterative-deepening alpha-beta (PVS, transposition table, killer/history ordering,
  late-move reductions, quiescence search on scoring moves) and the evaluation
- `student_agent.cpp` - glue for the engine and pybind11 bindings

Build: `./compile.sh` (from this folder). Play against it with a longer clock, e.g.

```sh
python3 gameEngine.py --mode hvai --circle student --square student_cpp --time 10   # you are circle
```

In `hvai` mode, a non-random `--circle` makes you the circle player and the bot plays square.
Environment knobs: `STONES_MAX_THINK=10` (max seconds per move, default 5), `STONES_VERBOSE=1`
(print search depth/score each move).

Tools: `python3 tools/arena.py .:student_agent_cpp .:agent:RandomAgent --games 4` runs headless matches;
`python3 tools/test_rules.py` cross-checks the move generator with the engine.
