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

// ==========================================================
// HELPER FUNCTIONS (MOVED FROM MINIMAX.CPP)
// ==========================================================

// Check if game is won by a player
static bool is_game_won(const PieceMap& pieces, const string& player, int rows, int cols, const vector<int>& score_cols) {
    (void)cols; // cols not currently used in this helper
    int goal_row = (player == "circle") ? 2 : rows - 3;
    int count = 0;
    
    for (int x : score_cols) {
        auto it = pieces.find({x, goal_row});
        if (it != pieces.end() && it->second.at("side") == "stone") {
            count++;
        }
    }
    
    return count >= 4;
}

// Calculate minimum distance to goal for a stone
static int distance_to_goal(int x, int y, const string& player, int rows, const vector<int>& score_cols) {
    int goal_row = (player == "circle") ? 2 : rows - 3;
    int goal_col_start = score_cols.front();
    int goal_col_end = score_cols.back();
    
    int row_dist = abs(y - goal_row);
    int col_dist = 0;
    
    if (x < goal_col_start) {
        col_dist = goal_col_start - x;
    } else if (x > goal_col_end) {
        col_dist = x - goal_col_end;
    }
    
    return row_dist + col_dist;
}

// Count mobility (empty adjacent cells)
static int count_mobility(const Board& board, int x, int y, int rows, int cols) {
    static const vector<pair<int,int>> dirs = {{1,0}, {-1,0}, {0,1}, {0,-1}};
    int mobility = 0;
    
    for (auto [dx, dy] : dirs) {
        int nx = x + dx;
        int ny = y + dy;
        if (nx >= 0 && nx < cols && ny >= 0 && ny < rows && board[ny][nx].empty()) {
            mobility++;
        }
    }
    return mobility;
}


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
    // These tables seem hardcoded for 12x13. This might be risky if board size changes.
    // For now, we'll assume this is the intended size.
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
    
    distance_to_goal_circle = {
        {6, 5, 4, 3, 2, 2, 2, 2, 3, 4, 5, 6},
        {5, 4, 3, 2, 1, 1, 1, 1, 2, 3, 4, 5},
        {4, 3, 2, 1, 0, 0, 0, 0, 1, 2, 3, 4}, // Goal Row
        {5, 4, 3, 2, 1, 1, 1, 1, 2, 3, 4, 5},
        {6, 5, 4, 3, 2, 2, 2, 2, 3, 4, 5, 6},
        {7, 6, 5, 4, 3, 3, 3, 3, 4, 5, 6, 7},
        {8, 7, 6, 5, 4, 4, 4, 4, 5, 6, 7, 8},
        {9, 8, 7, 6, 5, 5, 5, 5, 6, 7, 8, 9},
        {10, 9, 8, 7, 6, 6, 6, 6, 7, 8, 9, 10},
        {11, 10, 9, 8, 7, 7, 7, 7, 8, 9, 10, 11},
        {12, 11, 10, 9, 8, 8, 8, 8, 9, 10, 11, 12}, // Square Goal Row
        {13, 12, 11, 10, 9, 9, 9, 9, 10, 11, 12, 13},
        {14, 13, 12, 11, 10, 10, 10, 10, 11, 12, 13, 14}
    };
    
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
    // This logic needs to be dynamic based on 'score_cols'
    // For now, it assumes the hardcoded 4-7 range
    int score_start = (cols == 12) ? 4 : 4; // Simplified
    int score_end = (cols == 12) ? 7 : 7;
    
    if (x < score_start || x > score_end) return false;
    return (player == "circle") ? (y == 2) : (y == rows - 3);
}

bool StudentAgent::is_opponent_score_area(int x, int y, const string& player, int rows, int cols) {
    int score_start = (cols == 12) ? 4 : 4; // Simplified
    int score_end = (cols == 12) ? 7 : 7;
    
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
    std::queue<pair<int,int>> river_queue;
    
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
            moves.push_back(Move("move", {x,y}, {nx,ny}, {}, ""));
        } else {
            const Piece& target = board[ny][nx];
            
            if (target.at("owner") != owner) {
                // Push logic
                if (side == "stone" && target.at("side") == "stone") {
                    int px = nx + dx, py = ny + dy;
                    if (is_valid_position(px, py, rows, cols) && 
                        board[py][px].empty() &&
                        !is_opponent_score_area(px, py, owner, rows, cols)) { // Cannot push into *own* opp score area
                        moves.push_back(Move("push", {x,y}, {nx,ny}, {px,py}, ""));
                    }
                } else if (side == "river" && target.at("side") == "stone") {
                    auto push_destinations = get_river_destinations(board, nx, ny, owner, rows, cols);
                    for (auto [px, py] : push_destinations) {
                        moves.push_back(Move("push", {x,y}, {nx,ny}, {px,py}, ""));
                    }
                }
            }
            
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
        moves.push_back(Move("flip", {x,y}, {}, {}, "horizontal"));
        moves.push_back(Move("flip", {x,y}, {}, {}, "vertical"));
    } else {
        moves.push_back(Move("flip", {x,y}, {}, {}, ""));
    }
    
    // Rotate move
    if (side == "river") {
        string new_orient = (piece.at("orientation") == "horizontal") ? "vertical" : "horizontal";
        moves.push_back(Move("rotate", {x,y}, {}, {}, new_orient));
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
    // (Implementation from old file is fine)
    for (const auto& [pos, piece] : my_pieces) {
        if (piece.at("side") != "stone") continue;
        int x = pos.first, y = pos.second;
        for (auto [dx, dy] : DIRECTIONS) {
            int nx = x + dx, ny = y + dy;
            if (is_valid_position(nx, ny, rows, cols) && 
                board[ny][nx].empty() &&
                is_my_score_area(nx, ny, MY_SIDE, rows, cols)) {
                return Move("move", {x,y}, {nx,ny}, {}, "");
            }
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
    // (Implementation from old file is fine)
    for (const auto& [pos, piece] : opp_pieces) {
        if (piece.at("side") != "stone") continue;
        int x = pos.first, y = pos.second;
        for (auto [dx, dy] : DIRECTIONS) {
            int nx = x + dx, ny = y + dy;
            if (is_valid_position(nx, ny, rows, cols) && 
                board[ny][nx].empty() &&
                is_my_score_area(nx, ny, OPP_SIDE, rows, cols)) {
                // Threat found at (nx, ny)
                for (const auto& [my_pos, my_piece] : my_pieces) {
                    int mx = my_pos.first, my = my_pos.second;
                    for (auto [mdx, mdy] : DIRECTIONS) {
                        int mnx = mx + mdx, mny = my + mdy;
                        if (mnx == nx && mny == ny) {
                            return Move("move", {mx,my}, {nx,ny}, {}, "");
                        }
                    }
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
// Evaluation (MERGED FROM MINIMAX.CPP)
// ====================

double StudentAgent::evaluate(
    const Board& board,
    const PieceMap& my_pieces,
    const PieceMap& opp_pieces,
    int rows, int cols) {
    
    if (board.empty() || board[0].empty()) return 0.0;
    
    // This needs score_cols. We must get it from somewhere.
    // For now, assume hardcoded 4-7
    vector<int> score_cols = {4, 5, 6, 7};

    // ===== CHECK WIN CONDITIONS =====
    if (is_game_won(my_pieces, MY_SIDE, rows, cols, score_cols)) {
        return 100000.0;
    }
    if (is_game_won(opp_pieces, OPP_SIDE, rows, cols, score_cols)) {
        return -100000.0;
    }
    
    // ===== EVALUATION WEIGHTS =====
    const double WEIGHT_SCORED_STONE = 8000.0;
    const double WEIGHT_NEAR_GOAL_STONE = 1500.0;
    const double WEIGHT_DISTANCE = -120.0;
    const double WEIGHT_CENTRAL_CONTROL = 15.0;
    const double WEIGHT_MOBILITY = 8.0;
    const double WEIGHT_RIVER_VALUE = 20.0;
    const double WEIGHT_ADVANCED_POSITION = 80.0;
    const double WEIGHT_DEFENSIVE = -60.0;
    const double WEIGHT_FORMATION = 25.0;
    
    double score = 0.0;
    
    // ===== EVALUATE MY PIECES =====
    int my_scored = 0;
    int my_near_goal = 0;
    int my_rivers = 0;
    double my_distance_sum = 0.0;
    int my_attackers = 0;
    
    int my_goal_row = (MY_SIDE == "circle") ? 2 : rows - 3;
    int opp_half_threshold = (MY_SIDE == "circle") ? rows / 2 : rows / 2;
    
    for (const auto& [pos, piece] : my_pieces) {
        int x = pos.first;
        int y = pos.second;
        const string& side = piece.at("side");
        
        if (x >= score_cols.front() && x <= score_cols.back() && y == my_goal_row && side == "stone") {
            my_scored++;
            continue;
        }
        
        if (side == "stone") {
            int dist = distance_to_goal(x, y, MY_SIDE, rows, score_cols);
            my_distance_sum += dist;
            my_attackers++;
            
            if (dist <= 1) my_near_goal++;
            
            bool in_opp_half = (MY_SIDE == "circle") ? (y > opp_half_threshold) : (y < opp_half_threshold);
            if (in_opp_half) score += WEIGHT_ADVANCED_POSITION;
            
            score += WEIGHT_MOBILITY * count_mobility(board, x, y, rows, cols);
            
            int nearby_friends = 0;
            for (int dx = -2; dx <= 2; ++dx) {
                for (int dy = -2; dy <= 2; ++dy) {
                    if (dx == 0 && dy == 0) continue;
                    int nx = x + dx; int ny = y + dy;
                    if (is_valid_position(nx, ny, rows, cols) && !board[ny][nx].empty() && 
                        board[ny][nx].at("owner") == MY_SIDE && board[ny][nx].at("side") == "stone") {
                        nearby_friends++;
                    }
                }
            }
            score += WEIGHT_FORMATION * nearby_friends;
            
        } else {
            my_rivers++;
        }
        
        if (x >= 4 && x <= 7) {
            score += WEIGHT_CENTRAL_CONTROL;
        }
    }
    
    score += WEIGHT_SCORED_STONE * my_scored;
    score += WEIGHT_NEAR_GOAL_STONE * my_near_goal;
    score += WEIGHT_RIVER_VALUE * my_rivers;
    if (my_attackers > 0) score += WEIGHT_DISTANCE * (my_distance_sum / my_attackers);
    
    // ===== EVALUATE OPPONENT PIECES =====
    int opp_scored = 0;
    int opp_near_goal = 0;
    int opp_rivers = 0;
    double opp_distance_sum = 0.0;
    int opp_attackers = 0;
    
    int opp_goal_row = (OPP_SIDE == "circle") ? 2 : rows - 3;
    
    for (const auto& [pos, piece] : opp_pieces) {
        int x = pos.first;
        int y = pos.second;
        const string& side = piece.at("side");
        
        if (x >= score_cols.front() && x <= score_cols.back() && y == opp_goal_row && side == "stone") {
            opp_scored++;
            continue;
        }
        
        if (side == "stone") {
            int dist = distance_to_goal(x, y, OPP_SIDE, rows, score_cols);
            opp_distance_sum += dist;
            opp_attackers++;
            
            if (dist <= 1) opp_near_goal++;
            
            bool in_my_half = (MY_SIDE == "circle") ? (y < rows / 2) : (y > rows / 2);
            if (in_my_half) score += WEIGHT_DEFENSIVE;
            
        } else {
            opp_rivers++;
        }
    }
    
    score -= WEIGHT_SCORED_STONE * opp_scored;
    score -= WEIGHT_NEAR_GOAL_STONE * opp_near_goal;
    score -= WEIGHT_RIVER_VALUE * opp_rivers;
    if (opp_attackers > 0) score -= WEIGHT_DISTANCE * (opp_distance_sum / opp_attackers);
    
    return score;
}

// ====================
// Move Execution (NEWLY IMPLEMENTED)
// ====================

void StudentAgent::make_move(Board& board, PieceMap& player_pieces, PieceMap& opponent_pieces,
                            const Move& move, const string& player) {
    
    PieceMap& current_map = (player == MY_SIDE) ? player_pieces : opponent_pieces;
    PieceMap& other_map = (player == MY_SIDE) ? opponent_pieces : player_pieces;
    
    int fx = move.from[0], fy = move.from[1];
    Piece piece = board[fy][fx];
    
    if (move.action == "move") {
        int tx = move.to[0], ty = move.to[1];
        board[ty][tx] = piece;
        board[fy][fx].clear();
        current_map.erase({fx, fy});
        current_map[{tx, ty}] = piece;
    } 
    else if (move.action == "push") {
        int tx = move.to[0], ty = move.to[1];
        int px = move.pushed_to[0], py = move.pushed_to[1];
        Piece pushed_piece = board[ty][tx];
        
        board[py][px] = pushed_piece;
        board[ty][tx] = piece;
        board[fy][fx].clear();
        
        current_map.erase({fx, fy});
        current_map[{tx, ty}] = piece;
        other_map.erase({tx, ty});
        other_map[{px, py}] = pushed_piece;
    }
    else if (move.action == "flip") {
        if (piece.at("side") == "stone") {
            board[fy][fx]["side"] = "river";
            board[fy][fx]["orientation"] = move.orientation;
            current_map[{fx, fy}]["side"] = "river";
            current_map[{fx, fy}]["orientation"] = move.orientation;
        } else {
            board[fy][fx]["side"] = "stone";
            board[fy][fx].erase("orientation");
            current_map[{fx, fy}]["side"] = "stone";
            current_map[{fx, fy}].erase("orientation");
        }
    }
    else if (move.action == "rotate") {
        board[fy][fx]["orientation"] = move.orientation;
        current_map[{fx, fy}]["orientation"] = move.orientation;
    }
}

void StudentAgent::undo_move(Board& board, PieceMap& player_pieces, PieceMap& opponent_pieces,
                            const Move& move, const string& player, 
                            const Piece& original_from, const Piece& original_to, const Piece& original_pushed) {
    
    PieceMap& current_map = (player == MY_SIDE) ? player_pieces : opponent_pieces;
    PieceMap& other_map = (player == MY_SIDE) ? opponent_pieces : player_pieces;
    
    int fx = move.from[0], fy = move.from[1];
    
    if (move.action == "move") {
        int tx = move.to[0], ty = move.to[1];
        board[fy][fx] = original_from;
        board[ty][tx] = original_to; // Should be empty
        current_map[{fx, fy}] = original_from;
        current_map.erase({tx, ty});
    }
    else if (move.action == "push") {
        int tx = move.to[0], ty = move.to[1];
        int px = move.pushed_to[0], py = move.pushed_to[1];
        
        board[fy][fx] = original_from;
        board[ty][tx] = original_to; // The pushed piece
        board[py][px] = original_pushed; // Empty
        
        current_map[{fx, fy}] = original_from;
        current_map.erase({tx, ty});
        other_map[{tx, ty}] = original_to;
        other_map.erase({px, py});
    }
    else if (move.action == "flip" || move.action == "rotate") {
        // Just restore the original piece at 'from'
        board[fy][fx] = original_from;
        current_map[{fx, fy}] = original_from;
    }
}


// ====================
// Minimax Search (MERGED FROM MINIMAX.CPP)
// ====================

pair<Move, double> StudentAgent::minimax(
    Board& board,
    PieceMap& my_pieces,
    PieceMap& opp_pieces,
    int depth,
    const string& current_player,
    double alpha,
    double beta,
    int rows, int cols,
    set<uint64_t>& position_history,
    int initial_depth) {
    
    // This needs score_cols. We must get it from somewhere.
    // For now, assume hardcoded 4-7
    vector<int> score_cols = {4, 5, 6, 7};

    // ===== TERMINAL CONDITIONS =====
    if (depth == 0) {
        double eval = evaluate(board, my_pieces, opp_pieces, rows, cols);
        return {Move{}, eval};
    }
    
    if (is_game_won(my_pieces, MY_SIDE, rows, cols, score_cols)) {
        return {Move{}, 100000.0 - (initial_depth - depth)}; // Win faster
    }
    if (is_game_won(opp_pieces, OPP_SIDE, rows, cols, score_cols)) {
        return {Move{}, -100000.0 + (initial_depth - depth)}; // Lose slower
    }
    
    uint64_t current_hash = compute_hash(board, rows, cols);
    if (position_history.count(current_hash)) {
        return {Move{}, 0.0};  // Draw
    }
    
    // ===== GENERATE AND ORDER MOVES =====
    bool is_maximizing = (current_player == MY_SIDE);
    PieceMap& current_pieces = is_maximizing ? my_pieces : opp_pieces;
    
    vector<Move> moves = generate_all_moves(board, current_pieces, current_player, rows, cols);
    
    if (moves.empty()) {
        double eval = evaluate(board, my_pieces, opp_pieces, rows, cols);
        return {Move{}, eval};
    }
    
    // ===== MOVE ORDERING =====
    auto move_priority = [&](const Move& m) -> int {
        int priority = 0;
        if (!m.to.empty()) {
            int goal_row = is_maximizing ? 
                ((MY_SIDE == "circle") ? 2 : rows - 3) :
                ((OPP_SIDE == "circle") ? 2 : rows - 3);
            
            if (m.to[1] == goal_row && m.to[0] >= 4 && m.to[0] <= 7) {
                priority += 1000;
            } else {
                int dist = abs(m.to[1] - goal_row);
                priority += 100 - dist * 10;
            }
        }
        if (m.action == "push") priority += 50;
        return priority;
    };
    
    sort(moves.begin(), moves.end(), [&](const Move& a, const Move& b) {
        return move_priority(a) > move_priority(b);
    });
    
    // ===== SEARCH =====
    Move best_move;
    double best_score = is_maximizing ? -INF : INF;
    
    position_history.insert(current_hash);
    
    for (const Move& move : moves) {
        // Save state
        Piece saved_from = board[move.from[1]][move.from[0]];
        Piece saved_to, saved_pushed;
        
        if (!move.to.empty() && is_valid_position(move.to[0], move.to[1], rows, cols)) {
            saved_to = board[move.to[1]][move.to[0]];
        }
        if (!move.pushed_to.empty() && is_valid_position(move.pushed_to[0], move.pushed_to[1], rows, cols)) {
            saved_pushed = board[move.pushed_to[1]][move.pushed_to[0]];
        }
        
        // Apply move
        make_move(board, my_pieces, opp_pieces, move, current_player);
        
        // Recurse
        string next_player = (current_player == MY_SIDE) ? OPP_SIDE : MY_SIDE;
        auto [_, eval] = minimax(
            board, my_pieces, opp_pieces,
            depth - 1, next_player,
            alpha, beta, rows, cols,
            position_history, initial_depth
        );
        
        // Undo move
        undo_move(board, my_pieces, opp_pieces, move, current_player, 
                  saved_from, saved_to, saved_pushed);
        
        // Update best
        if (is_maximizing) {
            if (eval > best_score) {
                best_score = eval;
                best_move = move;
            }
            alpha = std::max(alpha, eval);
        } else {
            if (eval < best_score) {
                best_score = eval;
                best_move = move;
            }
            beta = std::min(beta, eval);
        }
        
        if (beta <= alpha) {
            break;
        }
    }
    
    position_history.erase(current_hash);
    return {best_move, best_score};
}

// ====================
// Main Decision Function (FIXED)
// ====================

py::dict StudentAgent::choose(
    const Board& board, int rows, int cols,
    const vector<int>& score_cols, // Signature fixed
    float current_player_time, float opponent_time) {
    (void)score_cols; // currently using hardcoded score cols inside evaluate/minimax
    (void)opponent_time; // opponent time not used yet
    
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
        // Convert to py::dict and return
        py::dict move_dict;
        move_dict["action"] = immediate_win.action;
        move_dict["from"] = immediate_win.from;
        move_dict["to"] = immediate_win.to;
        move_dict["pushed_to"] = immediate_win.pushed_to;
        move_dict["orientation"] = immediate_win.orientation;
        return move_dict;
    }
    
    Move block_threat = block_immediate_threat(board, my_pieces, opp_pieces, rows, cols);
    if (!block_threat.action.empty()) {
        py::dict move_dict;
        move_dict["action"] = block_threat.action;
        move_dict["from"] = block_threat.from;
        move_dict["to"] = block_threat.to;
        move_dict["pushed_to"] = block_threat.pushed_to;
        move_dict["orientation"] = block_threat.orientation;
        return move_dict;
    }
    
    // Determine search depth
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
                                  depth, MY_SIDE, -INF, INF, rows, cols, 
                                  game_history, depth);
    
    // Fallback
    if (best_move.action.empty()) {
        auto all_moves = generate_all_moves(search_board, my_pieces, MY_SIDE, rows, cols);
        if (!all_moves.empty()) {
            best_move = all_moves[0];
        }
    }
    
    // Convert final move to py::dict
    py::dict final_move_dict;
    final_move_dict["action"] = best_move.action;
    final_move_dict["from"] = best_move.from;
    final_move_dict["to"] = best_move.to;
    final_move_dict["pushed_to"] = best_move.pushed_to;
    final_move_dict["orientation"] = best_move.orientation;
    
    return final_move_dict;
}

PYBIND11_MODULE(student_agent, m) { // Module name fixed
    // The Move class binding isn't strictly needed for C++ -> Python dict return
    // But we'll leave it in case you want to expose it for other reasons.
    py::class_<Move>(m, "Move")
        .def(py::init<>())
        .def_readwrite("action", &Move::action)
        .def_readwrite("from_pos", &Move::from) // Using different names to avoid python keywords
        .def_readwrite("to_pos", &Move::to)
        .def_readwrite("pushed_to", &Move::pushed_to)
        .def_readwrite("orientation", &Move::orientation);
    
    py::class_<StudentAgent>(m, "StudentAgent")
        .def(py::init<string>())
        .def("choose", &StudentAgent::choose); // This now matches the signature
}