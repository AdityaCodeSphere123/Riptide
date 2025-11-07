// student_agent.cpp
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include <algorithm>
#include <queue>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include <map>
#include <iostream>
#include <random>
#include "student_agent.hpp"

using std::pair;
using std::string;
using std::vector;
using std::set;
using std::queue;

namespace py = pybind11;

// Direction vectors for adjacent cell movement (up, down, left, right)
static const vector<pair<int,int>> DIRECTIONS = {{1,0}, {-1,0}, {0,1}, {0,-1}};

// ==================== ZOBRIST HASHING ====================

/**
 * Initialize Zobrist hash table with random 64-bit values
 * Used for position transposition detection to avoid repeated states
 */
void StudentAgent::init_zobrist_hashing() {
    const int MAX_BOARD_SIZE = 17 * 16;  // Largest possible board
    const int NUM_PIECE_TYPES = 6;  // Circle stone/river-h/river-v, Square stone/river-h/river-v
    
    std::mt19937_64 rng(42);  // Fixed seed for reproducibility
    
    zobrist_table.resize(MAX_BOARD_SIZE);
    for (int i = 0; i < MAX_BOARD_SIZE; ++i) {
        zobrist_table[i].resize(NUM_PIECE_TYPES);
        for (int j = 0; j < NUM_PIECE_TYPES; ++j) {
            zobrist_table[i][j] = rng();
        }
    }
}

/**
 * Map piece to unique index for Zobrist hashing
 * Returns: 0-2 for circle (stone, river-h, river-v), 3-5 for square
 */
int StudentAgent::get_piece_type_index(const Piece& piece) {
    const string& owner = piece.at("owner");
    const string& side = piece.at("side");
    
    if (owner == "circle") {
        if (side == "stone") return 0;
        return (piece.at("orientation") == "horizontal") ? 1 : 2;
    } else {
        if (side == "stone") return 3;
        return (piece.at("orientation") == "horizontal") ? 4 : 5;
    }
}

/**
 * Compute Zobrist hash for current board configuration
 * XOR of all piece hashes - allows incremental updates
 */
uint64_t StudentAgent::compute_board_hash(const Board& board, int rows, int cols) {
    uint64_t hash = 0;
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            if (!board[y][x].empty()) {
                int square_idx = y * cols + x;
                int piece_idx = get_piece_type_index(board[y][x]);
                hash ^= zobrist_table[square_idx][piece_idx];
            }
        }
    }
    return hash;
}

// ==================== RIVER MOVEMENT ====================

/**
 * Calculate all positions reachable from a river tile via river network
 * Uses BFS to explore connected rivers and find all landing spots
 * 
 * @param board Current board state
 * @param start_x, start_y Starting river position
 * @param player Player making the move (for goal restriction)
 * @return Vector of (x, y) positions where a piece can land
 */
vector<pair<int, int>> StudentAgent::compute_river_destinations(
    const Board& board,
    int start_x, int start_y,
    int rows, int cols,
    const string& player) {
    
    vector<pair<int, int>> destinations;
    set<pair<int, int>> visited;
    queue<pair<int, int>> to_explore;
    
    to_explore.push({start_x, start_y});
    visited.insert({start_x, start_y});
    
    while (!to_explore.empty()) {
        auto [rx, ry] = to_explore.front();
        to_explore.pop();
        
        if (!is_valid_position(rx, ry, rows, cols)) continue;
        
        const auto& cell = board[ry][rx];
        if (cell.empty() || cell.at("side") != "river") continue;
        
        // Get flow directions based on river orientation
        string orientation = cell.at("orientation");
        vector<pair<int,int>> flow_dirs = (orientation == "horizontal") 
            ? vector<pair<int,int>>{{1,0}, {-1,0}}
            : vector<pair<int,int>>{{0,1}, {0,-1}};
        
        // Explore along flow direction
        for (auto [dx, dy] : flow_dirs) {
            int nx = rx + dx;
            int ny = ry + dy;
            
            while (is_valid_position(nx, ny, rows, cols)) {
                // Cannot enter opponent's scoring area
                if (is_opponent_goal(nx, ny, rows, cols)) break;
                
                const auto& next_cell = board[ny][nx];
                
                if (next_cell.empty()) {
                    // Empty cell - can land here
                    destinations.push_back({nx, ny});
                    nx += dx;
                    ny += dy;
                } else if (next_cell.at("side") == "river") {
                    // Another river - explore it if not visited
                    if (!visited.count({nx, ny})) {
                        visited.insert({nx, ny});
                        to_explore.push({nx, ny});
                    }
                    break;
                } else {
                    // Stone blocking - stop
                    break;
                }
            }
        }
    }
    
    // Remove duplicates
    std::sort(destinations.begin(), destinations.end());
    destinations.erase(std::unique(destinations.begin(), destinations.end()), destinations.end());
    
    return destinations;
}

// ==================== MOVE GENERATION ====================

/**
 * Generate all legal moves for a specific piece
 */
vector<Move> StudentAgent::generate_piece_moves(
    const Board& board,
    int x, int y,
    const Piece& piece,
    const string& player,
    int rows, int cols) {
    
    vector<Move> moves;
    const string& side = piece.at("side");
    
    if (side == "stone") {
        // ===== STONE MOVES =====
        
        // 1. Simple adjacent moves
        for (auto [dx, dy] : DIRECTIONS) {
            int nx = x + dx;
            int ny = y + dy;
            
            if (!is_valid_position(nx, ny, rows, cols)) continue;
            if (is_opponent_goal(nx, ny, rows, cols)) continue;
            
            if (board[ny][nx].empty()) {
                moves.push_back(Move{"move", {x, y}, {nx, ny}, {}, ""});
            } else if (board[ny][nx].at("owner") != player && 
                       board[ny][nx].at("side") == "stone") {
                // 2. Push opponent stone
                int px = nx + dx;
                int py = ny + dy;
                if (is_valid_position(px, py, rows, cols) && 
                    board[py][px].empty() &&
                    !is_opponent_goal(px, py, rows, cols)) {
                    moves.push_back(Move{"push", {x, y}, {nx, ny}, {px, py}, ""});
                }
            }
        }
        
        // 3. River movement
        for (auto [dx, dy] : DIRECTIONS) {
            int rx = x + dx;
            int ry = y + dy;
            
            if (!is_valid_position(rx, ry, rows, cols)) continue;
            if (board[ry][rx].empty() || board[ry][rx].at("side") != "river") continue;
            
            auto landings = compute_river_destinations(board, rx, ry, rows, cols, player);
            for (auto [lx, ly] : landings) {
                moves.push_back(Move{"move", {x, y}, {lx, ly}, {}, ""});
            }
        }
        
        // 4. Flip stone to river
        moves.push_back(Move{"flip", {x, y}, {}, {}, "horizontal"});
        moves.push_back(Move{"flip", {x, y}, {}, {}, "vertical"});
        
    } else {
        // ===== RIVER MOVES =====
        
        // 1. Simple adjacent moves
        for (auto [dx, dy] : DIRECTIONS) {
            int nx = x + dx;
            int ny = y + dy;
            
            if (!is_valid_position(nx, ny, rows, cols)) continue;
            if (is_opponent_goal(nx, ny, rows, cols)) continue;
            
            if (board[ny][nx].empty()) {
                moves.push_back(Move{"move", {x, y}, {nx, ny}, {}, ""});
            }
        }
        
        // 2. Push opponent stone with river (river becomes stone after pushing)
        string orientation = piece.at("orientation");
        vector<pair<int,int>> push_dirs = (orientation == "horizontal")
            ? vector<pair<int,int>>{{1,0}, {-1,0}}
            : vector<pair<int,int>>{{0,1}, {0,-1}};
        
        for (auto [dx, dy] : push_dirs) {
            int nx = x + dx;
            int ny = y + dy;
            
            if (!is_valid_position(nx, ny, rows, cols)) continue;
            if (board[ny][nx].empty() || board[ny][nx].at("side") != "stone") continue;
            if (board[ny][nx].at("owner") == player) continue;
            
            // Can push along river flow - explore network
            auto push_destinations = compute_river_destinations(board, x, y, rows, cols, player);
            for (auto [px, py] : push_destinations) {
                moves.push_back(Move{"push", {x, y}, {nx, ny}, {px, py}, ""});
            }
        }
        
        // 3. Flip river to stone
        moves.push_back(Move{"flip", {x, y}, {}, {}, ""});
        
        // 4. Rotate river
        string new_orientation = (orientation == "horizontal") ? "vertical" : "horizontal";
        moves.push_back(Move{"rotate", {x, y}, {}, {}, new_orientation});
    }
    
    return moves;
}

/**
 * Generate all legal moves for a player
 */
vector<Move> StudentAgent::generate_moves(
    const Board& board,
    const PieceMap& player_pieces,
    const string& player,
    int rows, int cols) {
    
    vector<Move> all_moves;
    
    for (const auto& [pos, piece] : player_pieces) {
        int x = pos.first;
        int y = pos.second;
        
        auto piece_moves = generate_piece_moves(board, x, y, piece, player, rows, cols);
        all_moves.insert(all_moves.end(), piece_moves.begin(), piece_moves.end());
    }
    
    return all_moves;
}

// ==================== MOVE EXECUTION ====================

/**
 * Apply a move to the board (modifies board and piece maps)
 */
void StudentAgent::apply_move(
    Board& board,
    PieceMap& my_pieces,
    PieceMap& opp_pieces,
    const Move& move,
    const string& player) {
    
    pair<int, int> from_pos = {move.from[0], move.from[1]};
    PieceMap& player_pieces = (player == MY_SIDE) ? my_pieces : opp_pieces;
    PieceMap& opponent_pieces = (player == MY_SIDE) ? opp_pieces : my_pieces;
    
    if (move.action == "move") {
        pair<int, int> to_pos = {move.to[0], move.to[1]};
        
        Piece piece = board[from_pos.second][from_pos.first];
        board[to_pos.second][to_pos.first] = piece;
        board[from_pos.second][from_pos.first].clear();
        
        player_pieces.erase(from_pos);
        player_pieces[to_pos] = piece;
        
    } else if (move.action == "push") {
        pair<int, int> to_pos = {move.to[0], move.to[1]};
        pair<int, int> pushed_pos = {move.pushed_to[0], move.pushed_to[1]};
        
        Piece pusher = board[from_pos.second][from_pos.first];
        Piece pushed = board[to_pos.second][to_pos.first];
        
        // If river pushes, it becomes stone
        if (pusher.at("side") == "river") {
            pusher["side"] = "stone";
            pusher.erase("orientation");
        }
        
        board[pushed_pos.second][pushed_pos.first] = pushed;
        board[to_pos.second][to_pos.first] = pusher;
        board[from_pos.second][from_pos.first].clear();
        
        player_pieces.erase(from_pos);
        player_pieces[to_pos] = pusher;
        opponent_pieces.erase(to_pos);
        opponent_pieces[pushed_pos] = pushed;
        
    } else if (move.action == "flip") {
        Piece& piece = board[from_pos.second][from_pos.first];
        
        if (piece.at("side") == "river") {
            piece["side"] = "stone";
            piece.erase("orientation");
        } else {
            piece["side"] = "river";
            piece["orientation"] = move.orientation;
        }
        
        player_pieces[from_pos] = piece;
        
    } else if (move.action == "rotate") {
        board[from_pos.second][from_pos.first]["orientation"] = move.orientation;
        player_pieces[from_pos]["orientation"] = move.orientation;
    }
}

/**
 * Undo a move (restores previous board state)
 */
void StudentAgent::undo_move(
    Board& board,
    PieceMap& my_pieces,
    PieceMap& opp_pieces,
    const Move& move,
    const string& player,
    const Piece& saved_from_piece,
    const Piece& saved_to_piece,
    const Piece& saved_pushed_piece) {
    
    pair<int, int> from_pos = {move.from[0], move.from[1]};
    PieceMap& player_pieces = (player == MY_SIDE) ? my_pieces : opp_pieces;
    PieceMap& opponent_pieces = (player == MY_SIDE) ? opp_pieces : my_pieces;
    
    if (move.action == "move") {
        pair<int, int> to_pos = {move.to[0], move.to[1]};
        
        board[from_pos.second][from_pos.first] = saved_from_piece;
        board[to_pos.second][to_pos.first] = saved_to_piece;
        
        player_pieces.erase(to_pos);
        player_pieces[from_pos] = saved_from_piece;
        
    } else if (move.action == "push") {
        pair<int, int> to_pos = {move.to[0], move.to[1]};
        pair<int, int> pushed_pos = {move.pushed_to[0], move.pushed_to[1]};
        
        board[from_pos.second][from_pos.first] = saved_from_piece;
        board[to_pos.second][to_pos.first] = saved_to_piece;
        board[pushed_pos.second][pushed_pos.first].clear();
        
        player_pieces.erase(to_pos);
        player_pieces[from_pos] = saved_from_piece;
        opponent_pieces.erase(pushed_pos);
        opponent_pieces[to_pos] = saved_to_piece;
        
    } else if (move.action == "flip" || move.action == "rotate") {
        board[from_pos.second][from_pos.first] = saved_from_piece;
        player_pieces[from_pos] = saved_from_piece;
    }
}

// ==================== MAIN CHOOSE FUNCTION ====================

/**
 * Main decision-making function called by game engine
 * Determines best move using minimax with alpha-beta pruning
 */
Move StudentAgent::choose(const Board& board, int rows, int cols,
                          const std::vector<int>&,
                          float current_player_time, float) {
    
    // Adaptive depth based on time remaining
    double time_remaining = (current_player_time > 0.0f) ? current_player_time : 60.0;
    int search_depth;
    if (time_remaining > 30.0) {
        search_depth = 4;
    } else if (time_remaining > 15.0) {
        search_depth = 3;
    } else if (time_remaining > 5.0) {
        search_depth = 2;
    } else {
        search_depth = 1;
    }
    
    // Build piece maps
    PieceMap my_pieces, opp_pieces;
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            if (!board[y][x].empty()) {
                if (board[y][x].at("owner") == MY_SIDE) {
                    my_pieces[{x, y}] = board[y][x];
                } else {
                    opp_pieces[{x, y}] = board[y][x];
                }
            }
        }
    }
    
    // Add current position to history for draw detection
    uint64_t current_hash = compute_board_hash(board, rows, cols);
    game_position_history.insert(current_hash);
    
    // Run minimax search
    Board search_board = board;
    auto [best_move, score] = minimax_search(
        search_board, my_pieces, opp_pieces,
        search_depth, MY_SIDE,
        -1e9, 1e9,
        game_position_history,
        search_depth
    );
    
    // Update history with resulting position
    Board next_board = board;
    if (!best_move.action.empty()) {
        apply_move(next_board, my_pieces, opp_pieces, best_move, MY_SIDE);
        uint64_t next_hash = compute_board_hash(next_board, rows, cols);
        game_position_history.insert(next_hash);
    }
    
    return best_move;
}

// ==================== PYTHON BINDINGS ====================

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