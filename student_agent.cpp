#include "student_agent.hpp"
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include <algorithm>
#include <queue>
#include <random>
#include <cmath>
#include <limits>
#include <chrono>

namespace py = pybind11;

// Constants
const vector<pair<int,int>> DIRECTIONS = {{1,0}, {-1,0}, {0,1}, {0,-1}};
const int MAX_DEPTH_FAST = 2;
const int MAX_DEPTH_NORMAL = 3;
const int MAX_DEPTH_SLOW = 4;
const double TIME_THRESHOLD_FAST = 5.0;
const double TIME_THRESHOLD_NORMAL = 15.0;
const double INF = 1e9;

// ====================
// Initialization
// ====================

void StudentAgent::initialize_zobrist_table() {
    const int NUM_SQUARES = 17 * 16; // Max board size
    const int NUM_PIECE_TYPES = 6; // circle/square * stone/river_h/river_v
    std::mt19937_64 rng(12345); // Fixed seed for consistency
    
    zobrist_table.resize(NUM_SQUARES, vector<uint64_t>(NUM_PIECE_TYPES));
    for (int i = 0; i < NUM_SQUARES; ++i) {
        for (int j = 0; j < NUM_PIECE_TYPES; ++j) {
            zobrist_table[i][j] = rng();
        }
    }
}

void StudentAgent::initialize_eval_tables() {
    // Initialize position value table (rewards central positions)
    position_values = {
        {10, 15, 20, 25, 30, 35, 35, 30, 25, 20, 15, 10},
        {15, 25, 35, 45, 55, 60, 60, 55, 45, 35, 25, 15},
        {20, 35, 50, 65, 80, 85, 85, 80, 65, 50, 35, 20},
        {25, 45, 65, 80, 90, 95, 95, 90, 80, 65, 45, 25},
        {30, 50, 70, 85, 95, 100, 100, 95, 85, 70, 50, 30},
        {30, 50, 70, 85, 95, 100, 100, 95, 85, 70, 50, 30},
        {25, 45, 65, 80, 90, 95, 95, 90, 80, 65, 45, 25},
        {20, 35, 50, 65, 80, 85, 85, 80, 65, 50, 35, 20},
        {15, 25, 35, 45, 55, 60, 60, 55, 45, 35, 25, 15},
        {10, 15, 20, 25, 30, 35, 35, 30, 25, 20, 15, 10},
        {5, 10, 15, 20, 25, 30, 30, 25, 20, 15, 10, 5},
        {0, 5, 10, 15, 20, 25, 25, 20, 15, 10, 5, 0},
        {0, 0, 5, 10, 15, 20, 20, 15, 10, 5, 0, 0}
    };
    
    // Pre-compute distance tables for circles (goal at row 2)
    distance_to_goal_circle = {
        {6, 5, 4, 3, 2, 2, 2, 2, 3, 4, 5, 6},
        {5, 4, 3, 2, 1, 1, 1, 1, 2, 3, 4, 5},
        {4, 3, 2, 1, 0, 0, 0, 0, 1, 2, 3, 4},
        {5, 4, 3, 2, 1, 1, 1, 1, 2, 3, 4, 5},
        {6, 5, 4, 3, 2, 2, 2, 2, 3, 4, 5, 6},
        {7, 6, 5, 4, 3, 3, 3, 3, 4, 5, 6, 7},
        {8, 7, 6, 5, 4, 4, 4, 4, 5, 6, 7, 8},
        {9, 8, 7, 6, 5, 5, 5, 5, 6, 7, 8, 9},
        {10, 9, 8, 7, 6, 6, 6, 6, 7, 8, 9, 10},
        {11, 10, 9, 8, 7, 7, 7, 7, 8, 9, 10, 11},
        {12, 11, 10, 9, 8, 8, 8, 8, 9, 10, 11, 12},
        {13, 12, 11, 10, 9, 9, 9, 9, 10, 11, 12, 13},
        {14, 13, 12, 11, 10, 10, 10, 10, 11, 12, 13, 14}
    };
    
    // Distance table for squares (reverse of circles)
    distance_to_goal_square = distance_to_goal_circle;
    std::reverse(distance_to_goal_square.begin(), distance_to_goal_square.end());
}

// ====================
// Utility Functions
// ====================

bool StudentAgent::is_valid_position(int x, int y, int rows, int cols) {
    return x >= 0 && x < cols && y >= 0 && y < rows;
}

bool StudentAgent::is_my_score_area(int x, int y, const string& player, int rows, int cols) {
    const int score_start = (cols == 12) ? 4 : (cols == 14) ? 4 : 5;
    const int score_end = score_start + ((cols == 12) ? 3 : (cols == 14) ? 4 : 5);
    
    if (x < score_start || x > score_end) return false;
    return (player == "circle") ? (y == 2) : (y == rows - 3);
}

bool StudentAgent::is_opponent_score_area(int x, int y, const string& player, int rows, int cols) {
    const int score_start = (cols == 12) ? 4 : (cols == 14) ? 4 : 5;
    const int score_end = score_start + ((cols == 12) ? 3 : (cols == 14) ? 4 : 5);
    
    if (x < score_start || x > score_end) return false;
    return (player == "circle") ? (y == rows - 3) : (y == 2);
}

int StudentAgent::get_piece_index(const Piece& piece) {
    const string& owner = piece.at("owner");
    const string& side = piece.at("side");
    
    int base = (owner == "circle") ? 0 : 3;
    
    if (side == "stone") return base;
    if (piece.at("orientation") == "horizontal") return base + 1;
    return base + 2;
}

uint64_t StudentAgent::compute_hash(const Board& board, int rows, int cols) {
    uint64_t hash = 0;
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            if (!board[y][x].empty()) {
                int square_idx = y * cols + x;
                int piece_idx = get_piece_index(board[y][x]);
                hash ^= zobrist_table[square_idx][piece_idx];
            }
        }
    }
    return hash;
}

// ====================
// River Movement
// ====================

vector<pair<int,int>> StudentAgent::get_river_destinations(
    const Board& board, int x, int y, const string& owner, int rows, int cols) {
    
    vector<pair<int,int>> destinations;
    set<pair<int,int>> visited_rivers;
    queue<pair<int,int>> river_queue;
    
    river_queue.push({x, y});
    visited_rivers.insert({x, y});
    
    while (!river_queue.empty()) {
        auto [rx, ry] = river_queue.front();
        river_queue.pop();
        
        if (!board[ry][rx].empty() && board[ry][rx].at("side") == "river") {
            string orientation = board[ry][rx].at("orientation");
            vector<pair<int,int>> flow_dirs = (orientation == "horizontal") 
                ? vector<pair<int,int>>{{1,0}, {-1,0}} 
                : vector<pair<int,int>>{{0,1}, {0,-1}};
            
            for (auto [dx, dy] : flow_dirs) {
                int cx = rx + dx, cy = ry + dy;
                
                while (is_valid_position(cx, cy, rows, cols)) {
                    if (is_opponent_score_area(cx, cy, owner, rows, cols)) break;
                    
                    if (board[cy][cx].empty()) {
                        destinations.push_back({cx, cy});
                        cx += dx; cy += dy;
                    } else if (board[cy][cx].at("side") == "river" && 
                              visited_rivers.find({cx, cy}) == visited_rivers.end()) {
                        river_queue.push({cx, cy});
                        visited_rivers.insert({cx, cy});
                        break;
                    } else {
                        break;
                    }
                }
            }
        }
    }
    
    // Remove duplicates
    sort(destinations.begin(), destinations.end());
    destinations.erase(unique(destinations.begin(), destinations.end()), destinations.end());
    
    return destinations;
}

// ====================
// Move Generation
// ====================

vector<Move> StudentAgent::generate_moves(
    Board& board, int x, int y, const Piece& piece, 
    const string& owner, int rows, int cols) {
    
    vector<Move> moves;
    const string& side = piece.at("side");
    
    // Basic movement and pushes
    for (auto [dx, dy] : DIRECTIONS) {
        int nx = x + dx, ny = y + dy;
        
        if (!is_valid_position(nx, ny, rows, cols)) continue;
        if (is_opponent_score_area(nx, ny, owner, rows, cols)) continue;
        
        if (board[ny][nx].empty()) {
            // Simple move
            moves.push_back(Move("move", {x,y}, {nx,ny}, {}, ""));
        } else {
            const Piece& target = board[ny][nx];
            
            // Push logic
            if (side == "stone" && target.at("side") == "stone") {
                // Stone pushing stone
                int px = nx + dx, py = ny + dy;
                if (is_valid_position(px, py, rows, cols) && 
                    board[py][px].empty() &&
                    !is_opponent_score_area(px, py, target.at("owner"), rows, cols)) {
                    moves.push_back(Move("push", {x,y}, {nx,ny}, {px,py}, ""));
                }
            } else if (side == "river" && target.at("side") == "stone") {
                // River pushing stone - can push to any river destination
                auto push_destinations = get_river_destinations(board, nx, ny, owner, rows, cols);
                for (auto [px, py] : push_destinations) {
                    if (!is_opponent_score_area(px, py, target.at("owner"), rows, cols)) {
                        moves.push_back(Move("push", {x,y}, {nx,ny}, {px,py}, ""));
                    }
                }
            }
            
            // River movement through adjacent river
            if (target.at("side") == "river") {
                auto river_dests = get_river_destinations(board, nx, ny, owner, rows, cols);
                for (auto [rx, ry] : river_dests) {
                    moves.push_back(Move("move", {x,y}, {rx,ry}, {}, ""));
                }
            }
        }
    }
    
    // Flip moves
    if (side == "stone") {
        moves.push_back(Move("flip", {x,y}, {x,y}, {}, "horizontal"));
        moves.push_back(Move("flip", {x,y}, {x,y}, {}, "vertical"));
    } else {
        moves.push_back(Move("flip", {x,y}, {x,y}, {}, ""));
    }
    
    // Rotate move (rivers only)
    if (side == "river") {
        string new_orient = (piece.at("orientation") == "horizontal") ? "vertical" : "horizontal";
        moves.push_back(Move("rotate", {x,y}, {x,y}, {}, new_orient));
    }
    
    return moves;
}

vector<Move> StudentAgent::generate_all_moves(
    Board& board, PieceMap& pieces, const string& player, int rows, int cols) {
    
    vector<Move> all_moves;
    
    for (const auto& [pos, piece] : pieces) {
        if (piece.at("owner") == player) {
            auto moves = generate_moves(board, pos.first, pos.second, piece, player, rows, cols);
            all_moves.insert(all_moves.end(), moves.begin(), moves.end());
        }
    }
    
    return all_moves;
}

// ====================
// Tactical Analysis
// ====================

Move StudentAgent::find_immediate_win(const Board& board, const PieceMap& my_pieces, int rows, int cols) {
    for (const auto& [pos, piece] : my_pieces) {
        if (piece.at("side") != "stone") continue;
        
        int x = pos.first, y = pos.second;
        
        // Check direct moves to scoring area
        for (auto [dx, dy] : DIRECTIONS) {
            int nx = x + dx, ny = y + dy;
            
            if (is_valid_position(nx, ny, rows, cols) && 
                board[ny][nx].empty() &&
                is_my_score_area(nx, ny, MY_SIDE, rows, cols)) {
                return Move("move", {x,y}, {nx,ny}, {}, "");
            }
            
            // Check river-assisted moves
            if (is_valid_position(nx, ny, rows, cols) &&
                !board[ny][nx].empty() && 
                board[ny][nx].at("side") == "river") {
                
                auto destinations = get_river_destinations(board, nx, ny, MY_SIDE, rows, cols);
                for (auto [rx, ry] : destinations) {
                    if (is_my_score_area(rx, ry, MY_SIDE, rows, cols)) {
                        return Move("move", {x,y}, {rx,ry}, {}, "");
                    }
                }
            }
        }
    }
    
    return Move();
}

Move StudentAgent::block_immediate_threat(
    const Board& board, const PieceMap& my_pieces, 
    const PieceMap& opp_pieces, int rows, int cols) {
    
    // Check if opponent can score immediately
    for (const auto& [pos, piece] : opp_pieces) {
        if (piece.at("side") != "stone") continue;
        
        int x = pos.first, y = pos.second;
        
        for (auto [dx, dy] : DIRECTIONS) {
            int nx = x + dx, ny = y + dy;
            
            if (is_valid_position(nx, ny, rows, cols) && 
                board[ny][nx].empty() &&
                is_my_score_area(nx, ny, OPP_SIDE, rows, cols)) {
                
                // Try to block by moving our piece there
                for (const auto& [my_pos, my_piece] : my_pieces) {
                    int mx = my_pos.first, my = my_pos.second;
                    
                    // Can we move directly to block?
                    for (auto [mdx, mdy] : DIRECTIONS) {
                        int mnx = mx + mdx, mny = my + mdy;
                        if (mnx == nx && mny == ny) {
                            return Move("move", {mx,my}, {nx,ny}, {}, "");
                        }
                    }
                    
                    // Can we push opponent away?
                    if (my_piece.at("side") == "stone") {
                        for (auto [pdx, pdy] : DIRECTIONS) {
                            int pnx = mx + pdx, pny = my + pdy;
                            if (pnx == x && pny == y) {
                                int px = x + pdx, py = y + pdy;
                                if (is_valid_position(px, py, rows, cols) && 
                                    board[py][px].empty() &&
                                    !is_my_score_area(px, py, OPP_SIDE, rows, cols)) {
                                    return Move("push", {mx,my}, {x,y}, {px,py}, "");
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    
    return Move();
}

// ====================
// Evaluation
// ====================

double StudentAgent::evaluate_piece_position(int x, int y, const string& owner, int rows, int cols) {
    double value = 0.0;
    
    // Position value from table
    if (y < position_values.size() && x < position_values[0].size()) {
        value += position_values[y][x];
    }
    
    // Distance to goal
    const auto& dist_table = (owner == MY_SIDE) 
        ? (MY_SIDE == "circle" ? distance_to_goal_circle : distance_to_goal_square)
        : (OPP_SIDE == "circle" ? distance_to_goal_circle : distance_to_goal_square);
    
    if (y < dist_table.size() && x < dist_table[0].size()) {
        value -= dist_table[y][x] * 15.0; // Penalty for distance from goal
    }
    
    return value;
}

double StudentAgent::evaluate_scoring_potential(
    const Board& board, const PieceMap& pieces, 
    const string& owner, int rows, int cols) {
    
    double potential = 0.0;
    int stones_near_goal = 0;
    int stones_in_goal = 0;
    
    for (const auto& [pos, piece] : pieces) {
        if (piece.at("owner") != owner) continue;
        
        int x = pos.first, y = pos.second;
        
        if (piece.at("side") == "stone") {
            if (is_my_score_area(x, y, owner, rows, cols)) {
                stones_in_goal++;
                potential += 1000.0; // High value for scored pieces
            } else {
                // Check if can reach goal in one move
                bool can_reach = false;
                for (auto [dx, dy] : DIRECTIONS) {
                    int nx = x + dx, ny = y + dy;
                    if (is_valid_position(nx, ny, rows, cols) && 
                        is_my_score_area(nx, ny, owner, rows, cols) &&
                        board[ny][nx].empty()) {
                        can_reach = true;
                        break;
                    }
                }
                if (can_reach) {
                    stones_near_goal++;
                    potential += 200.0;
                }
            }
        }
    }
    
    // Bonus for nearly winning
    int goal_size = (cols == 12) ? 4 : (cols == 14) ? 5 : 6;
    if (stones_in_goal == goal_size - 1) {
        potential += 5000.0;
    }
    
    return potential;
}

double StudentAgent::evaluate(
    const Board& board, const PieceMap& my_pieces, 
    const PieceMap& opp_pieces, int rows, int cols) {
    
    double score = 0.0;
    
    // Scoring potential
    double my_scoring = evaluate_scoring_potential(board, my_pieces, MY_SIDE, rows, cols);
    double opp_scoring = evaluate_scoring_potential(board, opp_pieces, OPP_SIDE, rows, cols);
    score += my_scoring - opp_scoring;
    
    // Piece positioning
    for (const auto& [pos, piece] : my_pieces) {
        if (piece.at("owner") == MY_SIDE) {
            score += evaluate_piece_position(pos.first, pos.second, MY_SIDE, rows, cols);
        }
    }
    
    for (const auto& [pos, piece] : opp_pieces) {
        if (piece.at("owner") == OPP_SIDE) {
            score -= evaluate_piece_position(pos.first, pos.second, OPP_SIDE, rows, cols);
        }
    }
    
    // Material balance
    int my_stones = 0, my_rivers = 0;
    int opp_stones = 0, opp_rivers = 0;
    
    for (const auto& [pos, piece] : my_pieces) {
        if (piece.at("owner") == MY_SIDE) {
            if (piece.at("side") == "stone") my_stones++;
            else my_rivers++;
        }
    }
    
    for (const auto& [pos, piece] : opp_pieces) {
        if (piece.at("owner") == OPP_SIDE) {
            if (piece.at("side") == "stone") opp_stones++;
            else opp_rivers++;
        }
    }
    
    // Prefer stones for scoring, but rivers for mobility
    score += (my_stones - opp_stones) * 30.0;
    score += (my_rivers - opp_rivers) * 10.0;
    
    // Mobility factor (rivers in strategic positions)
    for (const auto& [pos, piece] : my_pieces) {
        if (piece.at("owner") == MY_SIDE && piece.at("side") == "river") {
            int x = pos.first, y = pos.second;
            // Rivers in middle board are more valuable
            if (y >= rows/3 && y <= 2*rows/3) {
                score += 20.0;
            }
        }
    }
    
    return score;
}

// ====================
// Minimax Search
// ====================

pair<Move, double> StudentAgent::minimax(
    Board& board, PieceMap& my_pieces, PieceMap& opp_pieces,
    int depth, const string& current_player, 
    double alpha, double beta, int rows, int cols) {
    
    // Terminal node or depth limit
    if (depth == 0) {
        return {Move(), evaluate(board, my_pieces, opp_pieces, rows, cols)};
    }
    
    // Check for draw by repetition
    uint64_t hash = compute_hash(board, rows, cols);
    if (game_history.count(hash) > 0 && depth > 1) {
        return {Move(), -100.0}; // Slight penalty for repetition
    }
    
    // Generate moves
    PieceMap& current_pieces = (current_player == MY_SIDE) ? my_pieces : opp_pieces;
    vector<Move> moves = generate_all_moves(board, current_pieces, current_player, rows, cols);
    
    if (moves.empty()) {
        return {Move(), evaluate(board, my_pieces, opp_pieces, rows, cols)};
    }
    
    // Sort moves by quick evaluation (move ordering)
    vector<pair<double, Move>> scored_moves;
    for (const auto& move : moves) {
        double quick_score = 0.0;
        
        // Prioritize scoring moves
        if (move.action == "move" && move.to.size() >= 2) {
            if (is_my_score_area(move.to[0], move.to[1], current_player, rows, cols)) {
                quick_score = 1000.0;
            }
        }
        
        // Prioritize central moves
        if (move.to.size() >= 2) {
            quick_score += position_values[move.to[1]][move.to[0]] * 0.1;
        }
        
        scored_moves.push_back({quick_score, move});
    }
    
    sort(scored_moves.begin(), scored_moves.end(), 
         [](const auto& a, const auto& b) { return a.first > b.first; });
    
    // Search best moves first
    Move best_move;
    double best_value = (current_player == MY_SIDE) ? -INF : INF;
    
    int moves_to_search = std::min(20, (int)scored_moves.size()); // Limit branching factor
    
    for (int i = 0; i < moves_to_search; ++i) {
        const Move& move = scored_moves[i].second;
        
        // Make move
        Board next_board = board;
        PieceMap next_my = my_pieces;
        PieceMap next_opp = opp_pieces;
        
        // Simple move execution (simplified for clarity)
        if (move.action == "move") {
            int fx = move.from[0], fy = move.from[1];
            int tx = move.to[0], ty = move.to[1];
            
            Piece piece = next_board[fy][fx];
            next_board[ty][tx] = piece;
            next_board[fy][fx].clear();
            
            if (current_player == MY_SIDE) {
                next_my.erase({fx, fy});
                next_my[{tx, ty}] = piece;
            } else {
                next_opp.erase({fx, fy});
                next_opp[{tx, ty}] = piece;
            }
        }
        // Add other move types as needed...
        
        // Recurse
        string next_player = (current_player == MY_SIDE) ? OPP_SIDE : MY_SIDE;
        auto [_, value] = minimax(next_board, next_my, next_opp, depth - 1, 
                                 next_player, alpha, beta, rows, cols);
        
        // Update best
        if (current_player == MY_SIDE) {
            if (value > best_value) {
                best_value = value;
                best_move = move;
            }
            alpha = std::max(alpha, best_value);
        } else {
            if (value < best_value) {
                best_value = value;
                best_move = move;
            }
            beta = std::min(beta, best_value);
        }
        
        // Alpha-beta pruning
        if (beta <= alpha) {
            break;
        }
    }
    
    return {best_move, best_value};
}

// ====================
// Main Decision Function
// ====================

Move StudentAgent::choose(
    const Board& board, int rows, int cols,
    const vector<int>& last_move,
    float current_player_time, float opponent_time) {
    
    // Build piece maps
    PieceMap my_pieces, opp_pieces;
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            if (!board[y][x].empty()) {
                const Piece& piece = board[y][x];
                if (piece.at("owner") == MY_SIDE) {
                    my_pieces[{x, y}] = piece;
                } else {
                    opp_pieces[{x, y}] = piece;
                }
            }
        }
    }
    
    // Quick tactical checks
    Move immediate_win = find_immediate_win(board, my_pieces, rows, cols);
    if (!immediate_win.action.empty()) {
        return immediate_win;
    }
    
    Move block_threat = block_immediate_threat(board, my_pieces, opp_pieces, rows, cols);
    if (!block_threat.action.empty()) {
        return block_threat;
    }
    
    // Determine search depth based on time
    int depth = MAX_DEPTH_NORMAL;
    if (current_player_time < TIME_THRESHOLD_FAST) {
        depth = MAX_DEPTH_FAST;
    } else if (current_player_time > TIME_THRESHOLD_NORMAL) {
        depth = MAX_DEPTH_SLOW;
    }
    
    // Add current position to history
    uint64_t current_hash = compute_hash(board, rows, cols);
    game_history.insert(current_hash);
    
    // Run minimax search
    Board search_board = board;
    auto [best_move, _] = minimax(search_board, my_pieces, opp_pieces, 
                                  depth, MY_SIDE, -INF, INF, rows, cols);
    
    // Fallback to first legal move if something went wrong
    if (best_move.action.empty()) {
        auto all_moves = generate_all_moves(search_board, my_pieces, MY_SIDE, rows, cols);
        if (!all_moves.empty()) {
            best_move = all_moves[0];
        }
    }
    
    return best_move;
}

// ====================
// Python Bindings
// ====================

PYBIND11_MODULE(student_agent_module, m) {
    py::class_<Move>(m, "Move")
        .def(py::init<>())
        .def_readwrite("action", &Move::action)
        .def_readwrite("from_pos", &Move::from)
        .def_readwrite("to_pos", &Move::to)
        .def_readwrite("pushed_to", &Move::pushed_to)
        .def_readwrite("orientation", &Move::orientation);
    
    py::class_<StudentAgent>(m, "StudentAgent")
        .def(py::init<string>())
        .def("choose", &StudentAgent::choose);
}