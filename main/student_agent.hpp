#pragma once

#include "agent.hpp"
#include <string>
#include <vector>
#include <map>
#include <utility>
#include <array>
#include <chrono>
#include <cstdint>
#include <set>

using namespace std;

/**
 * StudentAgent: AI agent for Rivers and Stones game
 * Implements minimax search with alpha-beta pruning and advanced evaluation
 */
class StudentAgent {
public:
    explicit StudentAgent(std::string player_side)
        : MY_SIDE(std::move(player_side)) {
        OPP_SIDE = (MY_SIDE == "circle") ? "square" : "circle";
        init_zobrist_hashing();
    }

    // Main decision function - chooses best move for current board state
    Move choose(const Board& board, int rows, int cols,
                const std::vector<int>& score_cols,
                float current_player_time,
                float opponent_time);

    // Public member variables for player identification
    std::string MY_SIDE;
    std::string OPP_SIDE;

private:
    // ===== MINIMAX SEARCH =====
    // Core minimax algorithm with alpha-beta pruning
    std::pair<Move, double> minimax_search(
        Board& board,
        PieceMap& my_pieces,
        PieceMap& opp_pieces,
        int depth,
        std::string current_player,
        double alpha,
        double beta,
        const std::set<uint64_t>& position_history,
        int initial_depth);

    // ===== EVALUATION FUNCTIONS =====
    // Main board evaluation function
    double evaluate_position(
        Board& board,
        PieceMap& my_pieces,
        PieceMap& opp_pieces);

    // ===== MOVE GENERATION =====
    // Generate all legal moves for a player
    std::vector<Move> generate_moves(
        const Board& board,
        const PieceMap& player_pieces,
        const std::string& player,
        int rows,
        int cols);

    // Generate moves for a specific piece
    std::vector<Move> generate_piece_moves(
        const Board& board,
        int x, int y,
        const Piece& piece,
        const std::string& player,
        int rows, int cols);

    // ===== MOVE EXECUTION AND UNDO =====
    // Apply a move to the board (modifies board state)
    void apply_move(
        Board& board,
        PieceMap& my_pieces,
        PieceMap& opp_pieces,
        const Move& move,
        const std::string& player);

    // Undo a previously applied move (restores board state)
    void undo_move(
        Board& board,
        PieceMap& my_pieces,
        PieceMap& opp_pieces,
        const Move& move,
        const std::string& player,
        const Piece& saved_from_piece,
        const Piece& saved_to_piece,
        const Piece& saved_pushed_piece);

    // ===== RIVER MOVEMENT LOGIC =====
    // Calculate all positions reachable via river network
    std::vector<std::pair<int, int>> compute_river_destinations(
        const Board& board,
        int start_x, int start_y,
        int rows, int cols,
        const std::string& player);

    // ===== ZOBRIST HASHING FOR TRANSPOSITION =====
    // Initialize random values for Zobrist hashing
    void init_zobrist_hashing();
    
    // Calculate hash for current board position
    uint64_t compute_board_hash(const Board& board, int rows, int cols);
    
    // Get piece type index for hashing
    int get_piece_type_index(const Piece& piece);

    // Zobrist hash table and game history
    std::vector<std::vector<uint64_t>> zobrist_table;
    std::set<uint64_t> game_position_history;

    // ===== HELPER FUNCTIONS =====
    // Check if position is within board bounds
    inline bool is_valid_position(int x, int y, int rows, int cols) const {
        return x >= 0 && x < cols && y >= 0 && y < rows;
    }

    // Check if position is in my scoring area
    inline bool is_my_goal(int x, int y, int rows, int cols) const {
        if (x < 4 || x > 7) return false;
        return (MY_SIDE == "circle") ? (y == 2) : (y == rows - 3);
    }

    // Check if position is in opponent's scoring area
    inline bool is_opponent_goal(int x, int y, int rows, int cols) const {
        if (x < 4 || x > 7) return false;
        return (MY_SIDE == "circle") ? (y == rows - 3) : (y == 2);
    }
};