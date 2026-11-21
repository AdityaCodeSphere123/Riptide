// student_agent.hpp - Python-facing agent for Rivers & Stones.
#pragma once

#include <string>
#include <unordered_set>
#include <vector>

#include "agent.hpp"
#include "rules.hpp"
#include "search.hpp"

/**
 * StudentAgent: converts the engine's board into the compact rs::Game, runs an
 * iterative-deepening alpha-beta search, and converts the chosen move back.
 */
class StudentAgent {
public:
    explicit StudentAgent(std::string player_side);

    // Main decision function, called once per turn by the game engine.
    Move choose(const Board& board, int rows, int cols,
                const std::vector<int>& score_cols,
                float current_player_time,
                float opponent_time);

    // All legal moves for `player` (used by the rules test in tools/).
    std::vector<Move> legal_moves(const Board& board, int rows, int cols,
                                  const std::vector<int>& score_cols,
                                  const std::string& player);

    // Board (one digit per cell, see rules.hpp) after each legal move, in legal_moves order.
    // Also verifies that undoing each move restores the position exactly.
    std::vector<std::string> boards_after_moves(const Board& board, int rows, int cols,
                                                const std::vector<int>& score_cols,
                                                const std::string& player);

    // Summary of the last search: depth, score, nodes, time.
    std::string last_info() const { return last_info_; }

    std::string MY_SIDE;
    std::string OPP_SIDE;

private:
    void load(rs::Game& g, const Board& board, int rows, int cols,
              const std::vector<int>& score_cols, int to_move) const;
    Move to_engine_move(const rs::Game& g, const rs::Mv& m) const;

    int me_;
    rs::Searcher searcher_;
    std::unordered_set<uint64_t> history_;  // positions seen in this game
    std::string last_info_;
    double reserve_ = -1;  // clock reserve the search never touches (set on the first move)
};
