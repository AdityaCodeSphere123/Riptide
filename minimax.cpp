#include "student_agent.hpp"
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

// --- Namespaces ---
using namespace std;

// --- Constants ---
const int BRANCHING_FACTOR_LIMIT = 50;
const double EPS = 1e-9;

// --- Helper Functions (Dynamic) ---
// (These are defined "statically" in this file)

int top_score_row() { return 2; }
int bottom_score_row(int rows) { return rows - 3; }

bool in_bounds(int x, int y, int cols, int rows) {
    return x >= 0 && x < cols && y >= 0 && y < rows;
}

bool is_in_score_cols(int x, const vector<int>& score_cols) {
    if (score_cols.empty()) return false;
    return x >= score_cols.front() && x <= score_cols.back();
}

bool piece_is_river(const Piece &p) {
    auto it = p.find("side");
    return it != p.end() && it->second == "river";
}
bool piece_is_stone(const Piece &p) {
    return !piece_is_river(p);
}
const string piece_owner(const Piece &p) {
    auto it = p.find("owner");
    return (it != p.end()) ? it->second : string();
}

bool is_my_score_cell(int x, int y, const string& player, int rows, const vector<int>& score_cols) {
    if (!is_in_score_cols(x, score_cols)) return false;
    return (player == "circle") ? (y == top_score_row()) : (y == bottom_score_row(rows));
}

bool is_opponent_score_cell(int x, int y, const string& player, int rows, const vector<int>& score_cols) {
    if (!is_in_score_cols(x, score_cols)) return false;
    return (player == "circle") ? (y == bottom_score_row(rows)) : (y == top_score_row());
}

// --- AI Logic Implementations ---

vector<vector<int>> StudentAgent::run_bfs(
    int rows, int cols, const vector<pair<int, int>>& start_nodes)
{
    vector<vector<int>> dist(rows, vector<int>(cols, 999));
    queue<pair<int, int>> q;
    for (const auto& node : start_nodes) {
        if (in_bounds(node.first, node.second, cols, rows)) {
            dist[node.second][node.first] = 0;
            q.push(node);
        }
    }
    const vector<pair<int, int>> DIRS = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    while (!q.empty()) {
        auto [x, y] = q.front(); q.pop();
        for (auto [dx, dy] : DIRS) {
            int nx = x + dx; int ny = y + dy;
            if (in_bounds(nx, ny, cols, rows) && dist[ny][nx] == 999) {
                dist[ny][nx] = dist[y][x] + 1;
                q.push({nx, ny});
            }
        }
    }
    return dist;
}

void StudentAgent::generate_distance_grids(int rows, int cols, const vector<int>& score_cols) {
    vector<pair<int, int>> circle_goals;
    int circle_goal_row = top_score_row();
    for (int x : score_cols) circle_goals.push_back({x, circle_goal_row});
    this->distance_grid_circle = run_bfs(rows, cols, circle_goals);

    vector<pair<int, int>> square_goals;
    int square_goal_row = bottom_score_row(rows);
    for (int x : score_cols) square_goals.push_back({x, square_goal_row});
    this->distance_grid_square = run_bfs(rows, cols, square_goals);
}

double StudentAgent::evaluate(Board& board,
                              PieceMap& my_pieces,
                              PieceMap& opp_pieces,
                              int rows, int cols, const vector<int>& score_cols)
{
    const auto& my_dist_grid = (MY_SIDE == "circle") ? this->distance_grid_circle : this->distance_grid_square;
    const struct Weights {
        const double my_done = 50000.0; const double opp_done = -30000.0;
        const double attacker_min_dist = -20.0; const double attacker_avg_dist = -15.0;
        const double adj_friendly_stone = -12.0; const double adj_opponent_stone = -8.0;
        const double adj_friendly_river = 4.0; const double adj_opponent_river = -4.0;
        const double defensive_posture = 20.0; const double threat_response = -80.0;
        const double penetration_multiplier = 15.0;
    } W;
    const int DEFENSE_THRESHOLD_ROW = rows / 2;
    double offensive_score = 0.0; double defensive_score = 0.0;
    int attacker_count = 0; int my_done = 0, opp_done = 0;
    int min_attacker_dist = 1000; double sum_attacker_dist = 0.0;
    vector<pair<int, int>> all_my_positions;
    all_my_positions.reserve(my_pieces.size());
    for (const auto& pr : my_pieces) all_my_positions.push_back(pr.first);
    auto is_rearmost = [&](auto& a, auto& b) {
        return (MY_SIDE == "circle") ? (a.second > b.second) : (a.second < b.second);
    };
    size_t num_defenders = min((size_t)4, all_my_positions.size());
    if (!all_my_positions.empty()) {
        partial_sort(all_my_positions.begin(), all_my_positions.begin() + num_defenders, all_my_positions.end(), is_rearmost);
    }
    set<pair<int, int>> defender_positions(all_my_positions.begin(), all_my_positions.begin() + num_defenders);
    const vector<pair<int, int>> ADJ_DIRS = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    for (const auto& pr : my_pieces) {
        const auto& pos = pr.first; const auto& piece = pr.second;
        const int x = pos.first; const int y = pos.second;
        if (is_my_score_cell(x, y, MY_SIDE, rows, score_cols) && piece_is_stone(piece)) my_done++;
        if (defender_positions.count(pos)) {
            if (piece_is_river(piece)) defensive_score += 2.0;
            bool out_of_position = (MY_SIDE == "circle" && y < DEFENSE_THRESHOLD_ROW) || (MY_SIDE != "circle" && y > DEFENSE_THRESHOLD_ROW);
            if (out_of_position) defensive_score -= 5.0;
        } else {
            attacker_count++; int dist = my_dist_grid[y][x];
            min_attacker_dist = min(min_attacker_dist, dist); sum_attacker_dist += dist;
            for (auto [dx, dy] : ADJ_DIRS) {
                int nx = x + dx, ny = y + dy;
                if (in_bounds(nx, ny, cols, rows) && !board[ny][nx].empty()) {
                    const auto& n = board[ny][nx];
                    if (piece_owner(n) == MY_SIDE) offensive_score += piece_is_stone(n) ? W.adj_friendly_stone : W.adj_friendly_river;
                    else offensive_score += piece_is_stone(n) ? W.adj_opponent_stone : W.adj_opponent_river;
                }
            }
        }
    }
    if (attacker_count > 0) {
        offensive_score += min_attacker_dist * W.attacker_min_dist;
        offensive_score += (sum_attacker_dist / attacker_count) * W.attacker_avg_dist;
    }
    defensive_score *= W.defensive_posture;
    double total_threat_penalty = 0.0; int opp_scored_count = 0;
    for (const auto& pr : opp_pieces) {
        const int opp_x = pr.first.first; const int opp_y = pr.first.second;
        if (is_opponent_score_cell(opp_x, opp_y, MY_SIDE, rows, score_cols)) opp_scored_count++;
        bool is_threat = (MY_SIDE == "circle" && opp_y >= DEFENSE_THRESHOLD_ROW) || (MY_SIDE != "circle" && opp_y <= DEFENSE_THRESHOLD_ROW);
        if (is_threat) {
            if (defender_positions.empty()) total_threat_penalty += 500.0;
            else {
                int min_dist_to_defender = 1000;
                for (const auto& def_pos : defender_positions) min_dist_to_defender = min(min_dist_to_defender, abs(opp_x - def_pos.first) + abs(opp_y - def_pos.second));
                int penetration = abs(opp_y - DEFENSE_THRESHOLD_ROW);
                total_threat_penalty += min_dist_to_defender + (penetration * W.penetration_multiplier);
            }
        }
    }
    defensive_score += total_threat_penalty * W.threat_response;
    int WIN_COUNT = score_cols.size(); if (WIN_COUNT == 0) WIN_COUNT = 4;
    if (my_done >= WIN_COUNT) my_done = 1000000000; 
    if (opp_scored_count >= WIN_COUNT) opp_scored_count = 1000000000;
    return (my_done * W.my_done) + (opp_scored_count * W.opp_done) + offensive_score + defensive_score;
}

double StudentAgent::fast_move_score(const Move& m,
                       const Board& board,
                       const string& owner,
                       int rows, int cols, const vector<int>& score_cols)
{
    struct W {
        double progress_to_goal = 6.0; double push_opponent_bonus = 18.0;
        double push_opponent_penalty = -35.0; double flip_to_river_defender = 22.0;
        double flip_to_river_attacker = 6.0; double flip_to_stone_value = 2.5;
        double rotate_value = 0.5; double local_enemy_adj_bonus = 3.0;
        double local_friendly_penalty = -7.0; double score_goal_bonus = 8000.0;
        double push_to_score_bonus = 4500.0;
    } Wt;
    const auto& my_dist_grid = (owner == "circle") ? this->distance_grid_circle : this->distance_grid_square;
    const auto& opp_dist_grid = (owner == "circle") ? this->distance_grid_square : this->distance_grid_circle;
    const int DEFENSE_ROW = (owner == "circle") ? (rows * 2/3) : (rows * 1/3);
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
        return make_pair(enemies, friendlies);
    };
    if (m.action == "move") {
        int sx = m.from[0], sy = m.from[1]; int tx = m.to[0], ty = m.to[1];
        double score = (double)(my_dist_grid[sy][sx] - my_dist_grid[ty][tx]) * Wt.progress_to_goal;
        if (inb(sx,sy) && inb(tx,ty) && !cell_at(sx,sy).empty() && piece_is_stone(cell_at(sx,sy)) && is_my_score(tx,ty)) {
            score += Wt.score_goal_bonus; return score;
        }
        if (is_defender_by_start(sx, sy)) {
            auto pr = neighbor_enemy_friendly_delta(tx, ty);
            score += pr.first * Wt.local_enemy_adj_bonus; score += pr.second * Wt.local_friendly_penalty;
        } return score;
    }
    if (m.action == "push") {
        int sx = m.from[0], sy = m.from[1]; int mx = m.to[0], my = m.to[1]; int fx = m.pushed_to[0], fy = m.pushed_to[1];
        double score = (double)(my_dist_grid[sy][sx] - my_dist_grid[my][mx]) * Wt.progress_to_goal;
        bool pushed_cell_valid = inb(mx,my) && !cell_at(mx,my).empty();
        bool pushed_is_opponent = false;
        if (pushed_cell_valid) pushed_is_opponent = (piece_owner(cell_at(mx,my)) != owner);
        if (pushed_is_opponent) {
            double before = (double)opp_dist_grid[my][mx]; double after = (double)opp_dist_grid[fy][fx];
            double delta = after - before; score += delta * Wt.progress_to_goal;
            if (delta > 0.5) score += Wt.push_opponent_bonus;
            else if (delta < -0.5) score += Wt.push_opponent_penalty;
            if (is_opponent_score_cell(fx, fy, owner, rows, score_cols)) score += Wt.push_opponent_penalty * 0.8;
        } else {
            double before = (double)my_dist_grid[my][mx]; double after = (double)my_dist_grid[fy][fx];
            score += (before - after) * (Wt.progress_to_goal * 0.5);
        }
        if (inb(fx,fy) && is_my_score(fx,fy)) score += Wt.push_to_score_bonus;
        if (is_defender_by_start(sx, sy)) {
            auto pr = neighbor_enemy_friendly_delta(mx, my);
            score += pr.first * (Wt.local_enemy_adj_bonus * 1.2); score += pr.second * (Wt.local_friendly_penalty * 0.6);
        } return score;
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
    if (m.action == "rotate") return Wt.rotate_value;
    return 0.0;
}

pair<Move,double> StudentAgent::minimax(
    Board &board, PieceMap &my_pieces, PieceMap &opp_pieces, int depth, 
    string owner, double alpha, double beta,
    const set<uint64_t>& history, int search_depth,
    int rows, int cols, const vector<int>& score_cols) 
{
    // --- TT: Store original alpha ---
    double original_alpha = alpha;

    // --- TT: Hash Check ---
    uint64_t current_hash = this->calculate_zobrist_hash(board, rows, cols);
    auto tt_it = this->transposition_table.find(current_hash);
    if (tt_it != this->transposition_table.end()) {
        TTEntry& entry = tt_it->second;
        if (entry.depth >= depth) { // Found a matching or better entry
            if (entry.type == EXACT) return {entry.best_move, entry.score};
            if (entry.type == LOWER_BOUND) alpha = max(alpha, entry.score);
            if (entry.type == UPPER_BOUND) beta = min(beta, entry.score);
            if (alpha >= beta) return {entry.best_move, entry.score};
        }
    }

    if (depth == search_depth - 1 && history.count(current_hash)) {
        return {Move(), -1e18}; // Draw by repetition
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

    // --- MOVE GENERATION (Identical to before) ---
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
            } else {
                const Piece &adj_piece = board[ny][nx];
                if (side_type == "stone") {
                    if (piece_is_river(adj_piece)) {
                        set<pair<int,int>> vis, evaluated_destinations, queued;
                        queue<pair<int,int>> q; q.push({nx,ny}); queued.insert({nx,ny});
                        while (!q.empty()) {
                            auto [x1,y1] = q.front(); q.pop();
                            if (vis.count({x1,y1})) continue;
                            vis.insert({x1,y1});
                            auto cell = board[y1][x1];
                            if (cell.empty() || !piece_is_river(cell)) continue;
                            string orientation = cell.at("orientation");
                            vector<pair<int,int>> flow_dirs = (orientation == "horizontal") ? vector<pair<int,int>>{{1,0},{-1,0}} : vector<pair<int,int>>{{0,1},{0,-1}};
                            for (auto fd : flow_dirs) {
                                int fdx = fd.first, fdy = fd.second; int cx = x1 + fdx, cy = y1 + fdy;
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
                } else { 
                    if (piece_is_river(board[ny][nx])) {
                         set<pair<int,int>> vis, evaluated_destinations, queued;
                        queue<pair<int,int>> q; q.push({nx,ny}); queued.insert({nx,ny});
                        while (!q.empty()) {
                            auto [x1,y1] = q.front(); q.pop();
                            if (vis.count({x1,y1})) continue;
                            vis.insert({x1,y1});
                            auto cell = board[y1][x1];
                            if (cell.empty() || !piece_is_river(cell)) continue;
                            string orientation = cell.at("orientation");
                            vector<pair<int,int>> flow_dirs = (orientation == "horizontal") ? vector<pair<int,int>>{{1,0},{-1,0}} : vector<pair<int,int>>{{0,1},{0,-1}};
                            for (auto fd : flow_dirs) {
                                int fdx = fd.first, fdy = fd.second; int cx = x1 + fdx, cy = y1 + fdy;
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
                        set<pair<int, int>> landing_spots, visited_rivers;
                        queue<pair<int, int>> q; q.push({nx, ny}); visited_rivers.insert({nx, ny});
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
            for (const string &o : {"horizontal", "vertical"}) { moves.push_back({fast_move_score({"flip", {x,y}, {x,y}, {}, o}, board, owner, rows, cols, score_cols), {"flip", {x,y}, {x,y}, {}, o}}); }
        } else { moves.push_back({fast_move_score({"flip", {x,y}, {x,y}, {}, ""}, board, owner, rows, cols, score_cols), {"flip", {x,y}, {x,y}, {}, ""}}); }
        if (side_type == "river") {
            string o = (piece.at("orientation") == "horizontal") ? "vertical" : "horizontal";
            moves.push_back({fast_move_score({"rotate", {x,y}, {x,y}, {}, o}, board, owner, rows, cols, score_cols), {"rotate", {x,y}, {x,y}, {}, o}});
        }
    }
    
    sort(moves.begin(), moves.end(), [](const auto& a, const auto& b) { return a.first > b.first; });

    double max_eval = -numeric_limits<double>::infinity();
    double min_eval = numeric_limits<double>::infinity();
    Move best_move_found;
    int limit = min((int)moves.size(), BRANCHING_FACTOR_LIMIT);

    for (int i = 0; i < limit; ++i) {
        const Move &cur = moves[i].second;
        double eval = 0.0;
        if (cur.action == "move") {
            pair<int, int> from = {cur.from[0], cur.from[1]}; pair<int, int> to = {cur.to[0], cur.to[1]};
            Piece p = board[from.second][from.first]; board[to.second][to.first] = p; board[from.second][from.first].clear();
            owner_pieces.erase(from); owner_pieces[to] = p;
            eval = minimax(board, my_pieces, opp_pieces, depth - 1, (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth, rows, cols, score_cols).second;
            owner_pieces.erase(to); owner_pieces[from] = p; board[from.second][from.first] = p; board[to.second][to.first].clear();
        } 
        else if (cur.action == "push") {
            pair<int, int> from = {cur.from[0], cur.from[1]}; pair<int, int> to = {cur.to[0], cur.to[1]}; pair<int, int> pushed_to = {cur.pushed_to[0], cur.pushed_to[1]};
            Piece orig_from = board[from.second][from.first]; Piece orig_to = board[to.second][to.first];
            PieceMap& pushed_player_pieces = (orig_to.at("owner") == owner) ? owner_pieces : opponent_pieces;
            if (piece_is_stone(orig_from)) {
                board[pushed_to.second][pushed_to.first] = orig_to; board[to.second][to.first] = orig_from; board[from.second][from.first].clear();
                owner_pieces.erase(from); pushed_player_pieces.erase(to); owner_pieces[to] = orig_from; pushed_player_pieces[pushed_to] = orig_to;
                eval = minimax(board, my_pieces, opp_pieces, depth - 1, (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth, rows, cols, score_cols).second;
                pushed_player_pieces.erase(pushed_to); owner_pieces.erase(to); pushed_player_pieces[to] = orig_to; owner_pieces[from] = orig_from;
                board[from.second][from.first] = orig_from; board[to.second][to.first] = orig_to; board[pushed_to.second][pushed_to.first].clear();
            } else { 
                Piece flipped_piece = orig_from; flipped_piece["side"] = "stone"; flipped_piece.erase("orientation");
                board[pushed_to.second][pushed_to.first] = orig_to; board[to.second][to.first] = flipped_piece; board[from.second][from.first].clear();
                owner_pieces.erase(from); pushed_player_pieces.erase(to); owner_pieces[to] = flipped_piece; pushed_player_pieces[pushed_to] = orig_to;
                eval = minimax(board, my_pieces, opp_pieces, depth - 1, (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth, rows, cols, score_cols).second;
                pushed_player_pieces.erase(pushed_to); owner_pieces.erase(to); pushed_player_pieces[to] = orig_to; owner_pieces[from] = orig_from;
                board[from.second][from.first] = orig_from; board[to.second][to.first] = orig_to; board[pushed_to.second][pushed_to.first].clear();
            }
        }        
        else if (cur.action == "flip") {
            pair<int, int> from = {cur.from[0], cur.from[1]}; Piece o = board[from.second][from.first]; Piece f = o;
            if (piece_is_river(o)) { f["side"] = "stone"; f.erase("orientation"); }
            else { f["orientation"] = cur.orientation; f["side"] = "river"; }
            board[from.second][from.first] = f; owner_pieces[from] = f;
            eval = minimax(board, my_pieces, opp_pieces, depth - 1, (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth, rows, cols, score_cols).second;
            board[from.second][from.first] = o; owner_pieces[from] = o;
        }
        else if (cur.action == "rotate") {
            pair<int, int> from = {cur.from[0], cur.from[1]}; Piece o = board[from.second][from.first]; Piece r = o;
            r["orientation"] = cur.orientation; board[from.second][from.first] = r; owner_pieces[from] = r;
            eval = minimax(board, my_pieces, opp_pieces, depth - 1, (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth, rows, cols, score_cols).second;
            board[from.second][from.first] = o; owner_pieces[from] = o;
        }

        if (owner == MY_SIDE) {
            if (eval > max_eval) { max_eval = eval; best_move_found = cur; }
            alpha = max(alpha, max_eval);
        } else {
            if (eval < min_eval) { min_eval = eval; best_move_found = cur; }
            beta = min(beta, min_eval);
        }
        if (alpha > beta) break;
    }

    double final_eval = (owner == MY_SIDE) ? max_eval : min_eval;
    if (moves.empty()) { // No moves found
        if (final_eval == -numeric_limits<double>::infinity() || final_eval == numeric_limits<double>::infinity()) {
             final_eval = evaluate(board, my_pieces, opp_pieces, rows, cols, score_cols);
        }
    } else if (best_move_found.action.empty()) {
        best_move_found = moves[0].second; // Failsafe
    }

    // --- TT: Store Entry ---
    TTEntry entry;
    entry.score = final_eval;
    entry.depth = depth;
    entry.best_move = best_move_found;
    if (final_eval <= original_alpha) entry.type = UPPER_BOUND; // Failed low
    else if (final_eval >= beta) entry.type = LOWER_BOUND; // Failed high
    else entry.type = EXACT;
    this->transposition_table[current_hash] = entry;

    return {best_move_found, final_eval};
}