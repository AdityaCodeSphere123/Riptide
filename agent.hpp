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
    // Default and convenience constructors
    Move() = default;
    Move(const std::string& action_, const std::vector<int>& from_,
         const std::vector<int>& to_, const std::vector<int>& pushed_to_,
         const std::string& orientation_)
        : action(action_), from(from_), to(to_), pushed_to(pushed_to_), orientation(orientation_) {}
};
class Agent {
protected:
    string side; // "circle" or "square"
    
public:
    Agent(const string& s) : side(s) {}
    virtual ~Agent() = default;
};

#endif // AGENT_HPP