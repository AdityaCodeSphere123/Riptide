#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include <vector>
#include <map>
#include <string>
#include <queue>
#include <set>
#include <utility>
#include <iostream>
#include <limits> 
#include <cmath>
#include <algorithm>
#include <random>
#include "student_agent.hpp" // Include our new header

// --- Namespaces ---
using namespace std;
namespace py = pybind11;

// --- Constants ---
const int BRANCHING_FACTOR_LIMIT = 50; // From friend's code
const double EPS = 1e-9;               // From friend's code
const int MAX_BOARD_ROWS = 17;         // From assignment PDF [cite: 19]
const int MAX_BOARD_COLS = 16;         // From assignment PDF [cite: 19]

// --- Helper Functions (Dynamic) ---
// These helpers now replace the hard-coded logic

inline int top_score_row() {
    return 2; // Per gameEngine.py
}
inline int bottom_score_row(int rows) {
    return rows - 3; // Per gameEngine.py
}

inline bool in_bounds(int x, int y, int cols, int rows) {
    return x >= 0 && x < cols && y >= 0 && y < rows;
}

// CRITICAL FIX: Uses score_cols vector instead of hard-coded 4-7
inline bool is_in_score_cols(int x, const std::vector<int>& score_cols) {
    if (score_cols.empty()) return false;
    return x >= score_cols.front() && x <= score_cols.back();
}

inline bool piece_is_river(const Piece &p) {
    auto it = p.find("side");
    return it != p.end() && it->second == "river";
}
inline bool piece_is_stone(const Piece &p) {
    return !piece_is_river(p);
}
inline const std::string piece_owner(const Piece &p) {
    auto it = p.find("owner");
    return (it != p.end()) ? it->second : std::string();
}

// CRITICAL FIX: Uses dynamic rows and score_cols
inline bool is_my_score_cell(int x, int y, const string& player, int rows, const std::vector<int>& score_cols) {
    if (!is_in_score_cols(x, score_cols)) return false;
    return (player == "circle") ? 
           (y == top_score_row()) : 
           (y == bottom_score_row(rows));
}

// CRITICAL FIX: Uses dynamic rows and score_cols
inline bool is_opponent_score_cell(int x, int y, const string& player, int rows, const std::vector<int>& score_cols) {
    if (!is_in_score_cols(x, score_cols)) return false;
    return (player == "circle") ? 
           (y == bottom_score_row(rows)) : 
           (y == top_score_row());
}


// --- StudentAgent Method Implementations ---

/**
 * @brief Constructor
 */
StudentAgent::StudentAgent(std::string side) 
    : MY_SIDE(std::move(side)), rng(1337) // Fixed seed for deterministic hashing
{
    OPP_SIDE = (MY_SIDE == "circle") ? "square" : "circle";
    // Initialize Zobrist table for max possible board size
    initialize_zobrist_table(MAX_BOARD_ROWS, MAX_BOARD_COLS);
}

/**
 * @brief BFS for generating distance grids dynamically
 */
std::vector<std::vector<int>> StudentAgent::run_bfs(
    int rows, int cols, const std::vector<std::pair<int, int>>& start_nodes)
{
    std::vector<std::vector<int>> dist(rows, std::vector<int>(cols, 999));
    std::queue<std::pair<int, int>> q;

    for (const auto& node : start_nodes) {
        dist[node.second][node.first] = 0;
        q.push(node);
    }

    const std::vector<std::pair<int, int>> DIRS = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

    while (!q.empty()) {
        auto [x, y] = q.front();
        q.pop();

        for (auto [dx, dy] : DIRS) {
            int nx = x + dx;
            int ny = y + dy;
            if (in_bounds(nx, ny, cols, rows) && dist[ny][nx] == 999) {
                dist[ny][nx] = dist[y][x] + 1;
                q.push({nx, ny});
            }
        }
    }
    return dist;
}

/**
 * @brief Generates and caches the distance grids
 */
void StudentAgent::generate_distance_grids(int rows, int cols, const std::vector<int>& score_cols) {
    // Generate start nodes for Circle's score area
    std::vector<std::pair<int, int>> circle_goals;
    int circle_goal_row = top_score_row();
    for (int x : score_cols) {
        circle_goals.push_back({x, circle_goal_row});
    }
    this->distance_grid_circle = run_bfs(rows, cols, circle_goals);

    // Generate start nodes for Square's score area
    std::vector<std::pair<int, int>> square_goals;
    int square_goal_row = bottom_score_row(rows);
    for (int x : score_cols) {
        square_goals.push_back({x, square_goal_row});
    }
    this->distance_grid_square = run_bfs(rows, cols, square_goals);
}


/**
 * @brief Main 'choose' function (from Starter Code)
 */
Move StudentAgent::choose(const Board& board, 
                          int rows, 
                          int cols, 
                          const std::vector<int>& score_cols, 
                          float current_player_time, 
                          float opponent_time) 
{
    // --- 1. Initialize Heuristics (if board size changed) ---
    // This makes the bot adapt to 13x12, 15x14, or 17x16 boards
    if (this->distance_grid_circle.empty() || this->distance_grid_circle.size() != rows) {
        generate_distance_grids(rows, cols, score_cols);
    }

    // --- 2. Setup (from friend's code) ---
    double time_left = (current_player_time > 0.0f) ? current_player_time : 60.0;
    int depth = 3; // Default depth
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
    
    // --- 3. Call Minimax ---
    Board search_board = board; // Pass a mutable copy
    int search_depth = depth;
    auto result = this->minimax(
        search_board, my_pieces, opp_pieces, 
        depth, this->MY_SIDE, 
        -1e18, 1e18, 
        game_history_hashes, search_depth,
        rows, cols, score_cols // Pass dynamic board info
    );
    Move best_move = result.first;

    // --- 4. Update Zobrist History (from friend's code) ---
    // (We apply the move to a temp board just to get the hash of the resulting state)
    Board next_board_state = board;
    if (!best_move.action.empty()) {
        if (best_move.action == "move") {
            pair<int, int> from = {best_move.from[0], best_move.from[1]};
            pair<int, int> to   = {best_move.to[0], best_move.to[1]};
            Piece piece_to_move = next_board_state[from.second][from.first];
            next_board_state[to.second][to.first] = piece_to_move;
            next_board_state[from.second][from.first].clear();
        } else if (best_move.action == "push") {
            pair<int, int> from = {best_move.from[0], best_move.from[1]};
            pair<int, int> to   = {best_move.to[0],   best_move.to[1]};
            pair<int, int> pushed_to = {best_move.pushed_to[0], best_move.pushed_to[1]};
            Piece pushing_piece = next_board_state[from.second][from.first];
            Piece pushed_piece  = next_board_state[to.second][to.first];
            next_board_state[pushed_to.second][pushed_to.first] = pushed_piece;
            if (piece_is_river(pushing_piece)) {
                pushing_piece["side"] = "stone";
                pushing_piece.erase("orientation");
            }
            next_board_state[to.second][to.first] = pushing_piece;
            next_board_state[from.second][from.first].clear();
        } else if (best_move.action == "flip") {
            pair<int, int> from = {best_move.from[0], best_move.from[1]};
            Piece& piece_to_flip = next_board_state[from.second][from.first];
            if (piece_is_river(piece_to_flip)) {
                piece_to_flip["side"] = "stone";
                piece_to_flip.erase("orientation");
            } else {
                piece_to_flip["side"] = "river";
                piece_to_flip["orientation"] = best_move.orientation;
            }
        } else if (best_move.action == "rotate") {
            pair<int, int> from = {best_move.from[0], best_move.from[1]};
            next_board_state[from.second][from.first]["orientation"] = best_move.orientation;
        }
    }

    uint64_t next_hash = calculate_zobrist_hash(next_board_state, rows, cols);
    game_history_hashes.insert(next_hash);
    
    return best_move;
}

/**
 * @brief Deep evaluation function (from friend's code, made dynamic)
 */
double StudentAgent::evaluate(Board& board,
                              PieceMap& my_pieces,
                              PieceMap& opp_pieces,
                              int rows, int cols, const std::vector<int>& score_cols)
{
    // Use the dynamically generated distance grids
    const auto& my_dist_grid = (MY_SIDE == "circle") ? this->distance_grid_circle : this->distance_grid_square;
    
    const struct Weights {
        const double my_done = 50000.0;
        const double opp_done = -30000.0;
        const double attacker_min_dist = -20.0;
        const double attacker_avg_dist = -15.0;
        // (Removed gradient weight)
        const double adj_friendly_stone = -12.0;
        const double adj_opponent_stone = -8.0;
        const double adj_friendly_river = 4.0;
        const double adj_opponent_river = -4.0;
        const double defensive_posture = 20.0;
        const double threat_response = -80.0;
        const double penetration_multiplier = 15.0;
    } W;

    const int DEFENSE_THRESHOLD_ROW = rows / 2;
    
    double offensive_score = 0.0;
    double defensive_score = 0.0;
    int attacker_count = 0;
    int my_done = 0, opp_done = 0;
    int min_attacker_dist = 1000;
    double sum_attacker_dist = 0.0;

    std::vector<std::pair<int, int>> all_my_positions;
    all_my_positions.reserve(my_pieces.size());
    for (const auto& pr : my_pieces) {
        all_my_positions.push_back(pr.first);
    }
    auto is_rearmost = [&](const std::pair<int, int>& a, const std::pair<int, int>& b) {
        return (MY_SIDE == "circle") ? (a.second > b.second) : (a.second < b.second);
    };
    size_t num_defenders = std::min((size_t)4, all_my_positions.size());
    if (!all_my_positions.empty()) {
        std::partial_sort(all_my_positions.begin(), all_my_positions.begin() + num_defenders, all_my_positions.end(), is_rearmost);
    }
    std::set<std::pair<int, int>> defender_positions(all_my_positions.begin(), all_my_positions.begin() + num_defenders);

    const std::vector<std::pair<int, int>> ADJ_DIRS = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};

    for (const auto& pr : my_pieces) {
        const auto& pos = pr.first;
        const auto& piece = pr.second;
        const int x = pos.first;
        const int y = pos.second;

        if (is_my_score_cell(x, y, MY_SIDE, rows, score_cols) && piece_is_stone(piece)) {
            my_done++;
        }
        if (defender_positions.count(pos)) {
            if (piece_is_river(piece)) defensive_score += 2.0;
            bool out_of_position = (MY_SIDE == "circle" && y < DEFENSE_THRESHOLD_ROW) || (MY_SIDE != "circle" && y > DEFENSE_THRESHOLD_ROW);
            if (out_of_position) defensive_score -= 5.0;
        } else {
            attacker_count++;
            int dist = my_dist_grid[y][x]; // Use dynamic grid
            min_attacker_dist = std::min(min_attacker_dist, dist);
            sum_attacker_dist += dist;

            for (auto [dx, dy] : ADJ_DIRS) {
                int nx = x + dx, ny = y + dy;
                if (in_bounds(nx, ny, cols, rows) && !board[ny][nx].empty()) {
                    const auto& neighbor_piece = board[ny][nx];
                    if (piece_owner(neighbor_piece) == MY_SIDE) {
                        offensive_score += piece_is_stone(neighbor_piece) ? W.adj_friendly_stone : W.adj_friendly_river;
                    } else {
                        offensive_score += piece_is_stone(neighbor_piece) ? W.adj_opponent_stone : W.adj_opponent_river;
                    }
                }
            }
            // (Removed gradient score)
        }
    }

    if (attacker_count > 0) {
        offensive_score += min_attacker_dist * W.attacker_min_dist;
        offensive_score += (sum_attacker_dist / attacker_count) * W.attacker_avg_dist;
    }
    defensive_score *= W.defensive_posture;

    double total_threat_penalty = 0.0;
    int opp_scored_count = 0;
    for (const auto& pr : opp_pieces) {
        const int opp_x = pr.first.first;
        const int opp_y = pr.first.second;

        if (is_opponent_score_cell(opp_x, opp_y, MY_SIDE, rows, score_cols)) {
            opp_scored_count++;
        }

        bool is_threat = (MY_SIDE == "circle" && opp_y >= DEFENSE_THRESHOLD_ROW) || (MY_SIDE != "circle" && opp_y <= DEFENSE_THRESHOLD_ROW);
        if (is_threat) {
            if (defender_positions.empty()) {
                total_threat_penalty += 500.0;
            } else {
                int min_dist_to_defender = 1000;
                for (const auto& def_pos : defender_positions) {
                    min_dist_to_defender = std::min(min_dist_to_defender, abs(opp_x - def_pos.first) + abs(opp_y - def_pos.second));
                }
                int penetration = abs(opp_y - DEFENSE_THRESHOLD_ROW);
                total_threat_penalty += min_dist_to_defender + (penetration * W.penetration_multiplier);
            }
        }
    }
    defensive_score += total_threat_penalty * W.threat_response;
    
    // Get win-count from score_cols size
    int WIN_COUNT = score_cols.size(); 
    if (WIN_COUNT == 0) WIN_COUNT = 4; // Failsafe

    if (my_done >= WIN_COUNT) my_done = 1000000000; 
    if (opp_scored_count >= WIN_COUNT) opp_scored_count = 1000000000;
    
    return (my_done * W.my_done) + (opp_scored_count * W.opp_done) + offensive_score + defensive_score;
}

/**
 * @brief Fast move-ordering heuristic (from friend's code, made dynamic)
 */
double StudentAgent::fast_move_score(const Move& m,
                       const Board& board,
                       const std::string& owner,
                       int rows, int cols, const std::vector<int>& score_cols)
{
    struct W {
        double progress_to_goal        = 6.0;
        // (removed positional_gradient)
        double push_opponent_bonus     = 18.0;
        double push_opponent_penalty   = -35.0;
        double flip_to_river_defender  = 22.0;
        double flip_to_river_attacker  = 6.0;
        double flip_to_stone_value     = 2.5;
        double rotate_value            = 0.5;
        double local_enemy_adj_bonus   = 3.0;
        double local_friendly_penalty  = -7.0;
        double score_goal_bonus        = 8000.0;
        double push_to_score_bonus     = 4500.0;
    } Wt;

    // Use dynamic distance grids
    const auto& my_dist_grid = (owner == "circle") ? this->distance_grid_circle : this->distance_grid_square;
    const auto& opp_dist_grid = (owner == "circle") ? this->distance_grid_square : this->distance_grid_circle;
    const int DEFENSE_ROW = (owner == "circle") ? (rows * 2/3) : (rows * 1/3); // Dynamic defense row

    auto inb = [&](int x, int y){ return in_bounds(x,y,cols,rows); };
    auto cell_at = [&](int x, int y) -> const Piece& { return board[y][x]; };
    auto is_my_score = [&](int x, int y)->bool { return is_my_score_cell(x,y,owner,rows,score_cols); };

    auto is_defender_by_start = [&](int sx, int sy)->bool {
        return (owner == "circle") ? (sy >= DEFENSE_ROW) : (sy <= DEFENSE_ROW);
    };

    auto neighbor_enemy_friendly_delta = [&](int tx, int ty) {
        int enemies = 0, friendlies = 0;
        if (inb(tx-1, ty) && !cell_at(tx-1,ty).empty()) { (piece_owner(cell_at(tx-1,ty)) == owner ? ++friendlies : ++enemies); }
        if (inb(tx+1, ty) && !cell_at(tx+1,ty).empty()) { (piece_owner(cell_at(tx+1,ty)) == owner ? ++friendlies : ++enemies); }
        if (inb(tx, ty-1) && !cell_at(tx,ty-1).empty()) { (piece_owner(cell_at(tx,ty-1)) == owner ? ++friendlies : ++enemies); }
        if (inb(tx, ty+1) && !cell_at(tx,ty+1).empty()) { (piece_owner(cell_at(tx,ty+1)) == owner ? ++friendlies : ++enemies); }
        return std::make_pair(enemies, friendlies);
    };

    if (m.action == "move") {
        int sx = m.from[0], sy = m.from[1];
        int tx = m.to[0], ty = m.to[1];
        double score = (double)(my_dist_grid[sy][sx] - my_dist_grid[ty][tx]) * Wt.progress_to_goal;

        if (inb(sx,sy) && inb(tx,ty) && !cell_at(sx,sy).empty() && piece_is_stone(cell_at(sx,sy)) && is_my_score(tx,ty)) {
            score += Wt.score_goal_bonus;
            return score;
        }
        if (is_defender_by_start(sx, sy)) {
            auto pr = neighbor_enemy_friendly_delta(tx, ty);
            score += pr.first * Wt.local_enemy_adj_bonus;
            score += pr.second * Wt.local_friendly_penalty;
        }
        return score;
    }

    if (m.action == "push") {
        int sx = m.from[0], sy = m.from[1];
        int mx = m.to[0], my = m.to[1];
        int fx = m.pushed_to[0], fy = m.pushed_to[1];

        double score = (double)(my_dist_grid[sy][sx] - my_dist_grid[my][mx]) * Wt.progress_to_goal;

        bool pushed_cell_valid = inb(mx,my) && !cell_at(mx,my).empty();
        bool pushed_is_opponent = false;
        if (pushed_cell_valid) pushed_is_opponent = (piece_owner(cell_at(mx,my)) != owner);

        if (pushed_is_opponent) {
            double before = (double)opp_dist_grid[my][mx];
            double after  = (double)opp_dist_grid[fy][fx];
            double delta = after - before;
            score += delta * Wt.progress_to_goal;
            if (delta > 0.5) score += Wt.push_opponent_bonus;
            else if (delta < -0.5) score += Wt.push_opponent_penalty;

            if (is_opponent_score_cell(fx, fy, owner, rows, score_cols)) score += Wt.push_opponent_penalty * 0.8;
        } else {
            double before = (double)my_dist_grid[my][mx];
            double after  = (double)my_dist_grid[fy][fx];
            score += (before - after) * (Wt.progress_to_goal * 0.5);
        }

        if (inb(fx,fy) && is_my_score(fx,fy)) score += Wt.push_to_score_bonus;

        if (is_defender_by_start(sx, sy)) {
            auto pr = neighbor_enemy_friendly_delta(mx, my);
            score += pr.first * (Wt.local_enemy_adj_bonus * 1.2);
            score += pr.second * (Wt.local_friendly_penalty * 0.6);
        }
        return score;
    }

    if (m.action == "flip") {
        int x = m.from[0], y = m.from[1];
        if (!inb(x,y) || cell_at(x,y).empty()) return 0.0;
        const Piece &p = cell_at(x,y);
        if (piece_is_stone(p)) {
            bool in_def_band = (owner == "circle") ? (y >= DEFENSE_ROW) : (y <= DEFENSE_ROW);
            return in_def_band ? Wt.flip_to_river_defender : Wt.flip_to_river_attacker;
        } else {
            return Wt.flip_to_stone_value * (my_dist_grid[y][x] > 0 ? (10.0 / my_dist_grid[y][x]) : 10.0);
        }
    }

    if (m.action == "rotate") {
        return Wt.rotate_value;
    }
    return 0.0;
}


/**
 * @brief Minimax implementation (from friend's code, made dynamic)
 */
pair<Move,double> StudentAgent::minimax(
    Board &board, 
    PieceMap &my_pieces, 
    PieceMap &opp_pieces, 
    int depth, 
    string owner, 
    double alpha, 
    double beta,
    const std::set<uint64_t>& history, 
    int search_depth,
    int rows, int cols, const std::vector<int>& score_cols // Dynamic params
) 
{
    uint64_t current_hash = this->calculate_zobrist_hash(board, rows, cols);
    if (depth == search_depth - 1) { 
        if (history.count(current_hash)) {
            return {Move(), -1e18}; // Penalize repeated state
        }
    }
    if (depth == 0) {
        return {Move(), this->evaluate(board, my_pieces, opp_pieces, rows, cols, score_cols)};
    }

    vector<pair<double, Move>> moves;
    PieceMap &owner_pieces = (owner == MY_SIDE) ? my_pieces : opp_pieces;
    PieceMap &opponent_pieces = (owner == MY_SIDE) ? opp_pieces : my_pieces;

    vector<pair<int,int>> starts;
    starts.reserve(owner_pieces.size());
    for (const auto &pr : owner_pieces) starts.push_back(pr.first);
    
    const vector<pair<int,int>> DIRS = {{1,0},{-1,0},{0,1},{0,-1}};

    // --- MOVE GENERATION ---
    for (const auto &start : starts) {
        if (owner_pieces.find(start) == owner_pieces.end()) continue;
        int x = start.first, y = start.second;
        const Piece &piece = owner_pieces.at(start);
        string side_type = piece_is_stone(piece) ? "stone" : "river";

        for (auto [dx,dy] : DIRS) {
            int nx = x + dx, ny = y + dy;
            if (!in_bounds(nx, ny, cols, rows)) continue;
            if (is_opponent_score_cell(nx, ny, owner, rows, score_cols)) continue;

            if (board[ny][nx].empty()) {
                Move cur = {"move", {x,y}, {nx,ny}, {}, ""};
                moves.push_back({fast_move_score(cur, board, owner, rows, cols, score_cols), cur});
            }
            else {
                const Piece &adj_piece = board[ny][nx];
                if (side_type == "stone") {
                    if (piece_is_river(adj_piece)) {
                        set<pair<int,int>> vis, evaluated_destinations, queued;
                        queue<pair<int,int>> q;
                        q.push({nx,ny});
                        queued.insert({nx,ny});
                        while (!q.empty()) {
                            auto [x1,y1] = q.front(); q.pop();
                            if (vis.count({x1,y1})) continue;
                            vis.insert({x1,y1});
                            auto cell = board[y1][x1];
                            if (cell.empty() || !piece_is_river(cell)) continue;
                            string orientation = cell.at("orientation");
                            vector<pair<int,int>> flow_dirs = (orientation == "horizontal") ? vector<pair<int,int>>{{1,0},{-1,0}} : vector<pair<int,int>>{{0,1},{0,-1}};
                            for (auto fd : flow_dirs) {
                                int fdx = fd.first, fdy = fd.second;
                                int cx = x1 + fdx, cy = y1 + fdy;
                                while (in_bounds(cx, cy, cols, rows)) {
                                    if (cx == x && cy == y) { cx += fdx; cy += fdy; continue; }
                                    if (is_opponent_score_cell(cx, cy, owner, rows, score_cols)) break;
                                    const auto &next_cell = board[cy][cx];
                                    if (next_cell.empty()) {
                                        if (evaluated_destinations.insert({cx,cy}).second) {
                                            Move cur = {"move", {x,y}, {cx,cy}, {}, ""};
                                            moves.push_back({fast_move_score(cur, board, owner, rows, cols, score_cols), cur});
                                        }
                                        cx += fdx; cy += fdy;
                                    } else {
                                        if (piece_is_river(next_cell)) {
                                            if (!vis.count({cx,cy}) && !queued.count({cx,cy})) { q.push({cx,cy}); queued.insert({cx,cy}); }
                                            break;
                                        } else break;
                                    }
                                }
                            }
                        }
                    } else {
                        int nx2 = x + 2*dx, ny2 = y + 2*dy;
                        if (!in_bounds(nx2, ny2, cols, rows) || !board[ny2][nx2].empty() || is_opponent_score_cell(nx, ny, owner, rows, score_cols)) continue;
                        
                        const Piece &pushed_piece = board[ny][nx];
                        if (pushed_piece.empty()) continue;
                        string pushed_owner = pushed_piece.at("owner");
                        if (is_opponent_score_cell(nx2, ny2, pushed_owner, rows, score_cols)) continue;

                        Move cur = {"push", {x,y}, {nx,ny}, {nx2,ny2}, ""};
                        moves.push_back({fast_move_score(cur, board, owner, rows, cols, score_cols), cur});
                    }
                } else { // our piece is river
                    if (piece_is_river(board[ny][nx])) {
                         set<pair<int,int>> vis, evaluated_destinations, queued;
                        queue<pair<int,int>> q;
                        q.push({nx,ny});
                        queued.insert({nx,ny});
                        while (!q.empty()) {
                            auto [x1,y1] = q.front(); q.pop();
                            if (vis.count({x1,y1})) continue;
                            vis.insert({x1,y1});
                            auto cell = board[y1][x1];
                            if (cell.empty() || !piece_is_river(cell)) continue;
                            string orientation = cell.at("orientation");
                            vector<pair<int,int>> flow_dirs = (orientation == "horizontal") ? vector<pair<int,int>>{{1,0},{-1,0}} : vector<pair<int,int>>{{0,1},{0,-1}};
                            for (auto fd : flow_dirs) {
                                int fdx = fd.first, fdy = fd.second;
                                int cx = x1 + fdx, cy = y1 + fdy;
                                while (in_bounds(cx, cy, cols, rows)) {
                                    if (cx == x && cy == y) { cx += fdx; cy += fdy; continue; }
                                    if (is_opponent_score_cell(cx, cy, owner, rows, score_cols)) break;
                                    const auto &next_cell = board[cy][cx];
                                    if (next_cell.empty()) {
                                        if (evaluated_destinations.insert({cx,cy}).second) {
                                            Move cur = {"move", {x,y}, {cx,cy}, {}, ""};
                                            moves.push_back({fast_move_score(cur, board, owner, rows, cols, score_cols), cur});
                                        }
                                        cx += fdx; cy += fdy;
                                    } else {
                                        if (piece_is_river(next_cell)) {
                                            if (!vis.count({cx,cy}) && !queued.count({cx,cy})) { q.push({cx,cy}); queued.insert({cx,cy}); }
                                            break;
                                        } else break;
                                    }
                                }
                            }
                        }
                    } 
                    else { // River pushing a stone
                        set<pair<int, int>> landing_spots, visited_rivers;
                        queue<pair<int, int>> q;
                        q.push({nx, ny});
                        visited_rivers.insert({nx, ny});
                        Piece &pushed_piece_check = board[ny][nx];
                        string pushed_owner_check = pushed_piece_check.at("owner");
                        while (!q.empty()) {
                            auto [current_x, current_y] = q.front(); q.pop();
                            string orientation = (current_x == nx && current_y == ny) ? piece.at("orientation") : board[current_y][current_x].at("orientation");
                            vector<pair<int, int>> flow_dirs = (orientation == "horizontal") ? vector<pair<int, int>>{{1, 0}, {-1, 0}} : vector<pair<int, int>>{{0, 1}, {0, -1}};
                            for (auto dir : flow_dirs) {
                                int path_x = current_x + dir.first, path_y = current_y + dir.second;
                                while (in_bounds(path_x, path_y, cols, rows)) {
                                    if (path_x == x && path_y == y) { path_x += dir.first; path_y += dir.second; continue; }
                                    if (is_opponent_score_cell(path_x, path_y, pushed_owner_check, rows, score_cols)) break;
                                    const auto& cell_on_path = board[path_y][path_x];
                                    if (cell_on_path.empty()) {
                                        landing_spots.insert({path_x, path_y});
                                        path_x += dir.first; path_y += dir.second;
                                    } else if (piece_is_river(cell_on_path)) {
                                        if (visited_rivers.find({path_x, path_y}) == visited_rivers.end()) { q.push({path_x, path_y}); visited_rivers.insert({path_x, path_y}); }
                                        break;
                                    } else break;
                                }
                            }
                        }
                        for (const auto& landing_coord : landing_spots) {
                            Move cur = {"push", {x, y}, {nx, ny}, {landing_coord.first, landing_coord.second}, ""};
                            moves.push_back({fast_move_score(cur, board, owner, rows, cols, score_cols), cur});
                        }
                    }
                }
            }
        }
        if (side_type == "stone") {
            for (const string &new_orientation : {"horizontal", "vertical"}) {
                Move cur = {"flip", {x,y}, {x,y}, {}, new_orientation};
                moves.push_back({fast_move_score(cur, board, owner, rows, cols, score_cols), cur});
            }
        } else { // river -> stone flip
            Move cur = {"flip", {x,y}, {x,y}, {}, ""};
            moves.push_back({fast_move_score(cur, board, owner, rows, cols, score_cols), cur});
        }
        if (side_type == "river") {
            string new_orientation = (piece.at("orientation") == "horizontal") ? "vertical" : "horizontal";
            Move cur = {"rotate", {x,y}, {x,y}, {}, new_orientation};
            moves.push_back({fast_move_score(cur, board, owner, rows, cols, score_cols), cur});
        }
    }
    
    // --- MOVE ORDERING ---
    sort(moves.begin(), moves.end(), [](const auto& a, const auto& b) {
        return a.first > b.first;
    });

    // --- MINIMAX SEARCH ---
    double max_eval = -numeric_limits<double>::infinity();
    double min_eval = numeric_limits<double>::infinity();
    vector<Move> best_moves;
    int limit = std::min((int)moves.size(), BRANCHING_FACTOR_LIMIT);

    for (int i = 0; i < limit; ++i) {
        const Move &cur = moves[i].second;
        double eval = 0.0;
        
        // --- Apply Move ---
        if (cur.action == "move") {
            pair<int, int> from = {cur.from[0], cur.from[1]};
            pair<int, int> to   = {cur.to[0], cur.to[1]};
            Piece piece_to_move = board[from.second][from.first];
            board[to.second][to.first] = piece_to_move;
            board[from.second][from.first].clear();
            owner_pieces.erase(from);
            owner_pieces[to] = piece_to_move;

            auto result = minimax(board, my_pieces, opp_pieces, depth - 1, (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth, rows, cols, score_cols);
            eval = result.second;
            
            owner_pieces.erase(to);
            owner_pieces[from] = piece_to_move;
            board[from.second][from.first] = piece_to_move;
            board[to.second][to.first].clear();
        } 
        else if (cur.action == "push") {
            pair<int, int> from = {cur.from[0], cur.from[1]};
            pair<int, int> to   = {cur.to[0],   cur.to[1]};
            pair<int, int> pushed_to = {cur.pushed_to[0], cur.pushed_to[1]};
            Piece orig_from = board[from.second][from.first];
            Piece orig_to   = board[to.second][to.first];
            PieceMap& pushed_player_pieces = (orig_to.at("owner") == owner) ? owner_pieces : opponent_pieces;
            
            if (piece_is_stone(orig_from)) {
                board[pushed_to.second][pushed_to.first] = orig_to;
                board[to.second][to.first] = orig_from;
                board[from.second][from.first].clear();
                owner_pieces.erase(from);
                pushed_player_pieces.erase(to);
                owner_pieces[to] = orig_from;
                pushed_player_pieces[pushed_to] = orig_to;

                auto result = minimax(board, my_pieces, opp_pieces, depth - 1, (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth, rows, cols, score_cols);
                eval = result.second;
                
                pushed_player_pieces.erase(pushed_to);
                owner_pieces.erase(to);
                pushed_player_pieces[to] = orig_to;
                owner_pieces[from] = orig_from;
                board[from.second][from.first] = orig_from;
                board[to.second][to.first] = orig_to;
                board[pushed_to.second][pushed_to.first].clear();
            }
            else { // River pushing a stone
                Piece flipped_piece = orig_from;
                flipped_piece["side"] = "stone";
                flipped_piece.erase("orientation");
                board[pushed_to.second][pushed_to.first] = orig_to;
                board[to.second][to.first] = flipped_piece;
                board[from.second][from.first].clear();
                owner_pieces.erase(from);
                pushed_player_pieces.erase(to);
                owner_pieces[to] = flipped_piece;
                pushed_player_pieces[pushed_to] = orig_to;

                auto result = minimax(board, my_pieces, opp_pieces, depth - 1, (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth, rows, cols, score_cols);
                eval = result.second;
                
                pushed_player_pieces.erase(pushed_to);
                owner_pieces.erase(to);
                pushed_player_pieces[to] = orig_to;
                owner_pieces[from] = orig_from;
                board[from.second][from.first] = orig_from;
                board[to.second][to.first] = orig_to;
                board[pushed_to.second][pushed_to.first].clear();
            }
        }        
        else if (cur.action == "flip") {
            pair<int, int> from = {cur.from[0], cur.from[1]};
            Piece original_piece = board[from.second][from.first];
            Piece flipped_piece = original_piece;
            if (piece_is_river(original_piece)) {
                flipped_piece["side"] = "stone";
                flipped_piece.erase("orientation"); 
            } else {
                flipped_piece["orientation"] = cur.orientation;
                flipped_piece["side"] = "river";
            }
            board[from.second][from.first] = flipped_piece;
            owner_pieces[from] = flipped_piece;
        
            auto result = minimax(board, my_pieces, opp_pieces, depth - 1, (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth, rows, cols, score_cols);
            eval = result.second;
            
            board[from.second][from.first] = original_piece;
            owner_pieces[from] = original_piece;
        }
        else if (cur.action == "rotate") {
            pair<int, int> from = {cur.from[0], cur.from[1]};
            Piece original_piece = board[from.second][from.first];
            Piece rotated_piece = original_piece;
            rotated_piece["orientation"] = cur.orientation;
            board[from.second][from.first] = rotated_piece;
            owner_pieces[from] = rotated_piece;

            auto result = minimax(board, my_pieces, opp_pieces, depth - 1, (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth, rows, cols, score_cols);
            eval = result.second;
            
            board[from.second][from.first] = original_piece;
            owner_pieces[from] = original_piece;
        }

        // --- Alpha-Beta Pruning ---
        if (owner == MY_SIDE) {
            if (eval > max_eval) {
                max_eval = eval;
                best_moves.clear();
                best_moves.push_back(cur);
            }
            else if (std::abs(eval - max_eval) < EPS) { best_moves.push_back(cur); }
            alpha = std::max(alpha, max_eval);
        } else {
            if (eval < min_eval) {
                min_eval = eval;
                best_moves.clear();
                best_moves.push_back(cur);
            }
            else if (std::abs(eval - min_eval) < EPS) { best_moves.push_back(cur); }
            beta = std::min(beta, min_eval);
        }
        if (alpha > beta) break;
    }

    // --- TIE-BREAKING ---
    Move final_best_move;
    double final_eval = (owner == MY_SIDE) ? max_eval : min_eval;
    
    if (best_moves.empty()) {
        final_best_move = moves.empty() ? Move{} : moves[0].second;
        if (final_eval == -numeric_limits<double>::infinity() || final_eval == numeric_limits<double>::infinity()) {
            final_eval = moves.empty() ? evaluate(board, my_pieces, opp_pieces, rows, cols, score_cols) : moves[0].first;
        }
    } else {
        // Tie-breaking is complex; for now, just pick the first (best) one
        // from the sorted list. A full tie-break would re-apply/eval.
        final_best_move = best_moves[0];
    }
    
    return {final_best_move, final_eval};
}

// --- Zobrist Helper Implementations ---

int StudentAgent::get_piece_index(const Piece& piece) {
    const string& owner = piece.at("owner");
    const string& side = piece_is_stone(piece) ? "stone" : "river";
    if (owner == "circle") {
        if (side == "stone") return 0;
        if (piece.at("orientation") == "horizontal") return 1;
        return 2; // Circle River Vertical
    } else { // Square
        if (side == "stone") return 3;
        if (piece.at("orientation") == "horizontal") return 4;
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
                int piece_index = get_piece_index(board[y][x]);
                hash ^= zobrist_table[square_index][piece_index];
            }
        }
    }
    return hash;
}

// --- PYBIND11 Module Definition (from Starter Code) ---
PYBIND11_MODULE(student_agent_module, m) {
    py::class_<Move>(m, "Move")
        // Use .def_readwrite to match starter's non-const access
        // (Even though .def_readonly is safer)
        .def(py::init<>()) // Add a default constructor
        .def_readwrite("action", &Move::action)
        .def_readwrite("from_pos", &Move::from)
        .def_readwrite("to_pos", &Move::to)
        .def_readwrite("pushed_to", &Move::pushed_to)
        .def_readwrite("orientation", &Move::orientation);

    py::class_<StudentAgent>(m, "StudentAgent")
        .def(py::init<std::string>())
        .def("choose", &StudentAgent::choose);
}