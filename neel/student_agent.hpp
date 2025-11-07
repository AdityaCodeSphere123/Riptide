#pragma once

#include "agent.hpp"
#include <string>
#include <vector>
#include <map>
#include <utility>
#include <array>
#include <chrono>
#include <cstdint> // For uint64_t
#include <set>     // For std::set

using namespace std;

class StudentAgent {
public:
    explicit StudentAgent(std::string player_side)
        : MY_SIDE(std::move(player_side)) {
        OPP_SIDE = (MY_SIDE == "circle") ? "square" : "circle";
        initialize_zobrist_table(); // Initialize Zobrist table on creation
    }

    // Member functions defined in minimax.cpp
    double evaluate(Board& board, PieceMap& my_pieces, PieceMap& opp_pieces);
    std::pair<Move,double> minimax(Board& board,
                                   PieceMap& my_pieces,
                                   PieceMap& opp_pieces,
                                   int depth,
                                   std::string owner,
                                   double alpha, double beta,
                                   const std::set<uint64_t>& history, int search_depth);

    // Member function defined in student_agent.cpp
    Move choose(const Board& board, int rows, int cols,
                const std::vector<int>& score_cols,
                float current_player_time,
                float opponent_time);

    // Public member variables
    std::string MY_SIDE;
    std::string OPP_SIDE;

private:
    // --- Zobrist Hashing Data ---
    std::vector<std::vector<uint64_t>> zobrist_table;
    std::set<uint64_t> game_history_hashes; // Persistent history for draw detection

    // --- Zobrist Helper Functions ---
    void initialize_zobrist_table();
    uint64_t calculate_zobrist_hash(const Board& board, int rows, int cols);
    int get_piece_index(const Piece& piece);
};