#include <vector>
#include <map>
#include <string>
#include <queue>
#include <set>
#include <utility>
#include <fstream>
#include "agent.hpp"
#include "student_agent.hpp"
#include <iostream>
#include <climits>
#include <iomanip>
#include <chrono>
#include <algorithm> 
#include <limits> 
#include <cmath>
using namespace std;

const int BRANCHING_FACTOR_LIMIT = 50;
const double EPS = 1e-9;
using Piece = map<string, string>;
using PieceMap = map<pair<int, int>, Piece>;

vector<pair<int,int>> dirs = {{1,0},{-1,0},{0,1},{0,-1}};
vector<vector<double>> gradient={
    {100,110,120,130,140,150,150,140,130,120,110,100},{120,140,200,250,400,400,400,400,250,200,140,120},{100,120,200,300,700,700,700,700,300,200,120,100},{80,80,180,200,180,160,160,180,200,180,80,80},{70,70,130,120,100,100,100,100,120,130,70,70},{60,60,60,70,60,60,60,60,70,60,60,60},{50,50,50,50,40,40,40,40,50,50,50,50},{40,40,40,40,30,30,30,30,40,40,40,40},{30,30,30,20,20,20,20,20,20,30,30,30},{20,20,20,10,10,10,10,10,10,20,20,20},{0,0,0,0,0,0,0,0,0,0,0,0},{0,0,0,0,0,0,0,0,0,0,0,0},{0,0,0,0,0,0,0,0,0,0,0,0}};
// Pre-computed distance grid for the Circle player (goal at row 2)
const std::vector<std::vector<int>> distanceGridCircle = {
    {6, 5, 4, 3, 2, 2, 2, 2, 3, 4, 5, 6}, {5, 4, 3, 2, 1, 1, 1, 1, 2, 3, 4, 5},{4, 3, 2, 1, 0, 0, 0, 0, 1, 2, 3, 4}, {5, 4, 3, 2, 1, 1, 1, 1, 2, 3, 4, 5},{6, 5, 4, 3, 2, 2, 2, 2, 3, 4, 5, 6}, {7, 6, 5, 4, 3, 3, 3, 3, 4, 5, 6, 7},{8, 7, 6, 5, 4, 4, 4, 4, 5, 6, 7, 8}, {9, 8, 7, 6, 5, 5, 5, 5, 6, 7, 8, 9},{10, 9, 8, 7, 6, 6, 6, 6, 7, 8, 9, 10},{11, 10, 9, 8, 7, 7, 7, 7, 8, 9, 10, 11},{12, 11, 10, 9, 8, 8, 8, 8, 9, 10, 11, 12},{13, 12, 11, 10, 9, 9, 9, 9, 10, 11, 12, 13},{14, 13, 12, 11, 10, 10, 10, 10, 11, 12, 13, 14}
};

// Auto-generate the distance grid for the Square player by flipping the Circle grid
const std::vector<std::vector<int>> distanceGridSquare = []{
    auto g = distanceGridCircle;
    std::reverse(g.begin(), g.end());
    return g;
}();
std::vector<std::vector<double>> gradient2 = []{
    auto g = gradient;
    std::reverse(g.begin(), g.end());
    return g;
}();

inline bool in_bounds(int x, int y, int cols, int rows) {
    return x >= 0 && x < cols && y >= 0 && y < rows;
}

inline bool is_in_score_cols(int x, int cols) {
    const int SCORE_COL_START = 4;
    const int SCORE_COL_END = 7; 
    return x >= SCORE_COL_START && x <= SCORE_COL_END;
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
inline const std::string piece_orientation(const Piece &p) {
    auto it = p.find("orientation");
    return (it != p.end()) ? it->second : std::string();
}

inline bool is_my_score_cell(int x, int y, const string& player, int rows, int cols) {
    if (!is_in_score_cols(x, cols)) return false;
    return (player == "circle") ? (y == 2) : (y == rows - 3);
}

inline bool is_opponent_score_cell(int x, int y, const string& player, int rows, int cols) {
    if (!is_in_score_cols(x, cols)) return false;
    return (player == "circle") ? (y == rows - 3) : (y == 2);
}
static inline bool same_move(const Move& a, const Move& b) {
    return a.action == b.action &&
           a.from == b.from &&
           a.to == b.to &&
           a.pushed_to == b.pushed_to &&
           a.orientation == b.orientation;
}

double StudentAgent::evaluate(std::vector<std::vector<Piece>>& board,
                              PieceMap& my_pieces,
                              PieceMap& opp_pieces)
{
    if (board.empty() || board[0].empty()) return 0.0;

    // --- Weights (tuned for aggressive play) ---
    const struct Weights {
        const double my_done = 50000.0;
        const double opp_done = -30000.0;
        const double attacker_min_dist = -20.0;
        const double attacker_avg_dist = -15.0;
        const double attacker_gradient = 1.5;
        // Congestion penalties: emphasize avoiding own pieces and blocking opponents
        const double adj_friendly_stone = -12.0;
        const double adj_opponent_stone = -8.0;  // Less penalty, can be good for setting up pushes
        const double adj_friendly_river = 4.0;   // Slight bonus, can enable mobility
        const double adj_opponent_river = -4.0;
        // Defensive weights
        const double defensive_posture = 20.0;
        const double threat_response = -80.0;
        const double penetration_multiplier = 15.0;
    } W;

    // --- Game Constants ---
    const int rows = board.size();
    const int cols = board[0].size();
    const int score_col_start = 4;
    const int score_col_end = 7;
    const int my_score_row = (MY_SIDE == "circle") ? 2 : rows - 3;
    const int opp_score_row = (MY_SIDE == "circle") ? rows - 3 : 2;
    const int DEFENSE_THRESHOLD_ROW = rows / 2;
    // --- Metric Initialization ---
    double offensive_score = 0.0;
    double defensive_score = 0.0;
    int attacker_count = 0;
    int my_done = 0, opp_done = 0;
    int min_attacker_dist = 1000;
    double sum_attacker_dist = 0.0;

    // --- STEP 1: Fast Defender Identification (O(N) using partial_sort) ---
    // This is more efficient than a full sort.
    std::vector<std::pair<int, int>> all_my_positions;
    all_my_positions.reserve(my_pieces.size());
    for (const auto& pr : my_pieces) {
        all_my_positions.push_back(pr.first);
    }
    // Define a comparison lambda based on player's side
    auto is_rearmost = [&](const std::pair<int, int>& a, const std::pair<int, int>& b) {
        return (MY_SIDE == "circle") ? (a.second > b.second) : (a.second < b.second);
    };
    size_t num_defenders = std::min((size_t)4, all_my_positions.size());
    if (!all_my_positions.empty()) {
        std::partial_sort(all_my_positions.begin(), all_my_positions.begin() + num_defenders, all_my_positions.end(), is_rearmost);
    }
    std::set<std::pair<int, int>> defender_positions(all_my_positions.begin(), all_my_positions.begin() + num_defenders);


    // --- STEP 2: My Pieces Evaluation (Single Pass) ---
    const std::vector<std::pair<int, int>> ADJ_DIRS = {
        {-1, 0}, {1, 0}, {0, -1}, {0, 1} // Using 4 directions is cheaper than 8
    };

    for (const auto& pr : my_pieces) {
        const auto& pos = pr.first;
        const auto& piece = pr.second;
        const int x = pos.first;
        const int y = pos.second;

        // Check for scored pieces
        if (is_my_score_cell(x, y, MY_SIDE, rows, cols) && piece_is_stone(piece)) {
            my_done++;
        }
        if (defender_positions.count(pos)) {
            // DEFENDER scoring
            if (piece_is_river(piece)) defensive_score += 2.0; // Bonus for being a river
            // Penalty for being too far forward
            bool out_of_position = (MY_SIDE == "circle" && y < DEFENSE_THRESHOLD_ROW) || (MY_SIDE != "circle" && y > DEFENSE_THRESHOLD_ROW);
            if (out_of_position) {
                defensive_score -= 5.0;
            }
        } else {
            // ATTACKER scoring
            attacker_count++;
            int dist = (MY_SIDE == "circle") ? distanceGridCircle[y][x] : distanceGridSquare[y][x];
            min_attacker_dist = std::min(min_attacker_dist, dist);
            sum_attacker_dist += dist;

            // Fast Local Congestion Metric (4-directional)
            for (auto [dx, dy] : ADJ_DIRS) {
                int nx = x + dx, ny = y + dy;
                if (in_bounds(nx, ny, cols, rows) && !board[ny][nx].empty()) {
                    const auto& neighbor_piece = board[ny][nx];
                    // Simplified check: if it's not our piece, it must be the opponent's
                    if (piece_owner(neighbor_piece) == MY_SIDE) {
                        offensive_score += piece_is_stone(neighbor_piece) ? W.adj_friendly_stone : W.adj_friendly_river;
                    } else {
                        offensive_score += piece_is_stone(neighbor_piece) ? W.adj_opponent_stone : W.adj_opponent_river;
                    }
                }
            }

            // Gradient score
            offensive_score += ((MY_SIDE == "circle") ? gradient[y][x] : gradient2[y][x]) * W.attacker_gradient;
        }
    }

    if (attacker_count > 0) {
        offensive_score += min_attacker_dist * W.attacker_min_dist;
        offensive_score += (sum_attacker_dist / attacker_count) * W.attacker_avg_dist;
    }
    defensive_score *= W.defensive_posture;

    // --- STEP 3 & 4: Opponent Threat Evaluation ---
    double total_threat_penalty = 0.0;
    int opp_scored_count = 0;
    for (const auto& pr : opp_pieces) {
        const int opp_x = pr.first.first;
        const int opp_y = pr.first.second;

        if (is_opponent_score_cell(opp_x, opp_y, MY_SIDE, rows, cols)) {
            opp_scored_count++;
        }

        bool is_threat = (MY_SIDE == "circle" && opp_y >= DEFENSE_THRESHOLD_ROW) || (MY_SIDE != "circle" && opp_y <= DEFENSE_THRESHOLD_ROW);
        if (is_threat) {
            if (defender_positions.empty()) {
                total_threat_penalty += 500.0; // Flat penalty if no defenders to respond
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
    if (my_done == 4) my_done = 1000000000;
    if (opp_scored_count == 4) opp_scored_count = 1000000000;
    // --- FINAL SCORE ---
    return (my_done * W.my_done) + (opp_scored_count * W.opp_done) + offensive_score + defensive_score;
}
double fast_move_score(const Move& m,
                       const std::vector<std::vector<Piece>>& board,
                       const std::string& owner,
                       const PieceMap& owner_pieces,
                       const PieceMap& opponent_pieces)
{
    // ----- Cheap weights (attacking-first, but defend crucially) -----
    struct W {
        double progress_to_goal        = 6.0;
        double positional_gradient     = 1.0;
        double push_opponent_bonus     = 18.0;
        double push_opponent_penalty   = -35.0;
        double flip_to_river_defender  = 22.0;
        double flip_to_river_attacker  = 6.0;
        double flip_to_stone_value     = 2.5;
        double rotate_value            = 0.5;
        double local_enemy_adj_bonus   = 3.0;   // only for defenders, applied via explicit checks
        double local_friendly_penalty  = -7.0;
        double score_goal_bonus        = 8000.0; // immediate scoring prioritized
        double push_to_score_bonus     = 4500.0; // pushing that results in immediate score (rare) gets big boost
    } Wt;

    if (board.empty() || board[0].empty()) return 0.0;
    const int rows = (int)board.size();
    const int cols = (int)board[0].size();

    // distance/gradient grids from perspective of `owner`
    const auto& my_dist_grid = (owner == "circle") ? distanceGridCircle : distanceGridSquare;
    const auto& opp_dist_grid = (owner == "circle") ? distanceGridSquare : distanceGridCircle;
    const auto& my_gradient   = (owner == "circle") ? gradient : gradient2;
    const int DEFENSE_ROW = (owner == "circle") ? 6 : 3;

    // small helpers (constant-time)
    auto inb = [&](int x, int y){ return in_bounds(x,y,cols,rows); };
    auto cell_at = [&](int x, int y) -> const Piece& { return board[y][x]; };
    auto is_my_score = [&](int x, int y)->bool { return is_my_score_cell(x,y,owner,rows,cols); };

    // is piece a defender by *starting row* (cheap heuristic)
    auto is_defender_by_start = [&](int sx, int sy)->bool {
        return (owner == "circle") ? (sy >= DEFENSE_ROW) : (sy <= DEFENSE_ROW);
    };

    // explicit neighbor checks (at most 4 checks; no loops)
    auto neighbor_enemy_friendly_delta = [&](int tx, int ty) {
        // returns pair: (enemy_count, friendly_count) around (tx,ty) using 4-neighbors
        int enemies = 0, friendlies = 0;
        // left
        if (inb(tx-1, ty) && !cell_at(tx-1,ty).empty()) {
            if (piece_owner(cell_at(tx-1,ty)) == owner) ++friendlies; else ++enemies;
        }
        // right
        if (inb(tx+1, ty) && !cell_at(tx+1,ty).empty()) {
            if (piece_owner(cell_at(tx+1,ty)) == owner) ++friendlies; else ++enemies;
        }
        // up
        if (inb(tx, ty-1) && !cell_at(tx,ty-1).empty()) {
            if (piece_owner(cell_at(tx,ty-1)) == owner) ++friendlies; else ++enemies;
        }
        // down
        if (inb(tx, ty+1) && !cell_at(tx,ty+1).empty()) {
            if (piece_owner(cell_at(tx,ty+1)) == owner) ++friendlies; else ++enemies;
        }
        return std::make_pair(enemies, friendlies);
    };

    // ----- ACTION HANDLERS (all constant-time) -----
    if (m.action == "move") {
        int sx = m.from[0], sy = m.from[1];
        int tx = m.to[0], ty = m.to[1];

        // base: progress + gradient
        double score = (double)(my_dist_grid[sy][sx] - my_dist_grid[ty][tx]) * Wt.progress_to_goal;
        score += (my_gradient[ty][tx] - my_gradient[sy][sx]) * Wt.positional_gradient;

        // immediate scoring check using board (cheap)
        if (inb(sx,sy) && inb(tx,ty) && !cell_at(sx,sy).empty() && piece_is_stone(cell_at(sx,sy)) && is_my_score(tx,ty)) {
            score += Wt.score_goal_bonus;
            return score;
        }

        // adjacency bonus only if the moving piece is treated as a defender
        if (is_defender_by_start(sx, sy)) {
            auto pr = neighbor_enemy_friendly_delta(tx, ty);
            int enemies = pr.first;
            int friends = pr.second;
            score += enemies * Wt.local_enemy_adj_bonus;
            score += friends * Wt.local_friendly_penalty;
        }

        return score;
    }

    if (m.action == "push") {
        int sx = m.from[0], sy = m.from[1];
        int mx = m.to[0], my = m.to[1];
        int fx = m.pushed_to[0], fy = m.pushed_to[1];

        // pusher progress (cheap table lookups)
        double score = (double)(my_dist_grid[sy][sx] - my_dist_grid[my][mx]) * Wt.progress_to_goal;
        score += (my_gradient[my][mx] - my_gradient[sy][sx]) * Wt.positional_gradient;

        // check pushed piece owner via board (cheap)
        bool pushed_cell_valid = inb(mx,my) && !cell_at(mx,my).empty();
        bool pushed_is_opponent = false;
        if (pushed_cell_valid) pushed_is_opponent = (piece_owner(cell_at(mx,my)) != owner);

        if (pushed_is_opponent) {
            // compute change in opponent distance (O(1) table accesses)
            double before = (double)opp_dist_grid[my][mx];
            double after  = (double)opp_dist_grid[fy][fx];
            double delta = after - before; // positive if they are pushed farther (good)
            score += delta * Wt.progress_to_goal;
            if (delta > 0.5) score += Wt.push_opponent_bonus;
            else if (delta < -0.5) score += Wt.push_opponent_penalty;

            // if the pushed landing spot is opponent's scoring cell (rare), penalize heavily
            if (is_opponent_score_cell(fx, fy, owner, rows, cols)) score += Wt.push_opponent_penalty * 0.8;
        } else {
            // pushing our own piece: give small benefit only if it advances our piece
            double before = (double)my_dist_grid[my][mx];
            double after  = (double)my_dist_grid[fy][fx];
            score += (before - after) * (Wt.progress_to_goal * 0.5);
        }

        // if pushed landing is our scoring cell, large bonus (rare)
        if (inb(fx,fy) && is_my_score(fx,fy)) score += Wt.push_to_score_bonus;

        // adjacency check at pusher landing only if the pusher was a defender (explicit checks)
        if (is_defender_by_start(sx, sy)) {
            auto pr = neighbor_enemy_friendly_delta(mx, my);
            int enemies = pr.first;
            int friends = pr.second;
            score += enemies * (Wt.local_enemy_adj_bonus * 1.2);
            score += friends * (Wt.local_friendly_penalty * 0.6);
        }

        return score;
    }

    if (m.action == "flip") {
        int x = m.from[0], y = m.from[1];
        if (!inb(x,y) || cell_at(x,y).empty()) return 0.0;
        const Piece &p = cell_at(x,y);

        // stone -> river (defensive flips prioritized)
        if (piece_is_stone(p)) {
            bool in_def_band = (owner == "circle") ? (y >= DEFENSE_ROW) : (y <= DEFENSE_ROW);
            return in_def_band ? Wt.flip_to_river_defender : Wt.flip_to_river_attacker;
        } else {
            // river -> stone: small value proportional to gradient
            return my_gradient[y][x] * Wt.flip_to_stone_value;
        }
    }

    if (m.action == "rotate") {
        int x = m.from[0], y = m.from[1];
        double score = Wt.rotate_value;
        // cheap small bonus if rotation is near enemy (explicit checks)
        if (inb(x-1,y) && !cell_at(x-1,y).empty() && piece_owner(cell_at(x-1,y)) != owner) score += 0.3;
        if (inb(x+1,y) && !cell_at(x+1,y).empty() && piece_owner(cell_at(x+1,y)) != owner) score += 0.3;
        return score;
    }

    return 0.0;
}

pair<Move,double> StudentAgent::minimax(vector<vector<map<string, string>>> &board, PieceMap &my_pieces, PieceMap &opp_pieces, int depth, string owner, double alpha, double beta,
 const std::set<uint64_t>& history, int search_depth) {
int rows = (int)board.size();
    if (rows == 0) return {Move(), 0.0};
    int cols = (int)board[0].size();

    // --- ZOBRIST HASHING AND TABLE CHECKS ---
    uint64_t current_hash = this->calculate_zobrist_hash(board, rows, cols);


    // 2. Draw Detection (check against game history)
    if (depth == search_depth - 1) {
        if (history.count(current_hash)) {
            return {Move(), -1e18}; // Return neutral score for a repeated state
        }
    }
    if (depth == 0) {
        return {Move(), this->evaluate(board, my_pieces, opp_pieces)};
    }

    vector<pair<double, Move>> moves;


    PieceMap &owner_pieces = (owner == MY_SIDE) ? my_pieces : opp_pieces;
    PieceMap &opponent_pieces = (owner == MY_SIDE) ? opp_pieces : my_pieces;

    vector<pair<int,int>> starts;
    starts.reserve(owner_pieces.size());
    for (const auto &pr : owner_pieces) starts.push_back(pr.first);

    for (const auto &start : starts) {
        if (owner_pieces.find(start) == owner_pieces.end()) continue;
        int x = start.first, y = start.second;
        const Piece &piece = owner_pieces.at(start);
        string side_type = piece.at("side");

        for (auto [dx,dy] : dirs) {
            int nx = x + dx, ny = y + dy;
            if (!in_bounds(nx, ny, cols, rows)) continue;
            if (is_opponent_score_cell(nx, ny, owner, rows, cols)) continue;

            if (board[ny][nx].empty()) {
                Move cur = {"move", {x,y}, {nx,ny}, {}, ""};

                moves.push_back({fast_move_score(cur, board, owner, owner_pieces, opponent_pieces), cur});
                
                /*board[ny][nx] = piece;
                board[y][x].clear();
                owner_pieces.erase({x,y});
                owner_pieces[{nx,ny}] = piece;

                moves.push_back({evaluate(board, my_pieces, opp_pieces), cur});

                owner_pieces.erase({nx,ny});
                owner_pieces[{x,y}] = piece;
                board[y][x] = piece;
                board[ny][nx].clear();*/
            }
            else {
                const Piece &adj_piece = board[ny][nx];
                if (side_type == "stone") {
                    if (adj_piece.at("side") == "river") {
                        set<pair<int,int>> vis, evaluated_destinations, queued;
                        queue<pair<int,int>> q;
                        q.push({nx,ny});
                        queued.insert({nx,ny});
                        while (!q.empty()) {
                            auto [x1,y1] = q.front(); q.pop();
                            if (vis.count({x1,y1})) continue;
                            vis.insert({x1,y1});
                            auto cell = board[y1][x1];
                            if (cell.empty() || cell.at("side") != "river") continue;
                            string orientation = cell.at("orientation");
                            vector<pair<int,int>> flow_dirs = (orientation == "horizontal") ? vector<pair<int,int>>{{1,0},{-1,0}} : vector<pair<int,int>>{{0,1},{0,-1}};
                            for (auto fd : flow_dirs) {
                                int fdx = fd.first, fdy = fd.second;
                                int cx = x1 + fdx, cy = y1 + fdy;
                                while (in_bounds(cx, cy, cols, rows)) {
                                    // CHANGE: Added check to prevent river flow back through the starting piece's original square.
                                    // This matches the `if nx==sx and ny==sy: continue` logic in the Python implementation.
                                    if (cx == x && cy == y) {
                                        cx += fdx; cy += fdy;
                                        continue;
                                    }
                                    if (is_opponent_score_cell(cx, cy, owner, rows, cols)) break;
                                    const auto &next_cell = board[cy][cx];
                                    if (next_cell.empty()) {
                                        if (evaluated_destinations.insert({cx,cy}).second) {
                                            Move cur = {"move", {x,y}, {cx,cy}, {}, ""};

                                            moves.push_back({fast_move_score(cur, board, owner, owner_pieces, opponent_pieces), cur});
                                            
                                            
                                            /*board[cy][cx] = piece;
                                            board[y][x].clear();
                                            owner_pieces.erase({x,y});
                                            owner_pieces[{cx,cy}] = piece;

                                            moves.push_back({evaluate(board, my_pieces, opp_pieces), cur});

                                            owner_pieces.erase({cx,cy});
                                            owner_pieces[{x,y}] = piece;
                                            board[y][x] = piece;
                                            board[cy][cx].clear();*/

                                        }
                                        cx += fdx; cy += fdy;
                                    } else {
                                        if (next_cell.at("side") == "river") {
                                            if (!vis.count({cx,cy}) && !queued.count({cx,cy})) { q.push({cx,cy}); queued.insert({cx,cy}); }
                                            break;
                                        } else break;
                                    }
                                }
                            }
                        }
                    } else {
                        int nx2 = x + 2*dx, ny2 = y + 2*dy;
                        if (!in_bounds(nx2, ny2, cols, rows) || !board[ny2][nx2].empty() || is_opponent_score_cell(nx, ny, owner, rows, cols)) continue;
                        
                        const Piece &pushed_piece = board[ny][nx];
                        if (pushed_piece.empty()) continue;
                        string pushed_owner = pushed_piece.at("owner");
                        if (is_opponent_score_cell(nx2, ny2, pushed_owner, rows, cols)) continue;

                        Move cur = {"push", {x,y}, {nx,ny}, {nx2,ny2}, ""};
                        moves.push_back({fast_move_score(cur, board, owner, owner_pieces, opponent_pieces), cur});

                        /*board[ny2][nx2] = pushed_piece;
                        board[ny][nx] = piece;
                        board[y][x].clear();

                        PieceMap& pushed_player_pieces = (pushed_owner == owner) ? owner_pieces : opponent_pieces;
                        owner_pieces.erase({x,y});
                        pushed_player_pieces.erase({nx,ny});
                        owner_pieces[{nx,ny}] = piece;
                        pushed_player_pieces[{nx2,ny2}] = pushed_piece;

                        moves.push_back({evaluate(board, my_pieces, opp_pieces), cur});

                        pushed_player_pieces.erase({nx2,ny2});
                        owner_pieces.erase({nx,ny});
                        pushed_player_pieces[{nx,ny}] = pushed_piece;
                        owner_pieces[{x,y}] = piece;
                        
                        board[y][x] = piece;
                        board[ny][nx] = pushed_piece;
                        board[ny2][nx2].clear();*/
                    }
                } else { // our piece is river
                    if (board[ny][nx].at("side") == "river") {
                         set<pair<int,int>> vis, evaluated_destinations, queued;
                        queue<pair<int,int>> q;
                        q.push({nx,ny});
                        queued.insert({nx,ny});
                        while (!q.empty()) {
                            auto [x1,y1] = q.front(); q.pop();
                            if (vis.count({x1,y1})) continue;
                            vis.insert({x1,y1});
                            auto cell = board[y1][x1];
                            if (cell.empty() || cell.at("side") != "river") continue;
                            string orientation = cell.at("orientation");
                            vector<pair<int,int>> flow_dirs = (orientation == "horizontal") ? vector<pair<int,int>>{{1,0},{-1,0}} : vector<pair<int,int>>{{0,1},{0,-1}};
                            for (auto fd : flow_dirs) {
                                int fdx = fd.first, fdy = fd.second;
                                int cx = x1 + fdx, cy = y1 + fdy;
                                while (in_bounds(cx, cy, cols, rows)) {
                                    // CHANGE: Added check to prevent river flow back through the starting piece's original square.
                                    // This matches the `if nx==sx and ny==sy: continue` logic in the Python implementation.
                                    if (cx == x && cy == y) {
                                        cx += fdx; cy += fdy;
                                        continue;
                                    }
                                    if (is_opponent_score_cell(cx, cy, owner, rows, cols)) break;
                                    const auto &next_cell = board[cy][cx];
                                    if (next_cell.empty()) {
                                        if (evaluated_destinations.insert({cx,cy}).second) {
                                            Move cur = {"move", {x,y}, {cx,cy}, {}, ""};

                                            moves.push_back({fast_move_score(cur, board, owner, owner_pieces, opponent_pieces), cur});
                                            
                                            /*board[cy][cx] = piece;
                                            board[y][x].clear();
                                            owner_pieces.erase({x,y});
                                            owner_pieces[{cx,cy}] = piece;

                                            moves.push_back({evaluate(board, my_pieces, opp_pieces), cur});

                                            owner_pieces.erase({cx,cy});
                                            owner_pieces[{x,y}] = piece;
                                            board[y][x] = piece;
                                            board[cy][cx].clear();*/
                                        }
                                        cx += fdx; cy += fdy;
                                    } else {
                                        if (next_cell.at("side") == "river") {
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
                                    // CHANGE: Added check to prevent river flow back through the starting PUSHING river's square.
                                    // This matches the `if nx==sx and ny==sy: continue` logic in the Python implementation.
                                    if (path_x == x && path_y == y) {
                                        path_x += dir.first; path_y += dir.second;
                                        continue;
                                    }
                                    if (is_opponent_score_cell(path_x, path_y, pushed_owner_check, rows, cols)) break;
                                    const auto& cell_on_path = board[path_y][path_x];
                                    if (cell_on_path.empty()) {
                                        landing_spots.insert({path_x, path_y});
                                        path_x += dir.first; path_y += dir.second;
                                    } else if (cell_on_path.at("side") == "river") {
                                        if (visited_rivers.find({path_x, path_y}) == visited_rivers.end()) { q.push({path_x, path_y}); visited_rivers.insert({path_x, path_y}); }
                                        break;
                                    } else break;
                                }
                            }
                        }

                        Piece &pushed_piece = board[ny][nx];
                        string pushed_owner = pushed_piece.at("owner");
                        PieceMap& pushed_player_pieces = (pushed_owner == owner) ? owner_pieces : opponent_pieces;

                        for (const auto& landing_coord : landing_spots) {
                            int final_x = landing_coord.first;
                            int final_y = landing_coord.second;
                            Move cur = {"push", {x, y}, {nx, ny}, {final_x, final_y}, ""};
                        
                            moves.push_back({fast_move_score(cur, board, owner, owner_pieces, opponent_pieces), cur});
                        }
                                                
                    }
                }
            }
        }
        if (side_type == "stone") {
            for (const string &new_orientation : {"horizontal", "vertical"}) {
                Move cur = {"flip", {x,y}, {x,y}, {}, new_orientation};
                
                moves.push_back({fast_move_score(cur, board, owner, owner_pieces, opponent_pieces), cur});

                /*Piece flipped_piece = piece;
                flipped_piece["side"] = "river";
                flipped_piece["orientation"] = new_orientation;
                board[y][x] = flipped_piece;
                owner_pieces[{x,y}] = flipped_piece;


                board[y][x] = piece;
                owner_pieces[{x,y}] = piece;*/

            }
        } else { // river -> stone flip
            Move cur = {"flip", {x,y}, {x,y}, {}, ""};

            moves.push_back({fast_move_score(cur, board, owner, owner_pieces, opponent_pieces), cur});


            /*Piece flipped_piece = piece;
            flipped_piece["side"] = "stone";
            flipped_piece.erase("orientation");
            board[y][x] = flipped_piece;
            owner_pieces[{x,y}] = flipped_piece;

            moves.push_back({evaluate(board, my_pieces, opp_pieces), cur});

            board[y][x] = piece;
            owner_pieces[{x,y}] = piece;*/

        }
        if (side_type == "river") {
            string new_orientation = (piece.at("orientation") == "horizontal") ? "vertical" : "horizontal";
            Move cur = {"rotate", {x,y}, {x,y}, {}, new_orientation};
            
            moves.push_back({fast_move_score(cur, board, owner, owner_pieces, opponent_pieces), cur});

            /*Piece rotated_piece = piece;
            rotated_piece["orientation"] = new_orientation;
            board[y][x] = rotated_piece;
            owner_pieces[{x,y}] = rotated_piece;

            moves.push_back({evaluate(board, my_pieces, opp_pieces), cur});

            board[y][x] = piece;
            owner_pieces[{x,y}] = piece;*/
        }
    }
    //cout << "1" << endl;
    /*if (owner == MY_SIDE) {
        // Correct: Sorts moves from best to worst (descending score) for the MAX player.
        sort(moves.begin(), moves.end(), [](const auto& a, const auto& b) {
            return a.first > b.first;
        });
    } else {
        // Corrected: Sorts moves from worst to best (ascending score) for the MIN player.
        sort(moves.begin(), moves.end(), [](const auto& a, const auto& b) {
            return a.first < b.first;
        });
    }*/
   
    // --- Logging moves to logs.txt with depth ---
    /*
    {
        ofstream logFile("logs.txt", ios::app); // append mode
        logFile << "Depth " << depth << " | Owner: " << owner << " | Moves sorted:\n";
        for (const auto& m : moves) {
            const Move& move = m.second;
            logFile << "  Eval: " << m.first 
                    << " | Action: " << move.action
                    << " | From: (" << move.from[0] << "," << move.from[1] << ")"
                    << " | To: ("   << move.to[0]   << "," << move.to[1]   << ")";
            if (!move.pushed_to.empty()) {
                logFile << " | Pushed_to: (" << move.pushed_to[0] << "," << move.pushed_to[1] << ")";
            }
            logFile << "\n";
        }
        logFile << "------------------------------------\n";
    }
    */

   sort(moves.begin(), moves.end(), [](const auto& a, const auto& b) {
    return a.first > b.first;
    });

    double max_eval = -numeric_limits<double>::infinity();
    double min_eval = numeric_limits<double>::infinity();

    vector<Move> best_moves;
    int limit = moves.size();

    for (int i = 0; i < limit; ++i) {
        const Move &cur = moves[i].second;
        double eval = 0.0;
        if (cur.action == "move") {
            //cout << "3" << endl;
            pair<int, int> from = {cur.from[0], cur.from[1]};
            pair<int, int> to   = {cur.to[0], cur.to[1]};
            Piece piece_to_move = board[from.second][from.first];
            
            board[to.second][to.first] = piece_to_move;
            board[from.second][from.first].clear();
            owner_pieces.erase(from);
            owner_pieces[to] = piece_to_move;

            auto result = minimax(board, my_pieces, opp_pieces, depth - 1, (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth);
            eval = result.second;
            
            owner_pieces.erase(to);
            owner_pieces[from] = piece_to_move;
            board[from.second][from.first] = piece_to_move;
            board[to.second][to.first].clear();

        } 
        else if (cur.action == "push") {
            //cout << "4" << endl;
            pair<int, int> from = {cur.from[0], cur.from[1]};
            pair<int, int> to   = {cur.to[0],   cur.to[1]};
            pair<int, int> pushed_to = {cur.pushed_to[0], cur.pushed_to[1]};

            // Take snapshots of the original pieces before making any changes.
            Piece orig_from = board[from.second][from.first];
            Piece orig_to   = board[to.second][to.first];

            PieceMap& pushed_player_pieces = (orig_to.at("owner") == owner) ? owner_pieces : opponent_pieces;
            
            if (orig_from.at("side") == "stone") {
                // --- Apply Move (Stone Pushing Stone) ---
                // Board
                board[pushed_to.second][pushed_to.first] = orig_to;
                board[to.second][to.first] = orig_from;
                board[from.second][from.first].clear();
                // PieceMaps
                owner_pieces.erase({from.first, from.second});
                pushed_player_pieces.erase({to.first, to.second});
                owner_pieces[{to.first, to.second}] = orig_from;
                pushed_player_pieces[{pushed_to.first, pushed_to.second}] = orig_to;

                // --- Recurse ---
                auto result = minimax(board, my_pieces, opp_pieces, depth - 1, (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth);
                eval = result.second;
                // --- Undo Move (Stone Pushing Stone) ---
                // PieceMaps
                pushed_player_pieces.erase({pushed_to.first, pushed_to.second});
                owner_pieces.erase({to.first, to.second});
                pushed_player_pieces[{to.first, to.second}] = orig_to;
                owner_pieces[{from.first, from.second}] = orig_from;
                // Board
                board[from.second][from.first] = orig_from;
                board[to.second][to.first] = orig_to;
                board[pushed_to.second][pushed_to.first].clear();
            }
            else { // River pushing a stone
                // Create the piece that the river becomes after pushing.
                Piece flipped_piece = orig_from;
                flipped_piece["side"] = "stone";
                flipped_piece.erase("orientation");

                // --- Apply Move (River Pushing Stone) ---
                // Board
                board[pushed_to.second][pushed_to.first] = orig_to;
                board[to.second][to.first] = flipped_piece;
                board[from.second][from.first].clear();
                // PieceMaps
                owner_pieces.erase({from.first, from.second});
                pushed_player_pieces.erase({to.first, to.second});
                owner_pieces[{to.first, to.second}] = flipped_piece;
                pushed_player_pieces[{pushed_to.first, pushed_to.second}] = orig_to;

                // --- Recurse ---
                auto result = minimax(board, my_pieces, opp_pieces, depth - 1, (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth);
                eval = result.second;
                // --- Undo Move (River Pushing Stone) ---
                // PieceMaps
                pushed_player_pieces.erase({pushed_to.first, pushed_to.second});
                owner_pieces.erase({to.first, to.second});
                pushed_player_pieces[{to.first, to.second}] = orig_to;
                owner_pieces[{from.first, from.second}] = orig_from;
                // Board
                board[from.second][from.first] = orig_from;
                board[to.second][to.first] = orig_to;
                board[pushed_to.second][pushed_to.first].clear();
            }
        }        
        else if (cur.action == "flip") {
            pair<int, int> from = {cur.from[0], cur.from[1]};

            Piece original_piece = board[from.second][from.first];
            Piece flipped_piece = original_piece;

            if (original_piece.at("side") == "river") {
                // river -> stone
                flipped_piece["side"] = "stone";
                flipped_piece.erase("orientation"); 
            } else {
                flipped_piece["orientation"] = cur.orientation;
                flipped_piece["side"] = "river";
            }
        
            // Apply
            board[from.second][from.first] = flipped_piece;
            owner_pieces[from] = flipped_piece;
        
            // --- Recurse ---
            auto result = minimax(board, my_pieces, opp_pieces, depth - 1,
                                  (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth);
            eval = result.second;
            // --- Undo Move ---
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

            auto result = minimax(board, my_pieces, opp_pieces, depth - 1, (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth);
            eval = result.second;
            board[from.second][from.first] = original_piece;
            owner_pieces[from] = original_piece;
        }

        if (owner == MY_SIDE) {
            if (eval > max_eval) {
                max_eval = eval;
                best_moves.clear();
                best_moves.push_back(cur);
            }
            else if (std::abs(eval - max_eval) < EPS) { // tie within tolerance
                best_moves.push_back(cur);
            }
            alpha = std::max(alpha, max_eval);
        } else {
            if (eval < min_eval) {
                min_eval = eval;
                best_moves.clear();
                best_moves.push_back(cur);
            }
            else if (std::abs(eval - min_eval) < EPS) { // tie within tolerance
                best_moves.push_back(cur);
            }
            beta = std::min(beta, min_eval);
        }
        
        if (alpha > beta) break;
    }
    Move final_best_move;
    double final_eval = (owner == MY_SIDE) ? max_eval : min_eval;
    
    // Case 2: Only one best move was found, no tie-breaker needed.
    if (best_moves.size() == 1) {
        final_best_move = *best_moves.begin();
    }
    // Case 3: Multiple moves tied for the best score. Use evaluate() to break the tie.
    else {
        double best_tiebreak_score = (owner == MY_SIDE) ? -numeric_limits<double>::infinity() : numeric_limits<double>::infinity();
        double eval = 0.0;
        for (const auto& cur : best_moves) {
            if (cur.action == "move") {
                //cout << "3" << endl;
                pair<int, int> from = {cur.from[0], cur.from[1]};
                pair<int, int> to   = {cur.to[0], cur.to[1]};
                Piece piece_to_move = board[from.second][from.first];
                
                board[to.second][to.first] = piece_to_move;
                board[from.second][from.first].clear();
                owner_pieces.erase(from);
                owner_pieces[to] = piece_to_move;
    
                eval = evaluate(board, my_pieces, opp_pieces);
    
                owner_pieces.erase(to);
                owner_pieces[from] = piece_to_move;
                board[from.second][from.first] = piece_to_move;
                board[to.second][to.first].clear();
    
            } 
            else if (cur.action == "push") {
                //cout << "4" << endl;
                pair<int, int> from = {cur.from[0], cur.from[1]};
                pair<int, int> to   = {cur.to[0],   cur.to[1]};
                pair<int, int> pushed_to = {cur.pushed_to[0], cur.pushed_to[1]};
    
                // Take snapshots of the original pieces before making any changes.
                Piece orig_from = board[from.second][from.first];
                Piece orig_to   = board[to.second][to.first];
    
                PieceMap& pushed_player_pieces = (orig_to.at("owner") == owner) ? owner_pieces : opponent_pieces;
                
                if (orig_from.at("side") == "stone") {
                    // --- Apply Move (Stone Pushing Stone) ---
                    // Board
                    board[pushed_to.second][pushed_to.first] = orig_to;
                    board[to.second][to.first] = orig_from;
                    board[from.second][from.first].clear();
                    // PieceMaps
                    owner_pieces.erase({from.first, from.second});
                    pushed_player_pieces.erase({to.first, to.second});
                    owner_pieces[{to.first, to.second}] = orig_from;
                    pushed_player_pieces[{pushed_to.first, pushed_to.second}] = orig_to;
    
                    // --- Recurse ---
                    eval = evaluate(board, my_pieces, opp_pieces);
                    
                    // --- Undo Move (Stone Pushing Stone) ---
                    // PieceMaps
                    pushed_player_pieces.erase({pushed_to.first, pushed_to.second});
                    owner_pieces.erase({to.first, to.second});
                    pushed_player_pieces[{to.first, to.second}] = orig_to;
                    owner_pieces[{from.first, from.second}] = orig_from;
                    // Board
                    board[from.second][from.first] = orig_from;
                    board[to.second][to.first] = orig_to;
                    board[pushed_to.second][pushed_to.first].clear();
                }
                else { // River pushing a stone
                    // Create the piece that the river becomes after pushing.
                    Piece flipped_piece = orig_from;
                    flipped_piece["side"] = "stone";
                    flipped_piece.erase("orientation");
    
                    // --- Apply Move (River Pushing Stone) ---
                    // Board
                    board[pushed_to.second][pushed_to.first] = orig_to;
                    board[to.second][to.first] = flipped_piece;
                    board[from.second][from.first].clear();
                    // PieceMaps
                    owner_pieces.erase({from.first, from.second});
                    pushed_player_pieces.erase({to.first, to.second});
                    owner_pieces[{to.first, to.second}] = flipped_piece;
                    pushed_player_pieces[{pushed_to.first, pushed_to.second}] = orig_to;
    
                    // --- Recurse ---
                    eval = evaluate(board, my_pieces, opp_pieces);
                    
                    // --- Undo Move (River Pushing Stone) ---
                    // PieceMaps
                    pushed_player_pieces.erase({pushed_to.first, pushed_to.second});
                    owner_pieces.erase({to.first, to.second});
                    pushed_player_pieces[{to.first, to.second}] = orig_to;
                    owner_pieces[{from.first, from.second}] = orig_from;
                    // Board
                    board[from.second][from.first] = orig_from;
                    board[to.second][to.first] = orig_to;
                    board[pushed_to.second][pushed_to.first].clear();
                }
            }        
            else if (cur.action == "flip") {
                pair<int, int> from = {cur.from[0], cur.from[1]};
    
                Piece original_piece = board[from.second][from.first];
                Piece flipped_piece = original_piece;
    
                if (original_piece.at("side") == "river") {
                    // river -> stone
                    flipped_piece["side"] = "stone";
                    flipped_piece.erase("orientation"); 
                } else {
                    flipped_piece["orientation"] = cur.orientation;
                    flipped_piece["side"] = "river";
                }
            
                // Apply
                board[from.second][from.first] = flipped_piece;
                owner_pieces[from] = flipped_piece;
            
                // --- Recurse ---
                eval = evaluate(board, my_pieces, opp_pieces);
            
                // --- Undo Move ---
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
    
                eval = evaluate(board, my_pieces, opp_pieces);
    
                board[from.second][from.first] = original_piece;
                owner_pieces[from] = original_piece;
            }
            if (owner == MY_SIDE) {
                if (eval > best_tiebreak_score) {
                    best_tiebreak_score = eval;
                    final_best_move = cur;
                }
            }
            else {
                if (eval < best_tiebreak_score) {
                    best_tiebreak_score = eval;
                    final_best_move = cur;
                }
            }
    
        }

    }
    
    if (final_eval == -numeric_limits<double>::infinity() || final_eval == numeric_limits<double>::infinity()) {
        final_eval = moves.empty() ? evaluate(board, my_pieces, opp_pieces) : moves[0].first;
    }
    /*
    // --- ADDED: Logging the state before returning ---
    std::ofstream log_file("logs.txt", std::ios::app); // Open in append mode
    if (log_file.is_open()) {
        log_file << "RETURN | Depth: " << depth 
                 << " | Owner: " << owner;
        
        if (!final_best_move.action.empty()) {
            log_file << " | Move: " << final_best_move.action
                     << " from(" << final_best_move.from[0] << "," << final_best_move.from[1] << ")"
                     << " to("   << final_best_move.to[0]   << "," << final_best_move.to[1]   << ")";
            
            if (!final_best_move.pushed_to.empty()) {
                log_file << " pushed(" << final_best_move.pushed_to[0] << "," << final_best_move.pushed_to[1] << ")";
            }
        } else {
            log_file << " | Move: None";
        }

        log_file << " | Eval: " << final_eval << "\n";
    }
    // --- End of logging ---
    */
    return {final_best_move, final_eval};
}