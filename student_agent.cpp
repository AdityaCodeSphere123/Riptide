#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include "student_agent.hpp" // Main header
#include <iostream> // For logging

// --- Namespaces ---
using namespace std;
namespace py = pybind11;

// --- Constants ---
const int MAX_BOARD_ROWS = 17;
const int MAX_BOARD_COLS = 16;

/**
 * @brief Constructor
 */
StudentAgent::StudentAgent(std::string side) 
    : MY_SIDE(std::move(side)), rng(1337)
{
    OPP_SIDE = (MY_SIDE == "circle") ? "square" : "circle";
    initialize_zobrist_table(MAX_BOARD_ROWS, MAX_BOARD_COLS);
}

/**
 * @brief Main 'choose' function (the entry point)
 */
Move StudentAgent::choose(const Board& board, 
                          int rows, 
                          int cols, 
                          const std::vector<int>& score_cols, 
                          float current_player_time, 
                          float opponent_time) 
{
    // --- Reset logging variables (from friend's code) ---
    this->nodes_visited = 0; 
    this->internal_nodes_visited = 0;
    this->beta_cutoffs = 0;
    this->alpha_updates = 0;
    this->time_in_evaluate_ms = std::chrono::duration<double, std::milli>::zero();
    this->time_in_movegen_ms = std::chrono::duration<double, std::milli>::zero();
    this->root_move_logs.clear();
    
    // --- Clear Transposition Table for the new turn ---
    this->transposition_table.clear();

    // 1. Initialize Heuristic Grids (if board size changed)
    if (this->distance_grid_circle.empty() || this->distance_grid_circle.size() != rows) {
        generate_distance_grids(rows, cols, score_cols);
        generate_gradient_grids(rows, cols, score_cols); // <-- NEW
    }

    // 2. Setup
    double time_left = (current_player_time > 0.0f) ? current_player_time : 60.0;
    int depth = 3; 
    if (time_left < 5.0) depth = 1;
    else if (time_left < 15.0) depth = 2;

    PieceMap my_pieces, opp_pieces;
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            if (!board[y][x].empty()) {
                (board[y][x].at("owner") == this->MY_SIDE ? my_pieces : opp_pieces)[{x, y}] = board[y][x];
            }
        }
    }
    
    uint64_t current_hash = calculate_zobrist_hash(board, rows, cols);
    game_history_hashes.insert(current_hash);
    
    // 3. Call Minimax
    Board search_board = board;
    int search_depth = depth;
    auto result = this->minimax(
        search_board, my_pieces, opp_pieces, 
        depth, this->MY_SIDE, 
        -1e18, 1e18, 
        game_history_hashes, search_depth,
        rows, cols, score_cols
    );
    Move best_move = result.first;

    // 4. Update Zobrist History
    Board next_board_state = board;
    if (!best_move.action.empty()) {
        if (best_move.action == "move") {
            pair<int, int> from = {best_move.from[0], best_move.from[1]};
            pair<int, int> to   = {best_move.to[0], best_move.to[1]};
            if(in_bounds(from.first, from.second, cols, rows) && in_bounds(to.first, to.second, cols, rows)) {
                Piece piece_to_move = next_board_state[from.second][from.first];
                next_board_state[to.second][to.first] = piece_to_move;
                next_board_state[from.second][from.first].clear();
            }
        } else if (best_move.action == "push") {
            pair<int, int> from = {best_move.from[0], best_move.from[1]};
            pair<int, int> to   = {best_move.to[0],   best_move.to[1]};
            pair<int, int> pushed_to = {best_move.pushed_to[0], best_move.pushed_to[1]};
            if(in_bounds(from.first, from.second, cols, rows) && in_bounds(to.first, to.second, cols, rows) && in_bounds(pushed_to.first, pushed_to.second, cols, rows)) {
                Piece pushing_piece = next_board_state[from.second][from.first];
                Piece pushed_piece  = next_board_state[to.second][to.first];
                next_board_state[pushed_to.second][pushed_to.first] = pushed_piece;
                if (piece_is_river(pushing_piece)) {
                    pushing_piece["side"] = "stone";
                    pushing_piece.erase("orientation");
                }
                next_board_state[to.second][to.first] = pushing_piece;
                next_board_state[from.second][from.first].clear();
            }
        } else if (best_move.action == "flip") {
            pair<int, int> from = {best_move.from[0], best_move.from[1]};
            if(in_bounds(from.first, from.second, cols, rows)) {
                Piece& piece_to_flip = next_board_state[from.second][from.first];
                if (piece_is_river(piece_to_flip)) {
                    piece_to_flip["side"] = "stone";
                    piece_to_flip.erase("orientation");
                } else {
                    piece_to_flip["side"] = "river";
                    piece_to_flip["orientation"] = best_move.orientation;
                }
            }
        } else if (best_move.action == "rotate") {
            pair<int, int> from = {best_move.from[0], best_move.from[1]};
            if(in_bounds(from.first, from.second, cols, rows)) {
                next_board_state[from.second][from.first]["orientation"] = best_move.orientation;
            }
        }
    }

    uint64_t next_hash = calculate_zobrist_hash(next_board_state, rows, cols);
    game_history_hashes.insert(next_hash);
    
    return best_move;
}

// --- Zobrist Helper Implementations ---

int StudentAgent::get_piece_index(const Piece& piece) {
    const string& owner = piece_owner(piece); // Use helper
    const string& side = piece_is_stone(piece) ? "stone" : "river"; // Use helper
    if (owner == "circle") {
        if (side == "stone") return 0;
        if (piece.find("orientation") == piece.end() || piece.at("orientation") == "horizontal") return 1;
        return 2; // Circle River Vertical
    } else { // Square
        if (side == "stone") return 3;
        if (piece.find("orientation") == piece.end() || piece.at("orientation") == "horizontal") return 4;
        return 5; // Square River Vertical
    }
}

void StudentAgent::initialize_zobrist_table(int max_rows, int max_cols) {
    const int NUM_SQUARES = max_rows * max_cols;
    const int NUM_PIECE_TYPES = 6;
    zobrist_table.resize(NUM_SQUARES, std::vector<uint64_t>(NUM_PIECE_TYPES));
    for (int i = 0; i < NUM_SQUARES; ++i) {
        for (int j = 0; j < NUM_PIECE_TYPES; ++j) {
            zobrist_table[i][j] = rng();
        }
    }
}

uint64_t StudentAgent::calculate_zobrist_hash(const Board& board, int rows, int cols) {
    uint64_t hash = 0;
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            if (!board[y][x].empty()) {
                int square_index = y * cols + x;
                if (square_index < zobrist_table.size()) {
                    int piece_index = get_piece_index(board[y][x]);
                    hash ^= zobrist_table[square_index][piece_index];
                }
            }
        }
    }
    return hash;
}

// --- PYBIND11 Module Definition ---
PYBIND11_MODULE(student_agent_module, m) {
    py::class_<Move>(m, "Move")
        .def(py::init<>()) 
        .def_readwrite("action", &Move::action)
        .def_readwrite("from_pos", &Move::from)
        .def_readwrite("to_pos", &Move::to)
        .def_readwrite("pushed_to", &Move::pushed_to)
        .def_readwrite("orientation", &Move::orientation);

    py::class_<StudentAgent>(m, "StudentAgent")
        .def(py::init<std::string>())
        .def("choose", &StudentAgent::choose);
}