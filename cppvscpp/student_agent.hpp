// student_agent.hpp
#pragma once

#include <vector>
#include <map>
#include <string>
#include <set>
#include <utility>
#include <cstdint>
#include <chrono> // <<< ADDED: Make sure chrono is included for duration types

#include "agent.hpp"  // must provide struct Move { std::string action; std::vector<int> from,to,pushed_to; std::string orientation; }

// Basic piece/board aliases shared by student_agent.cpp and minimax.cpp
using Piece    = std::map<std::string, std::string>;
using Board    = std::vector<std::vector<Piece>>;
using PieceMap = std::map<std::pair<int,int>, Piece>;

// <<< ADDED: Struct to hold root move log data >>>
struct RootMoveLog {
    Move mv;
    double eval;
    double alpha;
    double beta;
};

// <<< NEW: Define a struct for the minimax return type >>>
struct MinimaxResult {
    Move best_move;
    double eval;
    std::vector<Move> principal_variation; // The sequence of best moves
    double fast_move_score; // <<< ADDED: For fast tie-breaking
};

class StudentAgent {
private:
    uint64_t nodes_visited;
    uint64_t internal_nodes_visited; // <<< ADDED
    uint64_t beta_cutoffs;           // <<< ADDED
    uint64_t alpha_updates;          // <<< ADDED
    std::chrono::duration<double, std::milli> time_in_evaluate_ms;
    std::chrono::duration<double, std::milli> time_in_movegen_ms;
public:
    // Construct with side: "circle" or "square"
    explicit StudentAgent(std::string side)
        : MY_SIDE(std::move(side)),
          OPP_SIDE(MY_SIDE == "circle" ? "square" : "circle") {
        initialize_zobrist_table();
    }
  

    // Main entry: pick a move
    Move choose(const Board& board, int rows, int cols,
                const std::vector<int>&,
                float current_player_time, float);

    // Static evaluation (used by minimax and for tie-breaks)
    double evaluate(Board& board, PieceMap& my_pieces, PieceMap& opp_pieces);

    // Alpha–beta minimax (returns {best_move, eval})
    // <<< MODIFIED: Change the return type of minimax >>>
    MinimaxResult minimax(Board& board,
                          PieceMap& my_pieces,
                          PieceMap& opp_pieces,
                          int depth,
                          std::string owner,
                          double alpha,
                          double beta,
                          const std::set<std::uint64_t>& repetition_history,
                          int search_depth);

    // Zobrist hashing helpers
    void initialize_zobrist_table();
    int  get_piece_index(const Piece& piece);
    std::uint64_t calculate_zobrist_hash(const Board& board, int rows, int cols);

    // Public so helper functions in student_agent.cpp can read them directly
    std::string MY_SIDE;  // "circle" or "square"
    std::string OPP_SIDE; // opposite of MY_SIDE

    // Repetition detection (store seen hashes across turns)
    std::set<std::uint64_t> game_history_hashes;

    // Zobrist table: [square_index][piece_type] -> random 64-bit
    std::vector<std::vector<std::uint64_t>> zobrist_table;

    // <<< ADDED: Member to store root move logs >>>
    std::vector<RootMoveLog> root_move_logs;
};