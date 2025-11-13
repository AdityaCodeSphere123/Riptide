#ifndef AGENT_HPP
#define AGENT_HPP

#include <vector>
#include <map>
#include <string>
#include <utility>

// Type aliases for clarity
using Piece = std::map<std::string, std::string>;
using PieceMap = std::map<std::pair<int, int>, Piece>;
using Board = std::vector<std::vector<Piece>>;

// Move structure to be passed between C++ and Python
struct Move {
    std::string action;
    std::vector<int> from;
    std::vector<int> to;
    std::vector<int> pushed_to;
    std::string orientation;
};

#endif // AGENT_HPP
