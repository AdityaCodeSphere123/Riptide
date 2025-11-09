#include "student_agent.hpp"
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include <algorithm>
#include <queue>
#include <deque>
#include <random>
#include <cmath>
#include <limits>
#include <chrono>
#include <iostream>

namespace py = pybind11;

// ======================
// Constructor and Initialization
// ======================

StudentAgent::StudentAgent(string side) : Agent(side), MY_SIDE(side) {
    OPP_SIDE = (side == "circle") ? "square" : "circle";
    move_count = 0;
    total_time_used = 0.0;
    initialize_zobrist();
    initialize_evaluation_tables();
}

void StudentAgent::initialize_zobrist() {
    // Enhanced Zobrist hashing with comprehensive state coverage
    std::mt19937_64 rng(1337);
    zobrist_table.resize(13, vector<vector<uint64_t>>(12, vector<uint64_t>(12)));
    
    // 12 states for complete piece representation
    for (int y = 0; y < 13; ++y) {
        for (int x = 0; x < 12; ++x) {
            for (int state = 0; state < 12; ++state) {
                zobrist_table[y][x][state] = rng();
            }
        }
    }
}

uint64_t StudentAgent::compute_zobrist_hash(const Board& board, int rows, int cols) {
    uint64_t hash = 0;
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            if (!board[y][x].empty()) {
                const auto& piece = board[y][x];
                int state = 0;
                
                // Comprehensive state encoding
                if (piece.at("owner") == "circle") {
                    if (piece.at("side") == "stone") {
                        state = 0;
                    } else if (piece.count("orientation") && piece.at("orientation") == "horizontal") {
                        state = 1;
                    } else {
                        state = 2;
                    }
                } else {
                    if (piece.at("side") == "stone") {
                        state = 3;
                    } else if (piece.count("orientation") && piece.at("orientation") == "horizontal") {
                        state = 4;
                    } else {
                        state = 5;
                    }
                }
                
                hash ^= zobrist_table[y][x][state];
            }
        }
    }
    return hash;
}

void StudentAgent::initialize_evaluation_tables() {
    // Advanced position gradients combining both approaches
    position_gradients = {
        {100,110,120,130,140,150,150,140,130,120,110,100},
        {120,140,200,250,400,400,400,400,250,200,140,120},
        {100,120,200,300,700,700,700,700,300,200,120,100},
        {80, 80, 180,200,180,160,160,180,200,180,80, 80},
        {70, 70, 130,120,100,100,100,100,120,130,70, 70},
        {60, 60, 60, 70, 60, 60, 60, 60, 70, 60, 60, 60},
        {50, 50, 50, 50, 40, 40, 40, 40, 50, 50, 50, 50},
        {40, 40, 40, 40, 30, 30, 30, 30, 40, 40, 40, 40},
        {30, 30, 30, 20, 20, 20, 20, 20, 20, 30, 30, 30},
        {20, 20, 20, 10, 10, 10, 10, 10, 10, 20, 20, 20},
        {10, 10, 10, 5,  5,  5,  5,  5,  5,  10, 10, 10},
        {5,  5,  5,  2,  2,  2,  2,  2,  2,  5,  5,  5},
        {0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0}
    };
    
    // Pre-computed Manhattan distances for quick access
    circle_distances = {
        {6, 5, 4, 3, 2, 2, 2, 2, 3, 4, 5, 6},
        {5, 4, 3, 2, 1, 1, 1, 1, 2, 3, 4, 5},
        {4, 3, 2, 1, 0, 0, 0, 0, 1, 2, 3, 4},
        {5, 4, 3, 2, 1, 1, 1, 1, 2, 3, 4, 5},
        {6, 5, 4, 3, 2, 2, 2, 2, 3, 4, 5, 6},
        {7, 6, 5, 4, 3, 3, 3, 3, 4, 5, 6, 7},
        {8, 7, 6, 5, 4, 4, 4, 4, 5, 6, 7, 8},
        {9, 8, 7, 6, 5, 5, 5, 5, 6, 7, 8, 9},
        {10,9, 8, 7, 6, 6, 6, 6, 7, 8, 9, 10},
        {11,10,9, 8, 7, 7, 7, 7, 8, 9, 10,11},
        {12,11,10,9, 8, 8, 8, 8, 9, 10,11,12},
        {13,12,11,10,9, 9, 9, 9, 10,11,12,13},
        {14,13,12,11,10,10,10,10,11,12,13,14}
    };
    
    square_distances = circle_distances;
    std::reverse(square_distances.begin(), square_distances.end());
}

// ======================
// Utility Functions
// ======================

bool StudentAgent::in_bounds(int x, int y, int rows, int cols) {
    return x >= 0 && x < cols && y >= 0 && y < rows;
}

int StudentAgent::get_score_start(int cols) {
    return 4; // Scoring area always starts at column 4
}

int StudentAgent::get_score_row(const string& player, int rows) {
    return (player == "circle") ? 2 : rows - 3;
}

bool StudentAgent::is_score_area(int x, int y, const string& player, int rows, int cols) {
    int start = get_score_start(cols);
    int width = 4; // Always 4 columns for scoring
    if (x < start || x >= start + width) return false;
    return y == get_score_row(player, rows);
}

bool StudentAgent::is_opponent_score(int x, int y, const string& player, int rows, int cols) {
    return is_score_area(x, y, (player == "circle") ? "square" : "circle", rows, cols);
}

int StudentAgent::count_scoring_stones(const Board& board, const string& player, int rows, int cols) {
    int count = 0;
    int score_row = get_score_row(player, rows);
    
    for (int x = 4; x <= 7; ++x) { // Score columns are 4-7
        if (in_bounds(x, score_row, rows, cols)) {
            const auto& piece = board[score_row][x];
            if (!piece.empty() && piece.at("owner") == player && piece.at("side") == "stone") {
                count++;
            }
        }
    }
    return count;
}

void StudentAgent::build_piece_maps(const Board& board, PieceMap& my_pieces, PieceMap& opp_pieces, int rows, int cols) {
    my_pieces.clear();
    opp_pieces.clear();
    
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
}

// ======================
// Advanced River Flow Calculation
// ======================

vector<pair<int,int>> StudentAgent::compute_river_flow(const Board& board,
                                                       int rx, int ry,
                                                       int sx, int sy,
                                                       const string& player,
                                                       int rows, int cols,
                                                       bool is_push) {
    vector<pair<int,int>> destinations;
    set<pair<int,int>> visited;
    std::queue<pair<int,int>> q;
    
    q.push({rx, ry});
    
    while (!q.empty()) {
        auto [x, y] = q.front();
        q.pop();
        
        if (visited.count({x, y})) continue;
        visited.insert({x, y});
        
        // Handle push case where river pushes stone
        const auto& cell = (is_push && x == rx && y == ry) ? board[sy][sx] : board[y][x];
        
        if (cell.empty()) {
            if (!is_opponent_score(x, y, player, rows, cols)) {
                destinations.push_back({x, y});
            }
            continue;
        }
        
        if (cell.at("side") != "river") continue;
        
        string orientation = cell.count("orientation") ? cell.at("orientation") : "horizontal";
        vector<pair<int,int>> dirs = (orientation == "horizontal") ?
            vector<pair<int,int>>{{1,0}, {-1,0}} :
            vector<pair<int,int>>{{0,1}, {0,-1}};
        
        for (auto [dx, dy] : dirs) {
            int nx = x + dx, ny = y + dy;
            
            while (in_bounds(nx, ny, rows, cols)) {
                if (is_opponent_score(nx, ny, player, rows, cols)) break;
                
                const auto& next_cell = board[ny][nx];
                
                if (next_cell.empty()) {
                    destinations.push_back({nx, ny});
                    nx += dx; ny += dy;
                    continue;
                }
                
                // Don't flow back through the starting piece
                if (nx == sx && ny == sy) {
                    nx += dx; ny += dy;
                    continue;
                }
                
                if (next_cell.at("side") == "river" && !visited.count({nx, ny})) {
                    q.push({nx, ny});
                    break;
                }
                
                break;
            }
        }
    }
    
    // Remove duplicates
    sort(destinations.begin(), destinations.end());
    destinations.erase(unique(destinations.begin(), destinations.end()), destinations.end());
    
    return destinations;
}

// ======================
// BFS River-Aware Distance (Advanced from Friend 2)
// ======================

vector<vector<int>> StudentAgent::compute_bfs_distances(const Board& board,
                                                        const string& player,
                                                        int rows, int cols) {
    const int MAX_DIST = rows * cols;
    vector<vector<int>> dist(rows, vector<int>(cols, MAX_DIST));
    
    int target_row = get_score_row(player, rows);
    
    // Build reverse adjacency graph for efficient BFS
    vector<vector<vector<pair<int,int>>>> rev_adj(rows, 
        vector<vector<pair<int,int>>>(cols));
    
    // Build reverse edges by computing where each piece can go
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            if (!board[y][x].empty() && board[y][x].at("owner") == player) {
                auto moves = generate_moves(const_cast<Board&>(board), x, y, 
                                          board[y][x], player, rows, cols);
                
                for (const auto& move : moves) {
                    if (move.action == "move" && move.to.size() >= 2) {
                        int tx = move.to[0], ty = move.to[1];
                        if (in_bounds(tx, ty, rows, cols)) {
                            rev_adj[ty][tx].push_back({x, y});
                        }
                    } else if (move.action == "push" && move.to.size() >= 2) {
                        // For pushes, the pusher ends up at the "to" position
                        int tx = move.to[0], ty = move.to[1];
                        if (in_bounds(tx, ty, rows, cols)) {
                            rev_adj[ty][tx].push_back({x, y});
                        }
                    }
                }
            }
        }
    }
    
    // Multi-source BFS from scoring cells
    std::deque<pair<int,int>> q;
    
    // Seed with empty scoring cells and stones already scoring
    for (int x = 4; x <= 7; ++x) {
        if (in_bounds(x, target_row, rows, cols)) {
            const auto& cell = board[target_row][x];
            if (cell.empty() || 
                (cell.at("owner") == player && cell.at("side") == "stone")) {
                dist[target_row][x] = 0;
                q.push_back({x, target_row});
            }
        }
    }
    
    // BFS propagation through reverse graph
    while (!q.empty()) {
        auto [cx, cy] = q.front();
        q.pop_front();
        int cd = dist[cy][cx];
        
        for (auto [px, py] : rev_adj[cy][cx]) {
            if (dist[py][px] > cd + 1) {
                dist[py][px] = cd + 1;
                q.push_back({px, py});
            }
        }
    }
    
    return dist;
}

// ======================
// Move Generation
// ======================

vector<Move> StudentAgent::generate_moves(Board& board, int x, int y,
                                         const Piece& piece, const string& owner,
                                         int rows, int cols) {
    vector<Move> moves;
    const vector<pair<int,int>> dirs = {{1,0}, {-1,0}, {0,1}, {0,-1}};
    const string& side = piece.at("side");
    
    for (auto [dx, dy] : dirs) {
        int nx = x + dx, ny = y + dy;
        
        if (!in_bounds(nx, ny, rows, cols)) continue;
        if (is_opponent_score(nx, ny, owner, rows, cols)) continue;
        
        if (board[ny][nx].empty()) {
            moves.push_back(Move("move", {x,y}, {nx,ny}, {}, ""));
        } else {
            const auto& target = board[ny][nx];
            
            if (target.at("side") == "river") {
                // River-assisted movement
                auto flow = compute_river_flow(board, nx, ny, x, y, owner, rows, cols);
                for (auto [fx, fy] : flow) {
                    moves.push_back(Move("move", {x,y}, {fx,fy}, {}, ""));
                }
            } else if (side == "stone") {
                // Stone pushing stone
                int px = nx + dx, py = ny + dy;
                if (in_bounds(px, py, rows, cols) && board[py][px].empty() &&
                    !is_opponent_score(px, py, target.at("owner"), rows, cols)) {
                    moves.push_back(Move("push", {x,y}, {nx,ny}, {px,py}, ""));
                }
            } else { // River pushing stone
                auto push_dests = compute_river_flow(board, x, y, nx, ny, 
                                                    target.at("owner"), rows, cols, true);
                for (auto [px, py] : push_dests) {
                    if (!is_opponent_score(px, py, target.at("owner"), rows, cols)) {
                        moves.push_back(Move("push", {x,y}, {nx,ny}, {px,py}, ""));
                    }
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
    
    // Rotate for rivers
    if (side == "river") {
        string ori = piece.count("orientation") ? piece.at("orientation") : "horizontal";
        string new_orient = (ori == "horizontal") ? "vertical" : "horizontal";
        moves.push_back(Move("rotate", {x,y}, {x,y}, {}, new_orient));
    }
    
    return moves;
}

vector<Move> StudentAgent::generate_all_moves(const Board& board,
                                             const string& player,
                                             int rows, int cols) {
    vector<Move> all_moves;
    
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            if (!board[y][x].empty() && board[y][x].at("owner") == player) {
                auto moves = generate_moves(const_cast<Board&>(board), x, y, 
                                          board[y][x], player, rows, cols);
                all_moves.insert(all_moves.end(), moves.begin(), moves.end());
            }
        }
    }
    
    return all_moves;
}

// ======================
// Comprehensive Evaluation
// ======================

double StudentAgent::evaluate_scoring(const Board& board,
                                     const string& player,
                                     int rows, int cols) {
    double score = 0.0;
    int stones = count_scoring_stones(board, player, rows, cols);
    
    if (stones >= 4) return 10000000.0; // Win condition
    
    score += stones * SCORE_WEIGHT;
    
    // Progressive bonus for nearly winning
    if (stones == 3) score += SCORE_WEIGHT * 0.5;
    if (stones == 2) score += SCORE_WEIGHT * 0.2;
    
    return score;
}

double StudentAgent::evaluate_distances(const Board& board,
                                       const vector<vector<int>>& dist_grid,
                                       const string& player,
                                       int rows, int cols) {
    double score = 0.0;
    vector<pair<int, pair<int,int>>> stone_dists; // distance, position
    
    // Collect all stones with distances
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            if (!board[y][x].empty() && 
                board[y][x].at("owner") == player && 
                board[y][x].at("side") == "stone") {
                stone_dists.push_back({dist_grid[y][x], {x, y}});
            }
        }
    }
    
    // Sort by distance
    sort(stone_dists.begin(), stone_dists.end());
    
    // Score closest stones with decreasing weights
    for (size_t i = 0; i < stone_dists.size() && i < 6; ++i) {
        int dist = stone_dists[i].first;
        double weight = 2000.0 / (i + 1); // Decreasing importance
        score += weight / (dist + 1);
    }
    
    return score;
}

double StudentAgent::evaluate_mobility(const Board& board,
                                      const string& player,
                                      int rows, int cols) {
    double mobility = 0.0;
    const vector<pair<int,int>> dirs = {{1,0}, {-1,0}, {0,1}, {0,-1}};
    
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            if (!board[y][x].empty() && board[y][x].at("owner") == player) {
                const auto& piece = board[y][x];
                
                // Count available moves
                int move_count = 0;
                for (auto [dx, dy] : dirs) {
                    int nx = x + dx, ny = y + dy;
                    if (in_bounds(nx, ny, rows, cols) && 
                        board[ny][nx].empty() &&
                        !is_opponent_score(nx, ny, player, rows, cols)) {
                        move_count++;
                    }
                }
                
                // Stones with mobility are more valuable
                if (piece.at("side") == "stone") {
                    mobility += move_count * 3.0;
                } else {
                    mobility += move_count * 1.5;
                }
            }
        }
    }
    
    return mobility;
}

double StudentAgent::evaluate_river_potential(const Board& board,
                                             const string& player,
                                             int rows, int cols) {
    double potential = 0.0;
    
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            if (!board[y][x].empty() && 
                board[y][x].at("owner") == player && 
                board[y][x].at("side") == "river") {
                
                // Central rivers are more valuable
                if (y >= rows/3 && y <= 2*rows/3) {
                    potential += 30.0;
                }
                
                // Vertical orientation bonus for advancement
                if (board[y][x].count("orientation") && 
                    board[y][x].at("orientation") == "vertical") {
                    potential += 15.0;
                }
                
                // Calculate flow potential
                auto flow = compute_river_flow(board, x, y, x, y, player, rows, cols);
                potential += flow.size() * 4.0;
                
                // Bonus for rivers near scoring area
                int score_row = get_score_row(player, rows);
                int dist_to_score = abs(y - score_row);
                if (dist_to_score <= 2) {
                    potential += (3 - dist_to_score) * 10.0;
                }
            }
        }
    }
    
    return potential;
}

double StudentAgent::evaluate_position(const Board& board,
                                      const PieceMap& my_pieces,
                                      const PieceMap& opp_pieces,
                                      int rows, int cols) {
    double score = 0.0;
    
    // Check win/loss conditions first
    int my_scoring = count_scoring_stones(board, MY_SIDE, rows, cols);
    int opp_scoring = count_scoring_stones(board, OPP_SIDE, rows, cols);
    
    if (my_scoring >= 4) return 10000000.0;
    if (opp_scoring >= 4) return -10000000.0;
    
    // Scoring evaluation (highest weight)
    score += evaluate_scoring(board, MY_SIDE, rows, cols);
    score -= evaluate_scoring(board, OPP_SIDE, rows, cols);
    
    // BFS-based distance evaluation
    auto my_dists = compute_bfs_distances(board, MY_SIDE, rows, cols);
    auto opp_dists = compute_bfs_distances(board, OPP_SIDE, rows, cols);
    
    score += evaluate_distances(board, my_dists, MY_SIDE, rows, cols) * DISTANCE_WEIGHT;
    score -= evaluate_distances(board, opp_dists, OPP_SIDE, rows, cols) * DISTANCE_WEIGHT;
    
    // Mobility and river potential
    score += evaluate_mobility(board, MY_SIDE, rows, cols) * MOBILITY_WEIGHT;
    score -= evaluate_mobility(board, OPP_SIDE, rows, cols) * MOBILITY_WEIGHT;
    
    score += evaluate_river_potential(board, MY_SIDE, rows, cols) * RIVER_WEIGHT;
    score -= evaluate_river_potential(board, OPP_SIDE, rows, cols) * RIVER_WEIGHT;
    
    // Position gradients for tie-breaking
    for (const auto& [pos, piece] : my_pieces) {
        int x = pos.first, y = pos.second;
        if (y < position_gradients.size() && x < position_gradients[0].size()) {
            double gradient_score = (MY_SIDE == "circle") ? 
                position_gradients[y][x] : position_gradients[rows-1-y][x];
            score += gradient_score * POSITION_WEIGHT;
        }
    }
    
    for (const auto& [pos, piece] : opp_pieces) {
        int x = pos.first, y = pos.second;
        if (y < position_gradients.size() && x < position_gradients[0].size()) {
            double gradient_score = (OPP_SIDE == "circle") ? 
                position_gradients[y][x] : position_gradients[rows-1-y][x];
            score -= gradient_score * POSITION_WEIGHT;
        }
    }
    
    return score;
}

// ======================
// Move Ordering for Better Pruning
// ======================

vector<pair<double, Move>> StudentAgent::order_moves(const Board& board,
                                                     const vector<Move>& moves,
                                                     const string& player,
                                                     int rows, int cols) {
    vector<pair<double, Move>> scored_moves;
    
    for (const auto& move : moves) {
        double priority = 0.0;
        
        // Highest priority: moves to scoring area
        if (move.action == "move" && move.to.size() >= 2) {
            int tx = move.to[0], ty = move.to[1];
            if (is_score_area(tx, ty, player, rows, cols)) {
                priority = 100000.0;
            } else {
                // Distance-based priority
                int score_row = get_score_row(player, rows);
                int dist = abs(ty - score_row) + abs(tx - 5); // Distance to center of scoring
                priority = 1000.0 / (dist + 1);
            }
        }
        
        // Push moves that advance position
        if (move.action == "push") {
            priority = 500.0;
            // Extra bonus for pushing opponent pieces away
            if (move.to.size() >= 2) {
                int tx = move.to[0], ty = move.to[1];
                if (!board[ty][tx].empty() && board[ty][tx].at("owner") != player) {
                    priority += 200.0;
                }
            }
        }
        
        // Flips and rotates have lower priority
        if (move.action == "flip") priority += 20.0;
        if (move.action == "rotate") priority += 10.0;
        
        scored_moves.push_back({priority, move});
    }
    
    // Sort by priority (descending)
    sort(scored_moves.begin(), scored_moves.end(),
         [](const auto& a, const auto& b) { return a.first > b.first; });
    
    return scored_moves;
}

// ======================
// Tactical Analysis
// ======================

Move StudentAgent::find_winning_move(const Board& board,
                                    const string& player,
                                    int rows, int cols) {
    auto moves = generate_all_moves(board, player, rows, cols);
    
    for (const auto& move : moves) {
        if (move.action == "move" && move.to.size() >= 2) {
            int tx = move.to[0], ty = move.to[1];
            int fx = move.from[0], fy = move.from[1];
            
            if (is_score_area(tx, ty, player, rows, cols) &&
                !board[fy][fx].empty() &&
                board[fy][fx].at("side") == "stone") {
                
                // Simulate and check for win
                Board test_board = board;
                test_board[ty][tx] = test_board[fy][fx];
                test_board[fy][fx].clear();
                
                if (count_scoring_stones(test_board, player, rows, cols) >= 4) {
                    return move;
                }
            }
        }
    }
    
    return Move();
}

Move StudentAgent::block_threat(const Board& board,
                               const string& player,
                               int rows, int cols) {
    string opponent = (player == "circle") ? "square" : "circle";
    
    // Find opponent's winning move
    Move opp_win = find_winning_move(board, opponent, rows, cols);
    if (opp_win.action.empty()) return Move();
    
    // Generate blocking moves
    auto my_moves = generate_all_moves(board, player, rows, cols);
    
    // Priority 1: Occupy the target cell
    for (const auto& move : my_moves) {
        if (move.action == "move" && move.to.size() >= 2) {
            if (move.to[0] == opp_win.to[0] && move.to[1] == opp_win.to[1]) {
                return move;
            }
        }
    }
    
    // Priority 2: Push the threatening piece
    for (const auto& move : my_moves) {
        if (move.action == "push" && move.to.size() >= 2) {
            if (move.to[0] == opp_win.from[0] && move.to[1] == opp_win.from[1]) {
                return move;
            }
        }
    }
    
    // Priority 3: Block with a river
    for (const auto& move : my_moves) {
        if (move.action == "flip" && move.orientation != "") {
            // Check if flipping to river would block
            int x = move.from[0], y = move.from[1];
            for (auto [dx, dy] : vector<pair<int,int>>{{1,0}, {-1,0}, {0,1}, {0,-1}}) {
                int nx = x + dx, ny = y + dy;
                if (nx == opp_win.from[0] && ny == opp_win.from[1]) {
                    return move;
                }
            }
        }
    }
    
    return Move();
}

// ======================
// Move Application
// ======================

bool StudentAgent::apply_move(Board& board, const Move& move,
                             const string& player, int rows, int cols) {
    if (move.action == "move") {
        if (move.from.size() < 2 || move.to.size() < 2) return false;
        int fx = move.from[0], fy = move.from[1];
        int tx = move.to[0], ty = move.to[1];
        
        board[ty][tx] = board[fy][fx];
        board[fy][fx].clear();
        return true;
    }
    else if (move.action == "push") {
        if (move.from.size() < 2 || move.to.size() < 2 || move.pushed_to.size() < 2) return false;
        int fx = move.from[0], fy = move.from[1];
        int tx = move.to[0], ty = move.to[1];
        int px = move.pushed_to[0], py = move.pushed_to[1];
        
        Piece pusher = board[fy][fx];
        board[py][px] = board[ty][tx];
        
        // River becomes stone after push
        if (pusher.at("side") == "river") {
            pusher["side"] = "stone";
            pusher.erase("orientation");
        }
        
        board[ty][tx] = pusher;
        board[fy][fx].clear();
        return true;
    }
    else if (move.action == "flip") {
        if (move.from.size() < 2) return false;
        int x = move.from[0], y = move.from[1];
        
        if (board[y][x].at("side") == "stone") {
            board[y][x]["side"] = "river";
            board[y][x]["orientation"] = move.orientation;
        } else {
            board[y][x]["side"] = "stone";
            board[y][x].erase("orientation");
        }
        return true;
    }
    else if (move.action == "rotate") {
        if (move.from.size() < 2) return false;
        int x = move.from[0], y = move.from[1];
        board[y][x]["orientation"] = move.orientation;
        return true;
    }
    
    return false;
}

void StudentAgent::undo_move(Board& board, const Move& move,
                            const string& player,
                            const Piece& orig_from,
                            const Piece& orig_to,
                            const Piece& orig_pushed) {
    if (move.action == "move") {
        int fx = move.from[0], fy = move.from[1];
        int tx = move.to[0], ty = move.to[1];
        
        board[fy][fx] = orig_from;
        if (orig_to.empty()) {
            board[ty][tx].clear();
        } else {
            board[ty][tx] = orig_to;
        }
    }
    else if (move.action == "push") {
        int fx = move.from[0], fy = move.from[1];
        int tx = move.to[0], ty = move.to[1];
        int px = move.pushed_to[0], py = move.pushed_to[1];
        
        board[fy][fx] = orig_from;
        board[ty][tx] = orig_to;
        board[py][px].clear();
    }
    else if (move.action == "flip" || move.action == "rotate") {
        int x = move.from[0], y = move.from[1];
        board[y][x] = orig_from;
    }
}

// ======================
// Minimax with Alpha-Beta and Transposition Table
// ======================

pair<Move, double> StudentAgent::minimax_ab(Board& board,
                                           int depth,
                                           bool is_max,
                                           double alpha,
                                           double beta,
                                           int rows, int cols,
                                           double time_limit) {
    // Check transposition table
    uint64_t hash = compute_zobrist_hash(board, rows, cols);
    
    // Use transposition table for non-root nodes
    if (depth > 0 && transposition_table.count(hash)) {
        TTEntry& entry = transposition_table[hash];
        if (entry.depth >= depth) {
            if (entry.flag == 0) { // Exact score
                return {entry.best_move, entry.score};
            }
            if (entry.flag == 1 && entry.score > alpha) { // Lower bound
                alpha = entry.score;
            }
            if (entry.flag == 2 && entry.score < beta) { // Upper bound  
                beta = entry.score;
            }
            if (alpha >= beta) {
                return {entry.best_move, entry.score};
            }
        }
    }
    
    // Terminal evaluation
    if (depth == 0) {
        PieceMap my_pieces, opp_pieces;
        build_piece_maps(board, my_pieces, opp_pieces, rows, cols);
        double eval = evaluate_position(board, my_pieces, opp_pieces, rows, cols);
        return {Move(), eval};
    }
    
    string current_player = is_max ? MY_SIDE : OPP_SIDE;
    auto moves = generate_all_moves(board, current_player, rows, cols);
    
    if (moves.empty()) {
        PieceMap my_pieces, opp_pieces;
        build_piece_maps(board, my_pieces, opp_pieces, rows, cols);
        double eval = evaluate_position(board, my_pieces, opp_pieces, rows, cols);
        return {Move(), eval};
    }
    
    // Order moves for better alpha-beta pruning
    auto scored_moves = order_moves(board, moves, current_player, rows, cols);
    
    // Beam search at higher depths
    int max_moves = scored_moves.size();
    if (depth >= 3) {
        max_moves = std::min(MAX_BEAM_WIDTH, (int)scored_moves.size());
    }
    
    Move best_move;
    double best_value = is_max ? -1e9 : 1e9;
    int flag = 0; // Exact by default
    
    for (int i = 0; i < max_moves; ++i) {
        const Move& move = scored_moves[i].second;
        
        // Save original state
        Piece orig_from, orig_to, orig_pushed;
        if (!move.from.empty() && move.from.size() >= 2) {
            orig_from = board[move.from[1]][move.from[0]];
        }
        if (!move.to.empty() && move.to.size() >= 2) {
            orig_to = board[move.to[1]][move.to[0]];
        }
        if (!move.pushed_to.empty() && move.pushed_to.size() >= 2) {
            orig_pushed = board[move.pushed_to[1]][move.pushed_to[0]];
        }
        
        // Apply move
        if (!apply_move(board, move, current_player, rows, cols)) {
            continue;
        }
        
        // Check for immediate win
        int stones = count_scoring_stones(board, current_player, rows, cols);
        if (stones >= 4) {
            undo_move(board, move, current_player, orig_from, orig_to, orig_pushed);
            double win_value = is_max ? 10000000.0 : -10000000.0;
            
            // Store exact win in transposition table
            transposition_table[hash] = {move, win_value, depth, 0};
            return {move, win_value};
        }
        
        // Recursion
        auto [_, value] = minimax_ab(board, depth - 1, !is_max, alpha, beta, rows, cols, time_limit);
        
        // Undo move
        undo_move(board, move, current_player, orig_from, orig_to, orig_pushed);
        
        // Update best move and bounds
        if (is_max) {
            if (value > best_value) {
                best_value = value;
                best_move = move;
            }
            alpha = std::max(alpha, best_value);
            if (best_value >= beta) {
                flag = 1; // Lower bound (fail-high)
                break;
            }
        } else {
            if (value < best_value) {
                best_value = value;
                best_move = move;
            }
            beta = std::min(beta, best_value);
            if (best_value <= alpha) {
                flag = 2; // Upper bound (fail-low)
                break;
            }
        }
    }
    
    // Store in transposition table
    if (transposition_table.size() < 100000) { // Limit table size
        transposition_table[hash] = {best_move, best_value, depth, flag};
    }
    
    return {best_move, best_value};
}

// ======================
// Main Decision Function
// ======================

Move StudentAgent::choose(const Board& board, int rows, int cols,
                         const vector<int>& last_move,
                         float current_player_time, float opponent_time) {
    auto start_time = std::chrono::steady_clock::now();
    
    move_count++;
    
    // Immediate tactical checks
    Move win_move = find_winning_move(board, MY_SIDE, rows, cols);
    if (!win_move.action.empty()) {
        return win_move;
    }
    
    Move block_move = block_threat(board, MY_SIDE, rows, cols);
    if (!block_move.action.empty()) {
        return block_move;
    }
    
    // Adaptive depth control based on time and game phase
    int depth = 3;
    if (current_player_time < 3.0) {
        depth = 1; // Panic mode
    } else if (current_player_time < 8.0) {
        depth = 2; // Fast mode
    } else if (current_player_time < 20.0) {
        depth = 3; // Normal mode
    } else if (move_count < 15) {
        depth = 4; // Deep opening analysis
    } else if (move_count > ENDGAME_MOVES) {
        depth = 2; // Speed up endgame
    } else {
        // Mid-game: balance based on position complexity
        int my_stones = count_scoring_stones(board, MY_SIDE, rows, cols);
        int opp_stones = count_scoring_stones(board, OPP_SIDE, rows, cols);
        
        if (my_stones >= 2 || opp_stones >= 2) {
            depth = 4; // Critical phase
        }
    }
    
    // Avoid repetition
    uint64_t hash = compute_zobrist_hash(board, rows, cols);
    if (game_history.count(hash) > 0 && move_count < ENDGAME_MOVES) {
        // Try different evaluation to avoid loops
        depth = std::max(1, depth - 1);
        transposition_table.clear(); // Reset for fresh evaluation
    }
    game_history.insert(hash);
    
    // Time allocation
    double time_for_move = std::min(current_player_time / 3.0, 15.0);
    
    // Run minimax search
    Board search_board = board;
    auto [best_move, best_score] = minimax_ab(search_board, depth, true, 
                                              -1e9, 1e9, rows, cols, time_for_move);
    
    // Fallback if no valid move found
    if (best_move.action.empty()) {
        auto all_moves = generate_all_moves(board, MY_SIDE, rows, cols);
        if (!all_moves.empty()) {
            auto scored = order_moves(board, all_moves, MY_SIDE, rows, cols);
            if (!scored.empty()) {
                best_move = scored[0].second;
            }
        }
    }
    
    // Track timing
    auto end_time = std::chrono::steady_clock::now();
    std::chrono::duration<double> diff = end_time - start_time;
    total_time_used += diff.count();
    
    // Debug output (optional)
    if (move_count % 10 == 0) {
        std::cout << "Move " << move_count << ": depth=" << depth 
                  << ", time=" << diff.count() << "s"
                  << ", eval=" << best_score << std::endl;
    }
    
    return best_move;
}

// ======================
// Python Bindings
// ======================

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