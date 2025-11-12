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
#include <unordered_map>
#include <unordered_set>
#include <array>
#include <chrono> // For logging

// --- Namespaces ---
using namespace std;

// --- Constants ---
const int BRANCHING_FACTOR_LIMIT = 200;
const double EPS = 1e-9;

// --- EPOCH Caching System ---
static thread_local uint64_t EPOCH = 1;
struct EpochDouble { uint64_t epoch; double val; };
static thread_local unordered_map<uint64_t, EpochDouble> cache_lane_gain_circle;
static thread_local unordered_map<uint64_t, EpochDouble> cache_lane_gain_square;
static thread_local unordered_map<uint64_t, EpochDouble> cache_min_opp_goal_dist;

// --- Move Ordering Heuristics ---
enum Tactic : uint8_t { QUIET=0, TACTICAL=1, BIG_PUSH=2, GOAL=3 };
static const int MAX_PLY = 128;
static Move killer1[MAX_PLY], killer2[MAX_PLY];
struct MoveKey {
    uint16_t fx, fy, tx, ty, px, py;
    uint8_t  kind;
    bool operator==(const MoveKey& o) const {
        return fx==o.fx && fy==o.fy && tx==o.tx && ty==o.ty && px==o.px && py==o.py && kind==o.kind;
    }
};
struct MoveKeyHash { size_t operator()(const MoveKey& k) const {
    size_t h = k.kind;
    h = h*1315423911u + (k.fx<<1) ^ (k.fy<<3) ^ (k.tx<<5) ^ (k.ty<<7) ^ (k.px<<9) ^ (k.py<<11);
    return h;
}};
static unordered_map<MoveKey,int,MoveKeyHash> HISTORY;


// --- Helper Functions (Global) ---
bool in_bounds(int x, int y, int cols, int rows) {
    return x >= 0 && x < cols && y >= 0 && y < rows;
}
bool piece_is_river(const Piece &p) {
    return !p.empty() && p.side == 1;
}
bool piece_is_stone(const Piece &p) {
    return !p.empty() && p.side == 0;
}
const std::string piece_owner(const Piece &p) {
    return owner_code_to_str(p.owner);
}
const std::string piece_orientation(const Piece &p) {
    return orientation_code_to_str(p.orientation);
}
bool is_my_score_cell(int x, int y, const string& player, int rows, const vector<int>& score_cols) {
    if (score_cols.empty() || x < score_cols.front() || x > score_cols.back()) return false;
    return (player == "circle") ? (y == 2) : (y == rows - 3);
}
bool is_opponent_score_cell(int x, int y, const string& player, int rows, const vector<int>& score_cols) {
    if (score_cols.empty() || x < score_cols.front() || x > score_cols.back()) return false;
    return (player == "circle") ? (y == rows - 3) : (y == 2);
}


// --- Anonymous Namespace for internal-only helpers ---
namespace {
    static inline uint64_t packXY(int x, int y) {
        return (static_cast<uint64_t>(static_cast<uint32_t>(y)) << 32)
             | static_cast<uint32_t>(x);
    }
    inline int top_score_row() { return 2; }
    inline int bottom_score_row(int rows) { return rows - 3; }
    inline bool is_in_score_cols_anon(int x, const vector<int>& score_cols) {
        if (score_cols.empty()) return false;
        return x >= score_cols.front() && x <= score_cols.back();
    }
    inline bool in_goal_band_for_me(int y, const string& me, int rows) {
        int gy = (me == "circle") ? top_score_row() : bottom_score_row(rows);
        if (me == "circle") return (y >= gy && y <= gy + 2);
        return (y <= gy && y >= gy - 2);
    }
    inline bool is_center_cols(int x, const vector<int>& score_cols){ 
        if (score_cols.size() < 4) return false;
        return x==score_cols[1] || x==score_cols[2]; 
    }
    inline int opp_score_row(const string& who, int rows){
        return (who=="circle") ? bottom_score_row(rows) : top_score_row();
    }
    inline int own_score_row(const string& who, int rows){
        return (who=="circle") ? top_score_row() : bottom_score_row(rows);
    }
    static inline double dv_cell(const vector<vector<int>>& grid, int x, int y) {
        // Replaced static table with live calculation
        return 1.0 / (1.0 + grid[y][x]);
    }

    static double river_lane_gain_from_cell_nocache(
        const Board& board, int rx, int ry, const std::string& owner,
        const std::vector<std::vector<int>>& dist_grid,
        int rows, int cols, const std::vector<int>& score_cols,
        const Piece* override_piece = nullptr, int ox = -1, int oy = -1)
    {
        if (!in_bounds(rx, ry, cols, rows)) return 0.0;

        // helper to get a reference to cell, using override when coordinates match
        auto get_cell_at = [&](int x, int y) -> const Piece& {
            if (override_piece && x == ox && y == oy) return *override_piece;
            return board[y][x];
        };

        const auto& cell0 = get_cell_at(rx, ry);
        if (cell0.empty() || piece_is_stone(cell0)) return 0.0;

        std::queue<std::pair<int,int>> q;
        std::unordered_set<uint64_t> seen;
        q.push({rx,ry}); seen.insert(packXY(rx,ry));
        double acc = 0.0;

        while(!q.empty()){
            auto [cx, cy] = q.front(); q.pop();
            const Piece& cell = get_cell_at(cx, cy);
            if (cell.empty() || piece_is_stone(cell)) continue;
            const std::string ori = piece_orientation(cell);
            for (int branch=0; branch<2; ++branch){
                int dx = (ori=="horizontal") ? (branch==0? 1:-1) : 0;
                int dy = (ori=="horizontal") ? 0 : (branch==0? 1:-1);
                int x = cx + dx, y = cy + dy;
                while (in_bounds(x,y,cols,rows)) {
                    if (is_opponent_score_cell(x,y,owner,rows,score_cols)) break;
                    const auto& nxt = get_cell_at(x,y);
                    if (nxt.empty()) {
                        acc += dv_cell(dist_grid, x, y);
                        if (is_my_score_cell(x,y,owner,rows,score_cols)) acc += 2.0;
                        x += dx; y += dy;
                        continue;
                    }
                    if (piece_is_river(nxt)) {
                        uint64_t k = packXY(x,y);
                        if (!seen.count(k)) { seen.insert(k); q.push({x,y}); }
                        break;
                    }
                    break;
                }
            }
        }
        return acc;
    }

    // It still uses the cache for the normal case (no override). If an override is provided,
    // bypass the cache and call the nocache version directly.
    static double river_lane_gain_from_cell(
        const Board& board, int rx, int ry, const std::string& owner,
        const std::vector<std::vector<int>>& dist_grid,
        int rows, int cols, const std::vector<int>& score_cols,
        const Piece* override_piece = nullptr, int ox = -1, int oy = -1)
    {
        // If an override is requested, bypass cache because cached value depends on board state.
        if (override_piece != nullptr) {
            return river_lane_gain_from_cell_nocache(board, rx, ry, owner, dist_grid, rows, cols, score_cols, override_piece, ox, oy);
        }

        uint64_t key = (packXY(rx,ry) ^ (owner[0]=='c' ? 0x9e3779b97f4a7c15ULL : 0x85ebca6bUL));
        auto& cache = (owner=="circle") ? cache_lane_gain_circle : cache_lane_gain_square;
        auto it = cache.find(key);
        if (it!=cache.end() && it->second.epoch==EPOCH) return it->second.val;

        double v = river_lane_gain_from_cell_nocache(board, rx, ry, owner, dist_grid, rows, cols, score_cols, nullptr, -1, -1);
        cache[key] = {EPOCH, v};
        return v;
    }

    static double river_lane_potential(
        const Board& board, const string& owner,
        const vector<vector<int>>& dist_grid,
        int rows, int cols, const vector<int>& score_cols)
    {
        double total = 0.0;
        for (int y = 0; y < rows; ++y) {
            for (int x = 0; x < cols; ++x) {
                const auto& p = board[y][x];
                if (!p.empty() && piece_owner(p) == owner && piece_is_river(p)) {
                    total += river_lane_gain_from_cell(board, x, y, owner, dist_grid, rows, cols, score_cols);
                }
            }
        }
        return total;
    }

    static int min_reachable_opp_goal_dist_from_nocache(
        const Board& board, int sx, int sy,
        const vector<vector<int>>& oppDistGrid,
        int rows, int cols, const vector<int>& score_cols)
    {
        int best = oppDistGrid[sy][sx];
        const vector<pair<int, int>> DIRS = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (int k=0;k<4;++k) {
            int nx = sx + DIRS[k].first, ny = sy + DIRS[k].second;
            if (!in_bounds(nx,ny,cols,rows)) continue;
            if (board[ny][nx].empty()) {
                int cand = oppDistGrid[ny][nx];
                if (cand < best) best = cand;
            }
        }
        unordered_set<uint64_t> seen_river, queued_river;
        queue<pair<int,int>> q;
        for (int k=0;k<4;++k) {
            int nx = sx + DIRS[k].first, ny = sy + DIRS[k].second;
            if (!in_bounds(nx,ny,cols,rows)) continue;
            const auto& cell = board[ny][nx];
            if (!cell.empty() && piece_is_river(cell)) {
                uint64_t pk = packXY(nx,ny);
                if (!queued_river.count(pk)) { q.push({nx,ny}); queued_river.insert(pk); }
            }
        }
        while (!q.empty()) {
            auto [rx,ry] = q.front(); q.pop();
            uint64_t pk = packXY(rx,ry);
            if (seen_river.count(pk)) continue;
            seen_river.insert(pk);
            const auto& r = board[ry][rx];
            if (r.empty() || !piece_is_river(r)) continue;
            const string ori = piece_orientation(r);
            for (int branch=0; branch<2; ++branch){
                int fdx = (ori=="horizontal") ? (branch==0? 1:-1) : 0;
                int fdy = (ori=="horizontal") ? 0 : (branch==0? 1:-1);
                int cx = rx + fdx, cy = ry + fdy;
                while (in_bounds(cx,cy,cols,rows)) {
                    const auto& c = board[cy][cx];
                    if (c.empty()) {
                        int cand = oppDistGrid[cy][cx];
                        if (cand < best) { best = cand; if (best==0) return 0; }
                        cx += fdx; cy += fdy;
                        continue;
                    }
                    if (piece_is_river(c)) {
                        uint64_t rk = packXY(cx,cy);
                        if (!seen_river.count(rk) && !queued_river.count(rk)) {
                            q.push({cx,cy}); queued_river.insert(rk);
                        }
                    }
                    break;
                }
            }
        }
        return best;
    }

    static int min_reachable_opp_goal_dist_from(
        const Board& board, int sx, int sy,
        const vector<vector<int>>& oppDistGrid,
        int rows, int cols, const vector<int>& score_cols)
    {
        uint64_t key = packXY(sx,sy);
        auto it = cache_min_opp_goal_dist.find(key);
        if (it!=cache_min_opp_goal_dist.end() && it->second.epoch==EPOCH) return (int)it->second.val;
        int v = min_reachable_opp_goal_dist_from_nocache(board,sx,sy,oppDistGrid,rows,cols,score_cols);
        cache_min_opp_goal_dist[key] = {EPOCH, (double)v};
        return v;
    }

    struct BeamStats { int total = 0, near_band_edges = 0, run2plus = 0, border_count = 0; };
    static BeamStats beam_stats_for_owner(const Board& board,
        const string& owner, int rows, int cols, const vector<int>& score_cols)
    {
        BeamStats bs;
        int oppRow = opp_score_row(owner, rows);
        int yStart = (owner=="circle") ? (rows/2+1) : 0;
        int yEnd   = (owner=="circle") ? (rows-1)   : (rows/2-1);
        auto is_border = [&](int x,int y){ return (x==0 || y==0 || x==cols-1 || y==rows-1); };
        int sc_start = score_cols.front(); int sc_end = score_cols.back();
        auto is_side_edge_col = [&](int x){ return (x==sc_start-1 || x==sc_start || x==sc_end || x==sc_end+1); };
        for (int y=0;y<rows;++y){
            for (int x=0;x<cols;++x){
                const auto& p = board[y][x];
                if (p.empty() || piece_owner(p)!=owner) continue;
                if (is_border(x,y)) bs.border_count++;
                if (!piece_is_river(p) || piece_orientation(p)!="horizontal") continue;
                if (y>=yStart && y<=yEnd) bs.total++;
                if ( (y==oppRow-1 || y==oppRow+1) && is_side_edge_col(x) )
                    bs.near_band_edges++;
                if (x+1<cols){
                    const auto& q = board[y][x+1];
                    if (!q.empty() && piece_owner(q)==owner && piece_is_river(q) && piece_orientation(q)=="horizontal")
                        bs.run2plus++;
                }
            }
        }
        return bs;
    }

    static array<int,3> vertical_feeder_obstacles(const Board& board,
        const string& owner, int rows, int cols, const vector<int>& score_cols)
    {
        array<int,3> cnt{0,0,0};
        int targetRow = opp_score_row(owner, rows);
        for (int y=0;y<rows;++y){
            for (int x=0;x<cols;++x){
                const auto& p = board[y][x];
                if (p.empty() || piece_owner(p)!=owner) continue;
                if (!piece_is_river(p) || piece_orientation(p)!="vertical") continue;
                int ob = 0;
                int y0 = min(y, targetRow), y1 = max(y, targetRow);
                for (int yy=y0; yy<=y1; ++yy){
                    if (yy==y) continue;
                    const auto& c = board[yy][x];
                    if (c.empty()) continue;
                    if (piece_is_stone(c)) { ob++; continue; }
                    if (piece_is_river(c) && piece_orientation(c)=="horizontal") { ob++; continue; }
                }
                if (ob>=2) cnt[2]++; else cnt[ob]++;
            }
        }
        return cnt;
    }

    static array<int,9> distance_histogram(const Board& board,
        const string& owner, const vector<vector<int>>& dist_grid,
        int rows, int cols, const vector<int>& score_cols)
    {
        array<int,9> h{}; h.fill(0);
        for (int y=0;y<rows;++y){
            for (int x=0;x<cols;++x){
                const auto& p = board[y][x];
                if (p.empty() || piece_owner(p)!=owner || !piece_is_stone(p)) continue;
                int d = dist_grid[y][x];
                if (d<0) d=0; if (d>8) d=8;
                h[d]++;
            }
        }
        return h;
    }

    static double hypothetical_river_lane_gain_here(const Board& board,
        int x, int y, const std::string& owner, const std::uint8_t& orientation,
        const std::vector<std::vector<int>>& dist_grid,
        int rows, int cols, const std::vector<int>& score_cols)
    {
        if (orientation == 0 || !in_bounds(x,y,cols,rows)) return 0.0;

        // prepare override piece for that single cell
        Piece override_p;
        set_piece_owner(override_p, owner);      
        set_piece_side(override_p, "river");      
        set_piece_orientation(override_p, orientation);

        // call nocache with override pointer (bypasses board copy and caching)
        return river_lane_gain_from_cell_nocache(board, x, y, owner, dist_grid, rows, cols, score_cols, &override_p, x, y);
    }

    static bool opp_horiz_beam_targets_cell(const Board& board,
        int x, int y, const string& owner, int rows, int cols)
    {
        auto is_opp_horiz = [&](int qx, int qy)->bool{
            if (!in_bounds(qx,qy,cols,rows)) return false;
            const auto& p = board[qy][qx];
            if (p.empty() || piece_owner(p)==owner || !piece_is_river(p)) return false;
            return piece_orientation(p)=="horizontal";
        };
        if (is_opp_horiz(x-1,y)) return true;
        if (is_opp_horiz(x+1,y)) return true;
        return false;
    }

    static inline Tactic classify_move(const Move& m, const string& owner, int rows, const vector<int>& score_cols)
    {
        if (m.action == "move") {
            if (is_my_score_cell(m.to[0], m.to[1], owner, rows, score_cols)) return GOAL;
            return QUIET;
        }
        if (m.action == "push") return BIG_PUSH;
        if (m.action == "flip" || m.action == "rotate") return TACTICAL;
        return QUIET;
    }

    static inline bool is_killer(int ply, const Move& m) {
        if (ply < 0 || ply >= MAX_PLY) return false;
        return m == killer1[ply] || m == killer2[ply];
    }

    static inline MoveKey key_of(const Move& m) {
        MoveKey k;
        k.fx = m.from.empty() ? 0 : m.from[0];
        k.fy = m.from.empty() ? 0 : m.from[1];
        k.tx = m.to.empty() ? 0 : m.to[0];
        k.ty = m.to.empty() ? 0 : m.to[1];
        k.px = m.pushed_to.empty() ? 0 : m.pushed_to[0];
        k.py = m.pushed_to.empty() ? 0 : m.pushed_to[1];
        if (m.action == "move") k.kind = 0;
        else if (m.action == "push") k.kind = 1;
        else if (m.action == "flip") k.kind = 2;
        else if (m.action == "rotate") k.kind = 3;
        else k.kind = 4;
        return k;
    }

    static inline bool same_dst(const Move& a, const Move& b) {
        if (a.action != b.action) return false;
        if (a.to != b.to) return false;
        if (a.action == "push") {
            return a.pushed_to == b.pushed_to;
        }
        return true;
    }
    
    struct ScoredMove { double s; Tactic t; Move mv; };

} // end anonymous namespace

// --- End of Helper Functions ---


/**
 * @brief NEW: Generates the dynamic 'gradient' (potential field)
 */
void StudentAgent::generate_gradient_grids(int rows, int cols, const vector<int>& score_cols) {
    // 1. Create the grid for Circle
    this->gradient_circle.assign(rows, vector<double>(cols, 0.0));
    const auto& dist_c = this->distance_grid_circle;
    int sc_start = score_cols.front();
    int sc_end = score_cols.back();
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            int d = dist_c[y][x];
            // This mapping is derived from your friend's 13x12 gradient table
            if (d == 0) this->gradient_circle[y][x] = 15000.0;
            else if (d == 1) this->gradient_circle[y][x] = 4000.0;
            else if (d == 2) this->gradient_circle[y][x] = 2500.0;
            else if (d == 3) this->gradient_circle[y][x] = 1000.0;
            else if (d == 4) this->gradient_circle[y][x] = 700.0;
            // Penalize columns just outside the scoring area
            else if (x == sc_start - 1 || x == sc_end + 1) {
                this->gradient_circle[y][x] = -200.0;
            } else {
                this->gradient_circle[y][x] = 50.0 + 100.0 / (d + 1.0); // General small positive value
            }
        }
    }

    // 2. Create the grid for Square
    this->gradient_square.assign(rows, vector<double>(cols, 0.0));
    const auto& dist_s = this->distance_grid_square;
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            int d = dist_s[y][x];
            if (d == 0) this->gradient_square[y][x] = 15000.0;
            else if (d == 1) this->gradient_square[y][x] = 4000.0;
            else if (d == 2) this->gradient_square[y][x] = 2500.0;
            else if (d == 3) this->gradient_square[y][x] = 1000.0;
            else if (d == 4) this->gradient_square[y][x] = 700.0;
            else if (x == sc_start - 1 || x == sc_end + 1) {
                this->gradient_square[y][x] = -200.0;
            } else {
                this->gradient_square[y][x] = 50.0 + 100.0 / (d + 1.0);
            }
        }
    }
}

/**
 * @brief BFS for generating distance grids dynamically
 */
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

/**
 * @brief Generates and caches the distance grids
 */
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


/**
 * @brief UPDATED 'evaluate' function
 */
double StudentAgent::evaluate(vector<vector<Piece>>& board,
                              PieceMap& my_pieces,
                              PieceMap& opp_pieces,
                              int rows, int cols, const vector<int>& score_cols)
{
    auto start_time = chrono::high_resolution_clock::now(); // For logging

    struct Weights {
        double my_done = 50000.0; double opp_done = -100000.0;
        double attacker_min_dist = -20.0; double attacker_avg_dist = -15.0;
        double attacker_gradient = 2.0; 
        double adj_friendly_stone = -12.0; double adj_opponent_stone = -8.0;
        double adj_friendly_river = 4.0; double adj_opponent_river = -4.0;
        double defensive_posture = 20.0; double threat_response = -80.0;
        double penetration_multiplier = 15.0; double river_corridor = 12.0;
        double lane_hold_bonus = 250.0; int lane_hold_cap = 3;
        double anchor_bonus = 55.0; double centerline_bonus = 50.0;
        double band_holes_penalty = -150.0;
        double opp_path_risk_weight = 2200.0;
        double beam_total_w = 28.0; double beam_near_edges_w = 85.0;
        double beam_run2_w = 55.0; double feed_clear0_w = 26.0;
        double feed_clear1_w = 10.0; double feed_blocked_w = -8.0;
        double bucket1_w = 9.0; double bucket2_w = 8.0;
        double bucket3_w = 6.0; double bucket4_w = 4.0;
        double edge_diff_w = 7.0;
        double opp_doorstep_weight = 30000.0;
        double opp_doorstep_edge_fraction = 0.6;
        
        // NEW: Imminent threat detection
        double opp_threat_dist1_penalty = -15000.0;  // CODE RED: Distance 1
        double opp_threat_dist2_penalty = -5000.0;   // Very high threat
        double opp_threat_dist3_penalty = -1500.0;   // High threat
        double opp_threat_clear_path_multiplier = 2.0;
        
        // NEW: Behind enemy lines penalty
        double behind_enemy_lines_penalty = -4000.0;
        double deep_behind_penalty_multiplier = 1.5;
    } W;

    const auto& my_dist_grid = (MY_SIDE == "circle") ? this->distance_grid_circle : this->distance_grid_square;
    const auto& opp_dist_grid = (MY_SIDE == "circle") ? this->distance_grid_square : this->distance_grid_circle;
    const auto& my_gradient = (MY_SIDE == "circle") ? this->gradient_circle : this->gradient_square;

    const int DEFENSE_THRESHOLD_ROW = rows / 2;
    double offensive_score = 0.0, defensive_score = 0.0;
    int attacker_count = 0, my_done = 0, opp_scored = 0;
    int min_attacker_dist = 1000; double sum_attacker_dist = 0.0;
    vector<pair<int, int>> all_my_positions;
    all_my_positions.reserve(my_pieces.size());
    for (const auto& pr : my_pieces) all_my_positions.push_back(pr.first);
    auto is_rearmost = [&](const auto& a, const auto& b) {
        return (MY_SIDE == "circle") ? (a.second > b.second) : (a.second < b.second);
    };
    size_t num_defenders = min((size_t)4, all_my_positions.size());
    if (!all_my_positions.empty()) {
        partial_sort(all_my_positions.begin(), all_my_positions.begin()+num_defenders, all_my_positions.end(), is_rearmost);
    }
    set<pair<int,int>> defender_positions(all_my_positions.begin(), all_my_positions.begin()+num_defenders);
    const vector<pair<int, int>> ADJ_DIRS = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};

    for (const auto& pr : my_pieces) {
        const auto& pos = pr.first; const auto& piece = pr.second;
        const int x = pos.first, y = pos.second;
        if (is_my_score_cell(x,y,MY_SIDE,rows,score_cols) && piece_is_stone(piece)) my_done++;
        if (defender_positions.count(pos)) {
            if (piece_is_river(piece)) defensive_score += 3.0;
            bool out_of_position = (MY_SIDE == "circle" && y < DEFENSE_THRESHOLD_ROW) || (MY_SIDE != "circle" && y > DEFENSE_THRESHOLD_ROW);
            if (out_of_position) defensive_score -= 6.0;
        } else {
            attacker_count++;
            int dist = my_dist_grid[y][x];
            if (dist < min_attacker_dist) min_attacker_dist = dist;
            sum_attacker_dist += dist;
            for (int k=0;k<4;++k) {
                int nx = x+ADJ_DIRS[k].first, ny = y+ADJ_DIRS[k].second;
                if (in_bounds(nx,ny,cols,rows) && !board[ny][nx].empty()) {
                    const auto& np = board[ny][nx];
                    const bool my = (piece_owner(np) == MY_SIDE);
                    offensive_score += my ? (piece_is_stone(np) ? W.adj_friendly_stone : W.adj_friendly_river)
                                          : (piece_is_stone(np) ? W.adj_opponent_stone : W.adj_opponent_river);
                }
            }
            offensive_score += my_gradient[y][x] * W.attacker_gradient;
        }
    }
    if (attacker_count > 0) {
        offensive_score += min_attacker_dist * W.attacker_min_dist;
        offensive_score += (sum_attacker_dist / max(1, attacker_count)) * W.attacker_avg_dist;
    }
    
    // CONGESTION PENALTY - Penalize pieces at doorstep blocked by our own pieces in scoring area
    double congestion_penalty = 0.0;
    const double STUCK_STONE_PENALTY = -5500.0; // Harsh penalty for blocked stone
    const double STUCK_RIVER_PENALTY = -7500.0; // Even worse for river (can't push it)
    
    // Check attackers at doorstep (distance 1) for self-blocking
    for (const auto& pr : my_pieces) {
        const auto& pos = pr.first;
        const auto& piece = pr.second;
        const int x = pos.first, y = pos.second;
        
        // Skip defenders and pieces already scored
        if (defender_positions.count(pos)) continue;
        if (is_my_score_cell(x, y, MY_SIDE, rows, score_cols)) continue;
        
        int dist = my_dist_grid[y][x];
        
        // Is this piece at the doorstep (1 move away)?
        if (dist == 1) {
            // Check all adjacent cells to find the goal
            const vector<pair<int, int>> ADJ_DIRS = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
            for (auto [dx, dy] : ADJ_DIRS) {
                int gx = x + dx; // Goal cell X
                int gy = y + dy; // Goal cell Y
                
                // Is this adjacent cell a scoring cell (distance 0)?
                if (in_bounds(gx, gy, cols, rows) && my_dist_grid[gy][gx] == 0) {
                    
                    // Check what's blocking the goal cell
                    const Piece& target_cell = board[gy][gx];
                    
                    if (target_cell.empty()) {
                        // Path is clear - no penalty
                        break;
                    } 
                    else if (piece_owner(target_cell) == MY_SIDE) {
                        // SELF-BLOCKING! This is bad
                        if (piece_is_stone(target_cell)) {
                            congestion_penalty += STUCK_STONE_PENALTY;
                        } else {
                            // River blocking is even worse (can't push it)
                            congestion_penalty += STUCK_RIVER_PENALTY;
                        }
                    }
                    // If opponent is there, push mechanics will handle it
                    break; // Only check once per piece
                }
            }
        }
    }
    offensive_score += congestion_penalty; // Add to offensive score (negative penalty)
    
    // Basic blocker count for band defense
    int blockers = 0, center_blockers = 0;
    for (const auto& pr : my_pieces) {
        int x = pr.first.first, y = pr.first.second;
        if (is_in_score_cols_anon(x, score_cols) && in_goal_band_for_me(y, MY_SIDE, rows) && piece_is_stone(pr.second)) {
            blockers++;
            if (is_center_cols(x, score_cols)) center_blockers++;
        }
    }
    blockers = min(blockers, W.lane_hold_cap);
    defensive_score += blockers * W.lane_hold_bonus;
    defensive_score += center_blockers * W.centerline_bonus;
    {
        int gy = own_score_row(MY_SIDE, rows);
        int key_row = (MY_SIDE == "circle") ? gy + 1 : gy - 1;
        int empties = 0;
        for (int x : score_cols) {
            if (in_bounds(x, key_row, cols, rows) && (board[key_row][x].empty() || piece_owner(board[key_row][x]) != MY_SIDE)) empties++;
        }
        if (empties > 1) defensive_score += (empties - 1) * W.band_holes_penalty;
    }
    defensive_score *= W.defensive_posture;
    for (const auto& pr : opp_pieces) {
        int ex = pr.first.first, ey = pr.first.second;
        if (is_opponent_score_cell(ex,ey,MY_SIDE,rows,score_cols)) opp_scored++;
    }
    int WIN_COUNT = score_cols.size();
    if (WIN_COUNT == 0) WIN_COUNT = 4;
    if (my_done >= WIN_COUNT) my_done = 1000000000;
    if (opp_scored >= WIN_COUNT) opp_scored = 1000000000;

    double my_corr = river_lane_potential(board, MY_SIDE, my_dist_grid, rows, cols, score_cols);
    double op_corr = river_lane_potential(board, OPP_SIDE, opp_dist_grid, rows, cols, score_cols);
    double corridor_term = (my_corr - op_corr) * W.river_corridor;
    double opp_path_risk_sum = 0.0;
    for (const auto& pr : opp_pieces) {
        if (!piece_is_stone(pr.second)) continue;
        int sx = pr.first.first, sy = pr.first.second;
        int md = min_reachable_opp_goal_dist_from(board, sx, sy, opp_dist_grid, rows, cols, score_cols);
        opp_path_risk_sum += 1.0 / (1.0 + (double)md);
    }
    double opp_path_penalty = W.opp_path_risk_weight * opp_path_risk_sum;
    auto doorstep_threat = [&](const PieceMap& opp) {
        int oppRow = opp_score_row(MY_SIDE, rows);
        int count_center = 0, count_edge = 0;
        int sc_start = score_cols.front(); int sc_end = score_cols.back();
        for (const auto& pr : opp) {
            if (!piece_is_stone(pr.second)) continue;
            int x = pr.first.first, y = pr.first.second;
            if (abs(y - oppRow) != 1) continue;
            if (x < sc_start - 1 || x > sc_end + 1) continue;
            int bx = x, by = oppRow;
            bool front_ok = false;
            if (in_bounds(bx,by,cols,rows)) {
                const auto& cell = board[by][bx];
                if (cell.empty()) front_ok = true;
                else if (piece_owner(cell) == MY_SIDE && piece_is_stone(cell)) front_ok = true;
            }
            if (!front_ok) continue;
            if (is_in_score_cols_anon(x, score_cols)) count_center++;
            else count_edge++;
        }
        return W.opp_doorstep_weight * (count_center + W.opp_doorstep_edge_fraction * count_edge);
    };
    double opp_doorstep_penalty = doorstep_threat(opp_pieces);

    BeamStats myB = beam_stats_for_owner(board, MY_SIDE, rows, cols, score_cols);
    BeamStats opB = beam_stats_for_owner(board, OPP_SIDE, rows, cols, score_cols);
    double beam_term = (myB.total - opB.total) * W.beam_total_w +
                       (myB.near_band_edges - opB.near_band_edges) * W.beam_near_edges_w +
                       (myB.run2plus - opB.run2plus) * W.beam_run2_w;
    auto myV = vertical_feeder_obstacles(board, MY_SIDE, rows, cols, score_cols);
    auto opV = vertical_feeder_obstacles(board, OPP_SIDE, rows, cols, score_cols);
    double feeder_term = ( (myV[0]-opV[0]) * W.feed_clear0_w ) +
                         ( (myV[1]-opV[1]) * W.feed_clear1_w ) +
                         ( (myV[2]-opV[2]) * W.feed_blocked_w );
    auto myH = distance_histogram(board, MY_SIDE, my_dist_grid, rows, cols, score_cols);
    auto opH = distance_histogram(board, OPP_SIDE, opp_dist_grid, rows, cols, score_cols);
    double stage_term = ( (myH[1]-opH[1]) * W.bucket1_w ) +
                        ( (myH[2]-opH[2]) * W.bucket2_w ) +
                        ( (myH[3]-opH[3]) * W.bucket3_w ) +
                        ( (myH[4]-opH[4]) * W.bucket4_w );
    double edge_term = (opB.border_count - myB.border_count) * W.edge_diff_w;
    
    // --- NEW: Opponent Imminent Threat Penalty ---
    double opponent_threat_penalty = 0.0;
    //const vector<pair<int, int>> ADJ_DIRS = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    
    for (const auto& pr : opp_pieces) {
        const auto& pos = pr.first;
        const auto& piece = pr.second;
        const int x = pos.first, y = pos.second;

        if (!piece_is_stone(piece)) continue;
        if (is_opponent_score_cell(x, y, MY_SIDE, rows, score_cols)) continue;

        int dist = opp_dist_grid[y][x];
        double penalty = 0.0;

        if (dist == 1) {
            penalty = W.opp_threat_dist1_penalty;
        } else if (dist == 2) {
            penalty = W.opp_threat_dist2_penalty;
        } else if (dist == 3) {
            penalty = W.opp_threat_dist3_penalty;
        }

        if (penalty != 0.0) {
            bool path_is_clear = false;
            
            for (auto [dx, dy] : ADJ_DIRS) {
                int gx = x + dx;
                int gy = y + dy;
                
                if (in_bounds(gx, gy, cols, rows) && opp_dist_grid[gy][gx] == 0) {
                    const Piece& target_cell = board[gy][gx];
                    
                    if (target_cell.empty() || piece_owner(target_cell) == MY_SIDE) {
                        path_is_clear = true;
                        break;
                    }
                }
            }

            if (path_is_clear) {
                opponent_threat_penalty += (penalty * W.opp_threat_clear_path_multiplier);
            } else {
                opponent_threat_penalty += penalty;
            }
        }
    }
    
    // --- NEW: Behind Enemy Lines Penalty ---
    double behind_enemy_lines_penalty = 0.0;
    int opp_goal_row = (MY_SIDE == "circle") ? 0 : (rows - 1);
    
    for (const auto& pr : my_pieces) {
        const auto& pos = pr.first;
        const auto& piece = pr.second;
        const int x = pos.first, y = pos.second;
        
        if (!piece_is_stone(piece)) continue;
        
        bool is_behind_enemy_lines = false;
        int depth_behind = 0;
        
        if (MY_SIDE == "circle") {
            if (y < opp_goal_row + 2) {
                is_behind_enemy_lines = true;
                depth_behind = (opp_goal_row + 2) - y;
            }
        } else {
            if (y > opp_goal_row - 2) {
                is_behind_enemy_lines = true;
                depth_behind = y - (opp_goal_row - 2);
            }
        }
        
        if (is_behind_enemy_lines) {
            double penalty = W.behind_enemy_lines_penalty;
            if (depth_behind >= 2) {
                penalty *= W.deep_behind_penalty_multiplier;
            }
            behind_enemy_lines_penalty += penalty;
        }
    }
    
    auto end_time = chrono::high_resolution_clock::now();
    this->time_in_evaluate_ms += (end_time - start_time);
    
    return (my_done * W.my_done) + (opp_scored * W.opp_done) + offensive_score +
           defensive_score + corridor_term + beam_term + feeder_term +
           stage_term + edge_term - opp_path_penalty - opp_doorstep_penalty +
           opponent_threat_penalty + behind_enemy_lines_penalty;
}

/**
 * @brief UPDATED 'fast_move_score'
 */
double StudentAgent::fast_move_score(const Move& m,
                       const Board& board,
                       const string& owner,
                       int rows, int cols, const vector<int>& score_cols)
{
    struct W {
        double progress_to_goal = 6.0; double positional_gradient = 1.0;
        double push_opponent_bonus = 18.0; double push_opponent_penalty = -35.0;
        double flip_to_river_defender = 28.0; double flip_to_river_attacker = 6.0;
        double flip_to_stone_value = 2.5; double rotate_value = 0.5;
        double local_enemy_adj_bonus = 3.0; double local_friendly_penalty = -7.0;
        double score_goal_bonus = 8000.0; double push_to_score_bonus = 4500.0;
        double push_sideways_big = 1000.0; double push_increase_dist = 50.0;
        double guard_fill_bonus = 200.0;
        double river_flip_gain = 8.0; double river_rotate_gain = 6.0;
        double river_move_gain = 3.0; double river_throw_reward_per_row = 200.0;
        double flip_horiz_near_band_edges = 1000.0;
        double rotate_join_bonus = 40.0; double plug_opp_beam_bonus = 55.0;
        double anti_beam_convert_bonus = 900.0;
        
        // NEW: Tactical river creation to clear doorstep blockers
        double tactical_river_clear_blocker_bonus = 6500.0;  // Huge bonus for creating river to clear blocking opponent
        double tactical_river_isolation_bonus = 2000.0;      // Bonus for throwing to isolated position
        double tactical_river_safety_penalty = -8000.0;      // Penalty if river helps opponent reach our goal
        
        // NEW: Scoring-area flip behavior
        double flip_stone_to_river_penalty_in_score = -1500.0;   // Mediocre penalty for converting a scoring stone to river
        double flip_river_to_stone_bonus_in_score = 3000.0;     // Bonus when converting a river back to stone in scoring area
        double flip_river_enables_push_bonus = 2500.0;          // Bonus if conversion enables another friendly piece to enter scoring area
        
        // NEW: Critical threat response bonuses
        double push_critical_threat_bonus = 8000.0;  // Huge bonus for pushing away close threats
        double push_clear_goal_bonus = 3000.0;        // Bonus for clearing our goal area of opponent pieces
        double preemptive_flip_anticipate_threat_bonus = 4500.0; // Bonus for flipping to river when opponent at distance 2
    } Wt;

    const auto& my_dist_grid = (owner == "circle") ? this->distance_grid_circle : this->distance_grid_square;
    const auto& opp_dist_grid = (owner == "circle") ? this->distance_grid_square : this->distance_grid_circle;
    const auto& my_gradient = (owner == "circle") ? this->gradient_circle : this->gradient_square;
    
    const int DEFENSE_ROW = (owner == "circle") ? (rows * 2/3) : (rows * 1/3);
    int sc_start = score_cols.front(); int sc_end = score_cols.back();
    auto is_side_edge_col = [&](int x){ return (x==sc_start-1 || x==sc_start || x==sc_end || x==sc_end+1); };

    auto inb = [&](int x, int y){ return in_bounds(x,y,cols,rows); };
    auto cell_at = [&](int x, int y) -> const Piece& { return board[y][x]; };
    auto is_my_score = [&](int x, int y)->bool { return is_my_score_cell(x,y,owner,rows,score_cols); };
    auto in_my_band = [&](int y)->bool { return in_goal_band_for_me(y, owner, rows); };
    auto neighbor_enemy_friendly_delta = [&](int tx, int ty) {
        int e = 0, f = 0;
        if (inb(tx-1, ty) && !cell_at(tx-1,ty).empty()) { (piece_owner(cell_at(tx-1,ty)) == owner ? ++f : ++e); }
        if (inb(tx+1, ty) && !cell_at(tx+1,ty).empty()) { (piece_owner(cell_at(tx+1,ty)) == owner ? ++f : ++e); }
        if (inb(tx, ty-1) && !cell_at(tx,ty-1).empty()) { (piece_owner(cell_at(tx,ty-1)) == owner ? ++f : ++e); }
        if (inb(tx, ty+1) && !cell_at(tx,ty+1).empty()) { (piece_owner(cell_at(tx,ty+1)) == owner ? ++f : ++e); }
        return make_pair(e, f);
    };
    auto is_defender_by_start = [&](int sx, int sy)->bool {
        return (owner == "circle") ? (sy >= DEFENSE_ROW) : (sy <= DEFENSE_ROW);
    };
    auto opp_has_horiz_run2_near_my_band_at = [&](int cx, int cy) {
        int myRow = own_score_row(owner, rows);
        if (!(cy==myRow || cy==myRow+1 || cy==myRow-1)) return false;
        auto is_opp_horiz_river = [&](int x,int y){
            if (!inb(x,y)) return false;
            const auto& p = board[y][x];
            if (p.empty() || piece_owner(p)==owner || !piece_is_river(p)) return false;
            return piece_orientation(p)=="horizontal";
        };
        return (is_opp_horiz_river(cx-1,cy) || is_opp_horiz_river(cx+1,cy));
    };
    
    // NEW: Helper to check if a position is isolated (few adjacent pieces)
    auto is_isolated_position = [&](int px, int py) -> bool {
        if (!inb(px, py)) return false;
        int neighbor_count = 0;
        if (inb(px-1, py) && !cell_at(px-1, py).empty()) neighbor_count++;
        if (inb(px+1, py) && !cell_at(px+1, py).empty()) neighbor_count++;
        if (inb(px, py-1) && !cell_at(px, py-1).empty()) neighbor_count++;
        if (inb(px, py+1) && !cell_at(px, py+1).empty()) neighbor_count++;
        // Isolated if 0-1 neighbors
        return (neighbor_count <= 1);
    };
    
    // NEW: Check if river orientation helps opponent reach our goal
    auto river_helps_opponent_to_our_goal = [&](int rx, int ry, int orientation) -> bool {
        // orientation: 1=horizontal, 2=vertical
        if (orientation == 0) return false;
        
        int my_goal_row = (owner == "circle") ? (rows - 1) : 0;
        bool is_horizontal = (orientation == 1);
        
        // Check both ends of the river
        vector<pair<int, int>> river_ends;
        if (is_horizontal) {
            river_ends = {{rx - 1, ry}, {rx + 1, ry}};
        } else {
            river_ends = {{rx, ry - 1}, {rx, ry + 1}};
        }
        
        for (auto [ex, ey] : river_ends) {
            if (!inb(ex, ey)) continue;
            
            // Check if opponent piece is adjacent to river end
            const vector<pair<int, int>> adj_dirs = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
            for (auto [dx, dy] : adj_dirs) {
                int ax = ex + dx, ay = ey + dy;
                if (!inb(ax, ay)) continue;
                const Piece& adj = cell_at(ax, ay);
                if (adj.empty()) continue;
                if (piece_owner(adj) != owner) { // Opponent piece
                    // Check if using this river gets them closer to our goal
                    int opp_dist_before = opp_dist_grid[ay][ax];
                    int opp_dist_at_river_end = opp_dist_grid[ey][ex];
                    
                    // If river end is closer to our goal for them, it's dangerous
                    if (opp_dist_at_river_end < opp_dist_before) {
                        return true;
                    }
                }
            }
        }
        return false;
    };

    if (m.action == "move") {
        int sx = m.from[0], sy = m.from[1]; int tx = m.to[0], ty = m.to[1];
        double score = (double)(my_dist_grid[sy][sx] - my_dist_grid[ty][tx]) * Wt.progress_to_goal;
        score += (my_gradient[ty][tx] - my_gradient[sy][sx]) * Wt.positional_gradient;
        if (inb(sx,sy) && inb(tx,ty) && !cell_at(sx,sy).empty() && piece_is_stone(cell_at(sx,sy)) && is_my_score(tx,ty)) {
            score += Wt.score_goal_bonus; return score;
        }
        if (is_in_score_cols_anon(tx, score_cols) && in_my_band(ty)) {
            score += Wt.guard_fill_bonus;
            if (is_center_cols(tx, score_cols)) score += 20.0;
        }
        if (opp_has_horiz_run2_near_my_band_at(tx, ty))
            score += Wt.plug_opp_beam_bonus;
        if (inb(sx,sy) && !cell_at(sx,sy).empty() && piece_is_river(cell_at(sx,sy))) {
            const uint8_t ori = cell_at(sx,sy).orientation;
            if (ori != 0) {
                double before = hypothetical_river_lane_gain_here(board, sx, sy, owner, ori, my_dist_grid, rows, cols, score_cols);
                double after  = hypothetical_river_lane_gain_here(board, tx, ty, owner, ori, my_dist_grid, rows, cols, score_cols);
                score += (after - before) * Wt.river_move_gain;
            }
        }
        if (is_defender_by_start(sx, sy)) {
            auto pr = neighbor_enemy_friendly_delta(tx, ty);
            score += pr.first * Wt.local_enemy_adj_bonus; score += pr.second * Wt.local_friendly_penalty;
        }
        return score;
    }

    if (m.action == "push") {
        int sx = m.from[0], sy = m.from[1]; int mx = m.to[0], my = m.to[1]; int fx = m.pushed_to[0], fy = m.pushed_to[1];
        double score = (double)(my_dist_grid[sy][sx] - my_dist_grid[my][mx]) * Wt.progress_to_goal;
        score += (my_gradient[my][mx] - my_gradient[sy][sx]) * Wt.positional_gradient;
        bool pushed_cell_valid = inb(mx,my) && !cell_at(mx,my).empty();
        bool pushed_is_opponent = false;
        if (pushed_cell_valid) pushed_is_opponent = (piece_owner(cell_at(mx,my)) != owner);
        if (pushed_is_opponent) {
            if (!is_in_score_cols_anon(fx, score_cols)) score += Wt.push_sideways_big;
            double before = (double)opp_dist_grid[my][mx];
            double after  = (double)opp_dist_grid[fy][fx];
            score += (after - before) * Wt.push_increase_dist;
            if (after < before) score += Wt.push_opponent_penalty;
            
            // --- NEW: Critical Threat Response Bonus ---
            if (before <= 3.0 && after > before) {
                score += (Wt.push_critical_threat_bonus / before);
            }
            
            // --- NEW: Clear Goal Area Bonus ---
            int my_goal_row = (owner == "circle") ? (rows - 1) : 0;
            bool was_in_goal_area = false;
            bool now_in_goal_area = false;
            
            if (owner == "circle") {
                was_in_goal_area = (my >= my_goal_row - 2);
                now_in_goal_area = (fy >= my_goal_row - 2);
            } else {
                was_in_goal_area = (my <= my_goal_row + 2);
                now_in_goal_area = (fy <= my_goal_row + 2);
            }
            
            if (was_in_goal_area && !now_in_goal_area) {
                score += Wt.push_clear_goal_bonus;
            }
            // --- End of new logic ---
            
            if (inb(sy,sx) && !board[sy][sx].empty() && piece_is_river(board[sy][sx])) {
                string oppSide = (owner == "circle") ? string("square") : string("circle");
                int target_row = (oppSide == "circle") ? (rows - 1) : 0;
                int closeness = (int)(rows - 1) - abs(fy - target_row);
                if (closeness < 0) closeness = 0;
                score += Wt.river_throw_reward_per_row * (double)closeness;
            }
            if (opp_has_horiz_run2_near_my_band_at(fx, fy))
                score += Wt.plug_opp_beam_bonus * 0.6;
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
        if (!inb(x,y) || board[y][x].empty()) return 0.0;
        const Piece &p = board[y][x];
        if (piece_is_stone(p)) {
            bool in_def_band = (owner == "circle") ? (y >= DEFENSE_ROW) : (y <= DEFENSE_ROW);
            double lane_gain = 0.0;
            if (m.orientation != 0) {
                lane_gain = hypothetical_river_lane_gain_here(board, x, y, owner, m.orientation, my_dist_grid, rows, cols, score_cols);
            }
            double def_boost = (owner=="circle" ? 1.3 : 1.0);
            double val = (in_def_band ? Wt.flip_to_river_defender*def_boost : Wt.flip_to_river_attacker) + lane_gain * Wt.river_flip_gain;
            int oppRow = opp_score_row(owner, rows);
            if (m.orientation==1 && (y==oppRow-1 || y==oppRow+1) && (is_side_edge_col(x)))
                val += Wt.flip_horiz_near_band_edges;
            if (m.orientation==1 && opp_horiz_beam_targets_cell(board, x, y, owner, rows, cols)) {
                val += Wt.anti_beam_convert_bonus;
            }
            // --- NEW: Scoring-area conversion handling ---
            if (m.orientation != 0 && is_my_score(x,y)) {
                // Small penalty for converting a scoring stone into a river
                val += Wt.flip_stone_to_river_penalty_in_score;

                // If a friendly neighbor exists close to goal, reward if conversion likely enables a push into score
                const vector<pair<int,int>> adj_dirs = {{-1,0},{1,0},{0,-1},{0,1}};
                for (auto [dx,dy] : adj_dirs) {
                    int nx = x + dx, ny = y + dy;
                    if (!inb(nx, ny)) continue;
                    const Piece &nb = cell_at(nx, ny);
                    if (nb.empty()) continue;
                    if (piece_owner(nb) == owner && piece_is_stone(nb)) {
                        int friend_dist = my_dist_grid[ny][nx];
                        if (friend_dist <= 3) {
                            val += Wt.flip_river_enables_push_bonus;
                            break;
                        }
                    }
                }
            }
            
            // --- NEW: Tactical River Creation to Clear Doorstep Blockers ---
            if (m.orientation != 0) { // Creating a river
                int my_dist = my_dist_grid[y][x];
                
                // Are we close to scoring? (distance 1-2)
                if (my_dist >= 1 && my_dist <= 2) {
                    // Check if there's an opponent stone blocking our path to goal
                    bool blocking_opponent_found = false;
                    pair<int, int> blocker_pos = {-1, -1};
                    int blocker_final_x = -1, blocker_final_y = -1;
                    
                    // Determine river orientation and landing spots
                    bool is_horizontal = (m.orientation == 1);
                    vector<pair<int, int>> river_ends;
                    if (is_horizontal) {
                        river_ends = {{x - 1, y}, {x + 1, y}};
                    } else {
                        river_ends = {{x, y - 1}, {x, y + 1}};
                    }
                    
                    // Check adjacent cells for opponent blockers
                    const vector<pair<int, int>> adj_check = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
                    for (auto [dx, dy] : adj_check) {
                        int bx = x + dx, by = y + dy;
                        if (!inb(bx, by)) continue;
                        const Piece& adj = cell_at(bx, by);
                        if (adj.empty()) continue;
                        if (piece_owner(adj) != owner && piece_is_stone(adj)) {
                            // This is an opponent stone adjacent to us
                            int opp_to_my_goal = my_dist_grid[by][bx];
                            int my_current_dist = my_dist_grid[y][x];
                            
                            // Check if this opponent is between us and our goal
                            if (opp_to_my_goal <= my_current_dist) {
                                blocking_opponent_found = true;
                                blocker_pos = {bx, by};
                                
                                // Simulate where river would throw this blocker
                                // Check if blocker can use the river
                                for (auto [ex, ey] : river_ends) {
                                    if (!inb(ex, ey)) continue;
                                    // Is the blocker adjacent to this river end?
                                    int dist_to_end = abs(bx - ex) + abs(by - ey);
                                    if (dist_to_end == 1) {
                                        // Blocker can be pushed through this river
                                        // Find where it lands (opposite end)
                                        for (auto [ex2, ey2] : river_ends) {
                                            if (ex2 == ex && ey2 == ey) continue;
                                            blocker_final_x = ex2;
                                            blocker_final_y = ey2;
                                            break;
                                        }
                                        break;
                                    }
                                }
                                break;
                            }
                        }
                    }
                    
                    if (blocking_opponent_found && blocker_final_x != -1) {
                        // We found a blocker and can throw it with this river!
                        double tactical_bonus = Wt.tactical_river_clear_blocker_bonus;
                        
                        // Check if landing position is isolated (extra bonus)
                        if (is_isolated_position(blocker_final_x, blocker_final_y)) {
                            tactical_bonus += Wt.tactical_river_isolation_bonus;
                        }
                        
                        // CRITICAL: Check if this river helps opponent reach OUR goal
                        if (river_helps_opponent_to_our_goal(x, y, m.orientation)) {
                            // This river is dangerous - apply penalty
                            tactical_bonus += Wt.tactical_river_safety_penalty;
                        }
                        
                        val += tactical_bonus;
                    }
                }
            }
            // --- End of tactical river logic ---
            
            // --- NEW: Preemptive River Conversion for Anticipated Threats (Distance 2) ---
            if (m.orientation != 0) { // Creating a river
                int my_dist = my_dist_grid[y][x];
                
                // Check if we're near our goal (distance <= 4) - defensive positioning
                if (my_dist <= 4) {
                    // Look for opponent stones at distance 2 from us that could threaten next turn
                    const vector<pair<int, int>> check_dirs = {{-2, 0}, {2, 0}, {0, -2}, {0, 2},
                                                                {-1, -1}, {-1, 1}, {1, -1}, {1, 1}};
                    
                    bool anticipate_threat = false;
                    int threat_x = -1, threat_y = -1;
                    
                    for (auto [dx, dy] : check_dirs) {
                        int tx = x + dx, ty = y + dy;
                        if (!inb(tx, ty)) continue;
                        const Piece& threat_piece = cell_at(tx, ty);
                        if (threat_piece.empty()) continue;
                        if (piece_owner(threat_piece) != owner && piece_is_stone(threat_piece)) {
                            // Found opponent stone at distance ~2
                            int manhattan_dist = abs(dx) + abs(dy);
                            if (manhattan_dist <= 3) { // Within striking distance
                                // Check if they're approaching our goal
                                int opp_to_our_goal = my_dist_grid[ty][tx];
                                if (opp_to_our_goal <= my_dist + 2) {
                                    anticipate_threat = true;
                                    threat_x = tx;
                                    threat_y = ty;
                                    break;
                                }
                            }
                        }
                    }
                    
                    if (anticipate_threat && threat_x != -1) {
                        // Verify the river would be useful for throwing this threat
                        bool is_horizontal = (m.orientation == 1);
                        vector<pair<int, int>> river_ends;
                        if (is_horizontal) {
                            river_ends = {{x - 1, y}, {x + 1, y}};
                        } else {
                            river_ends = {{x, y - 1}, {x, y + 1}};
                        }
                        
                        // Check if threat could potentially use this river next turn
                        for (auto [ex, ey] : river_ends) {
                            if (!inb(ex, ey)) continue;
                            int dist_threat_to_river = abs(threat_x - ex) + abs(threat_y - ey);
                            if (dist_threat_to_river <= 2) {
                                // River positioned to intercept the threat!
                                val += Wt.preemptive_flip_anticipate_threat_bonus;
                                break;
                            }
                        }
                    }
                }
            }
            // --- End of preemptive flip logic ---
            
            return val;
        } else {
            const uint8_t ori = p.orientation;
            double old_lane = ori == 0 ? 0.0 : hypothetical_river_lane_gain_here(board, x, y, owner, ori, my_dist_grid, rows, cols, score_cols);
            double base = my_gradient[y][x] * Wt.flip_to_stone_value - 0.5 * old_lane;
            // Reward converting a river back to a stone if it lands in our scoring area
            if (m.orientation == 0 && is_my_score(x,y)) base += Wt.flip_river_to_stone_bonus_in_score;
            return base;
        }
    }

    if (m.action == "rotate") {
        int x = m.from[0], y = m.from[1];
        double score = Wt.rotate_value;
        if (!inb(x,y) || board[y][x].empty()) return score;
        const Piece& p = board[y][x];
        if (!piece_is_river(p)) return score;
        const uint8_t old_ori = p.orientation;
        const uint8_t new_ori = m.orientation;
        if (old_ori != 0 && new_ori != 0) {
            double before = hypothetical_river_lane_gain_here(board, x, y, owner, old_ori, my_dist_grid, rows, cols, score_cols);
            double after  = hypothetical_river_lane_gain_here(board, x, y, owner, new_ori, my_dist_grid, rows, cols, score_cols);
            score += (after - before) * Wt.river_rotate_gain;
            if (new_ori==1) {
                auto is_our_horiz = [&](int xx){ if (!inb(xx,y)) return false;
                    const auto& q=board[y][xx]; return !q.empty() && piece_owner(q)==owner
                        && piece_is_river(q) && piece_orientation(q)=="horizontal"; };
                if ( (is_our_horiz(x-1) && is_our_horiz(x+1)) || is_our_horiz(x-1) || is_our_horiz(x+1) )
                    score += Wt.rotate_join_bonus;
            }
            
            // --- NEW: Tactical River Rotation to Clear Doorstep Blockers ---
            int my_dist = my_dist_grid[y][x];
            
            // Are we close to scoring? (distance 1-2)
            if (my_dist >= 1 && my_dist <= 2) {
                // Check if rotating creates a better throw path for opponent blockers
                bool blocking_opponent_found = false;
                int blocker_final_x = -1, blocker_final_y = -1;
                
                // Determine new river orientation and landing spots
                bool is_horizontal = (new_ori == 1);
                vector<pair<int, int>> river_ends;
                if (is_horizontal) {
                    river_ends = {{x - 1, y}, {x + 1, y}};
                } else {
                    river_ends = {{x, y - 1}, {x, y + 1}};
                }
                
                // Check adjacent cells for opponent blockers
                const vector<pair<int, int>> adj_check = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
                for (auto [dx, dy] : adj_check) {
                    int bx = x + dx, by = y + dy;
                    if (!inb(bx, by)) continue;
                    const Piece& adj = cell_at(bx, by);
                    if (adj.empty()) continue;
                    if (piece_owner(adj) != owner && piece_is_stone(adj)) {
                        int opp_to_my_goal = my_dist_grid[by][bx];
                        int my_current_dist = my_dist_grid[y][x];
                        
                        if (opp_to_my_goal <= my_current_dist) {
                            blocking_opponent_found = true;
                            
                            // Check if blocker can use the rotated river
                            for (auto [ex, ey] : river_ends) {
                                if (!inb(ex, ey)) continue;
                                int dist_to_end = abs(bx - ex) + abs(by - ey);
                                if (dist_to_end == 1) {
                                    for (auto [ex2, ey2] : river_ends) {
                                        if (ex2 == ex && ey2 == ey) continue;
                                        blocker_final_x = ex2;
                                        blocker_final_y = ey2;
                                        break;
                                    }
                                    break;
                                }
                            }
                            break;
                        }
                    }
                }
                
                if (blocking_opponent_found && blocker_final_x != -1) {
                    // Rotation enables clearing the blocker!
                    double tactical_bonus = Wt.tactical_river_clear_blocker_bonus * 0.7; // Slightly less than flip
                    
                    if (is_isolated_position(blocker_final_x, blocker_final_y)) {
                        tactical_bonus += Wt.tactical_river_isolation_bonus;
                    }
                    
                    // Check safety
                    if (river_helps_opponent_to_our_goal(x, y, new_ori)) {
                        tactical_bonus += Wt.tactical_river_safety_penalty;
                    }
                    
                    score += tactical_bonus;
                }
            }
            // --- End of tactical rotate logic ---
        }
        if (owner=="circle" && is_in_score_cols_anon(x, score_cols) && in_my_band(y) && new_ori==2)
            score += 2.0;
        return score;
    }
    return 0.0;
}


/**
 * @brief UPDATED 'minimax' function
 */
pair<Move,double> StudentAgent::minimax(
    Board &board, PieceMap &my_pieces, PieceMap &opp_pieces, int depth, 
    string owner, double alpha, double beta,
    const set<uint64_t>& history, int search_depth,
    int rows, int cols, const vector<int>& score_cols) 
{
    if (depth == search_depth) {
        ++EPOCH;
        for(int i=0; i<MAX_PLY; ++i) killer1[i] = killer2[i] = Move{};
        for(auto& entry : HISTORY) entry.second /= 2;
    }
    this->internal_nodes_visited++;
    
    double original_alpha = alpha;
    uint64_t current_hash = this->calculate_zobrist_hash(board, rows, cols);

    auto tt_it = this->transposition_table.find(current_hash);
    if (tt_it != this->transposition_table.end()) {
        TTEntry& entry = tt_it->second;
        if (entry.depth >= depth) {
            if (entry.type == EXACT) return {entry.best_move, entry.score};
            if (entry.type == LOWER_BOUND) alpha = max(alpha, entry.score);
            if (entry.type == UPPER_BOUND) beta = min(beta, entry.score);
            if (alpha >= beta) return {entry.best_move, entry.score};
        }
    }

    if (depth == search_depth - 1 && history.count(current_hash)) {
        return {Move(), -1e18};
    }
    if (depth == 0) {
        this->nodes_visited++;
        return {Move(), this->evaluate(board, my_pieces, opp_pieces, rows, cols, score_cols)};
    }

    PieceMap &owner_pieces = (owner == MY_SIDE) ? my_pieces : opp_pieces;
    PieceMap &opponent_pieces = (owner == MY_SIDE) ? opp_pieces : my_pieces;
    vector<pair<int,int>> starts;
    starts.reserve(owner_pieces.size());
    for (const auto &pr : owner_pieces) starts.push_back(pr.first);
    
    // ---------- TWO-PASS MOVE FILTERING: cheap first, full score second ----------
    vector<ScoredMove> smoves;
    smoves.reserve(256);
    const vector<pair<int,int>> DIRS = {{1,0},{-1,0},{0,1},{0,-1}};

    auto move_gen_start = chrono::high_resolution_clock::now();

    // Cheap move container (first pass)
    struct Cheap { double c; Move mv; Tactic t; };
    vector<Cheap> cheap;
    cheap.reserve(512);

    // cheap scoring helpers (very cheap, avoid board copies / heavy helpers)
    const auto& my_dist_grid_local = (owner == "circle") ? this->distance_grid_circle : this->distance_grid_square;
    const auto& opp_dist_grid_local = (owner == "circle") ? this->distance_grid_square : this->distance_grid_circle;
    const auto& my_gradient_local = (owner == "circle") ? this->gradient_circle : this->gradient_square;

    // very small fast-weight constants (only for cheap ordering)
    const double C_PROGRESS = 6.0;     // match fast_move_score progress weight
    const double C_POS_GRAD = 0.6;     // small positional tie-breaker
    const double C_PUSH_BONUS = 8.0;   // encourage pushes (cheap)
    const double C_GOAL_BIG = 8000.0;  // huge for goal destinations

    // generate moves but only compute a very cheap score
    for (const auto &start : starts) {
        if (owner_pieces.find(start) == owner_pieces.end()) continue;
        int x = start.first, y = start.second;
        const Piece &piece = owner_pieces.at(start);
        bool isStone = piece_is_stone(piece);
        string side_type = isStone ? "stone" : "river";


        // helper lambda to compute cheap move score for a move candidate
        auto cheap_push_move = [&](const Move &mv, Tactic tac) {
            double cheap_score = 0.0;
            // distance delta using precomputed simple grids (cheap)
            if (!mv.from.empty() && !mv.to.empty()) {
                int sx = mv.from[0], sy = mv.from[1], tx = mv.to[0], ty = mv.to[1];
                if (in_bounds(sx, sy, cols, rows) && in_bounds(tx, ty, cols, rows)) {
                    double dd = (double)(my_dist_grid_local[sy][sx] - my_dist_grid_local[ty][tx]);
                    cheap_score += dd * C_PROGRESS;
                    // gradient small tie-break
                    cheap_score += (my_gradient_local[ty][tx] - my_gradient_local[sy][sx]) * C_POS_GRAD;
                }
            }
            // push-specific cheap bonus
            if (mv.action == "push") {
                // reward pushing opponent pieces cheaply
                if (!mv.to.empty() && in_bounds(mv.to[0], mv.to[1], cols, rows)) {
                    const Piece &pushed = board[mv.to[1]][mv.to[0]];
                    if (!pushed.empty() && piece_owner(pushed) != owner) cheap_score += C_PUSH_BONUS;
                }
                // large bonus if final landing is a scoring cell for us (cheap check)
                if (!mv.pushed_to.empty() && is_my_score_cell(mv.pushed_to[0], mv.pushed_to[1], owner, rows, score_cols)) cheap_score += C_GOAL_BIG;
            }
            // big direct goal move
            if (mv.action == "move" && !mv.to.empty() && is_my_score_cell(mv.to[0], mv.to[1], owner, rows, score_cols)) cheap_score += C_GOAL_BIG;
            // flip/rotate tiny constant bias to allow some of them through
            if (mv.action == "flip" || mv.action == "rotate") cheap_score += 1.0;
            cheap.push_back({cheap_score, mv, tac});
        };
        for (auto [dx,dy] : DIRS) {
            int nx = x + dx, ny = y + dy;
            if (!in_bounds(nx, ny, cols, rows)) continue;
            if (is_opponent_score_cell(nx, ny, owner, rows, score_cols)) continue;

            // case: destination empty -> simple move
            if (board[ny][nx].empty()) {
                Move cur = {"move", {x,y}, {nx,ny}, {}, 0};
                cheap_push_move(cur, classify_move(cur, owner, rows, score_cols));
            } else {
                const Piece &adj_piece = board[ny][nx];
                if (side_type == "stone") {
                    if (piece_is_river(adj_piece)) {
                        // enumerate river-chain landing targets (same as before)
                        unordered_set<uint64_t> vis, evaluated_destinations, queued;
                        queue<pair<int,int>> q; q.push({nx,ny}); queued.insert(packXY(nx,ny));
                        while (!q.empty()) {
                            auto [x1,y1] = q.front(); q.pop();
                            uint64_t pk = packXY(x1,y1);
                            if (vis.count(pk)) continue;
                            vis.insert(pk);
                            const auto& cell = board[y1][x1];
                            if (cell.empty() || !piece_is_river(cell)) continue;
                            const string orientation = piece_orientation(cell);
                            for (int b=0;b<2;++b){
                                int fdx = (orientation=="horizontal") ? (b==0?1:-1) : 0;
                                int fdy = (orientation=="horizontal") ? 0 : (b==0?1:-1);
                                int cx = x1 + fdx, cy = y1 + fdy;
                                while (in_bounds(cx, cy, cols, rows)) {
                                    if (cx == x && cy == y) { cx += fdx; cy += fdy; continue; }
                                    if (is_opponent_score_cell(cx, cy, owner, rows, score_cols)) break;
                                    const auto &next_cell = board[cy][cx];
                                    if (next_cell.empty()) {
                                        uint64_t dk = packXY(cx,cy);
                                        if (!evaluated_destinations.count(dk)) {
                                            evaluated_destinations.insert(dk);
                                            Move cur = {"move", {x,y}, {cx,cy}, {}, 0};
                                            cheap_push_move(cur, classify_move(cur, owner, rows, score_cols));
                                        }
                                        cx += fdx; cy += fdy;
                                    } else {
                                        if (piece_is_river(next_cell)) {
                                            uint64_t rk = packXY(cx,cy);
                                            if (!vis.count(rk) && !queued.count(rk)) { q.push({cx,cy}); queued.insert(rk); }
                                            break;
                                        } else break;
                                    }
                                }
                            }
                        }
                    } else {
                        // simple stone push (one cell)
                        int nx2 = x + 2*dx, ny2 = y + 2*dy;
                        if (!in_bounds(nx2, ny2, cols, rows) || !board[ny2][nx2].empty() || is_opponent_score_cell(nx, ny, owner, rows, score_cols)) {
                            // invalid push, skip
                        } else {
                            const Piece &pushed_piece = board[ny][nx];
                            if (!pushed_piece.empty()) {
                                string pushed_owner = piece_owner(pushed_piece);
                                if (!is_opponent_score_cell(nx2, ny2, pushed_owner, rows, score_cols)) {
                                    Move cur = {"push", {x,y}, {nx,ny}, {nx2,ny2}, 0};
                                    cheap_push_move(cur, classify_move(cur, owner, rows, score_cols));
                                }
                            }
                        }
                    }
                } else { // side_type == river
                    if (piece_is_river(board[ny][nx])) {
                        // river moves: chain of rivers possible
                        unordered_set<uint64_t> vis, evaluated_destinations, queued;
                        queue<pair<int,int>> q; q.push({nx,ny}); queued.insert(packXY(nx,ny));
                        while (!q.empty()) {
                            auto [x1,y1] = q.front(); q.pop();
                            uint64_t pk = packXY(x1,y1);
                            if (vis.count(pk)) continue;
                            vis.insert(pk);
                            const auto& cell = board[y1][x1];
                            if (cell.empty() || !piece_is_river(cell)) continue;
                            const string orientation = piece_orientation(cell);
                            for (int b=0;b<2;++b){
                                int fdx = (orientation=="horizontal") ? (b==0?1:-1) : 0, fdy = (orientation=="horizontal") ? 0 : (b==0?1:-1);
                                int cx = x1 + fdx, cy = y1 + fdy;
                                while (in_bounds(cx, cy, cols, rows)) {
                                    if (cx == x && cy == y) { cx += fdx; cy += fdy; continue; }
                                    if (is_opponent_score_cell(cx, cy, owner, rows, score_cols)) break;
                                    const auto &next_cell = board[cy][cx];
                                    if (next_cell.empty()) {
                                        uint64_t dk = packXY(cx,cy);
                                        if (!evaluated_destinations.count(dk)) {
                                            evaluated_destinations.insert(dk);
                                            Move cur = {"move", {x,y}, {cx,cy}, {}, 0};
                                            cheap_push_move(cur, classify_move(cur, owner, rows, score_cols));
                                        }
                                        cx += fdx; cy += fdy;
                                    } else {
                                        if (piece_is_river(next_cell)) {
                                            uint64_t rk = packXY(cx,cy);
                                            if (!vis.count(rk) && !queued.count(rk)) { q.push({cx,cy}); queued.insert(rk); }
                                            break;
                                        } else break;
                                    }
                                }
                            }
                        }
                    } else {
                        // river pushing a stone (throw): enumerate landing spots (same as before)
                        unordered_set<uint64_t> landing_spots, visited_rivers;
                        queue<pair<int, int>> q; q.push({nx, ny}); visited_rivers.insert(packXY(nx, ny));
                        const Piece &pushed_piece_check = board[ny][nx];
                        const string pushed_owner_check = piece_owner(pushed_piece_check);
                        while (!q.empty()) {
                            auto [current_x, current_y] = q.front(); q.pop();
                            const string orientation = (current_x == nx && current_y == ny) ? piece_orientation(piece) : piece_orientation(board[current_y][current_x]);
                            for (int b=0;b<2;++b){
                                int fdx = (orientation=="horizontal") ? (b==0?1:-1) : 0, fdy = (orientation=="horizontal") ? 0 : (b==0?1:-1);
                                int path_x = current_x + fdx, path_y = current_y + fdy;
                                while (in_bounds(path_x, path_y, cols, rows)) {
                                    if (path_x == x && path_y == y) { path_x += fdx; path_y += fdy; continue; }
                                    if (is_opponent_score_cell(path_x, path_y, pushed_owner_check, rows, score_cols)) break;
                                    const auto& cell_on_path = board[path_y][path_x];
                                    if (cell_on_path.empty()) {
                                        landing_spots.insert(packXY(path_x, path_y));
                                        path_x += fdx; path_y += fdy;
                                    } else if (piece_is_river(cell_on_path)) {
                                        uint64_t rk = packXY(path_x,path_y);
                                        if (!visited_rivers.count(rk)) { q.push({path_x, path_y}); visited_rivers.insert(rk); }
                                        break;
                                    } else break;
                                }
                            }
                        }
                        for (auto kpack : landing_spots) {
                            int final_x = (int)(kpack & 0xFFFFFFFFu); int final_y = (int)(kpack >> 32);
                            if (pushed_owner_check != owner) {
                                const auto& pushed_grid = (pushed_owner_check == "circle") ? this->distance_grid_circle : this->distance_grid_square;
                                int beforeD = pushed_grid[ny][nx];
                                int afterD  = pushed_grid[final_y][final_x];
                                if (afterD < beforeD && (beforeD - afterD) >= 2 && is_in_score_cols_anon(final_x, score_cols)) {
                                    continue;
                                }
                            }
                            Move cur = {"push", {x, y}, {nx, ny}, {final_x, final_y}, 0};
                            cheap_push_move(cur, classify_move(cur, owner, rows, score_cols));
                        }
                    }
                }
            }
        }

        // also add flips / rotates (cheap)
        if (isStone) {
            Move curH = {"flip", {x,y}, {x,y}, {}, 1};
            cheap_push_move(curH, classify_move(curH, owner, rows, score_cols));
            Move curV = {"flip", {x,y}, {x,y}, {}, 2};
            cheap_push_move(curV, classify_move(curV, owner, rows, score_cols));
        } else {
            Move cur = {"flip", {x,y}, {x,y}, {}, 0};
            cheap_push_move(cur, classify_move(cur, owner, rows, score_cols));
            uint8_t new_orientation = (piece_orientation(piece) == "horizontal") ? 2 : 1;
            Move rcur = {"rotate", {x,y}, {x,y}, {}, new_orientation};
            cheap_push_move(rcur, classify_move(rcur, owner, rows, score_cols));
        }
    }

    // first-pass selection: keep top M cheap moves
    int M = std::min((int)cheap.size(), 4 * BRANCHING_FACTOR_LIMIT);
    if (M < (int)cheap.size()) {
        // partial select descending by cheap.c
        std::nth_element(cheap.begin(), cheap.begin() + M, cheap.end(), [](const Cheap &A, const Cheap &B){
            return A.c > B.c;
        });

        // ensure we don't drop GOAL or BIG_PUSH moves accidentally: count extras needed
        int extras = 0;
        for (int i = M; i < (int)cheap.size(); ++i) {
            if (cheap[i].t == GOAL || cheap[i].t == BIG_PUSH) ++extras;
        }
        if (extras > 0) {
            int newM = std::min((int)cheap.size(), M + extras);
            std::nth_element(cheap.begin(), cheap.begin() + newM, cheap.end(), [](const Cheap &A, const Cheap &B){
                return A.c > B.c;
            });
            M = newM;
        }
        cheap.resize(M);
    }

    // second pass: compute full (expensive) fast_move_score only for selected moves
    smoves.reserve(cheap.size());
    for (auto &c : cheap) {
        double full_s = this->fast_move_score(c.mv, board, owner, rows, cols, score_cols);
        smoves.push_back({full_s, c.t, c.mv});
    }

    auto move_gen_end = chrono::high_resolution_clock::now();
    this->time_in_movegen_ms += (move_gen_end - move_gen_start);


    // --- MOVE ORDERING ---
    if (tt_it != this->transposition_table.end()) {
        const Move &ttm = tt_it->second.best_move;
        auto pos = find_if(smoves.begin(), smoves.end(),
            [&](const ScoredMove& pr){ return pr.mv == ttm; });
        if (pos != smoves.end()) pos->s += 1e7;
    }

    int plyIndex = search_depth - depth;
    auto cmp = [&](const ScoredMove& A, const ScoredMove& B){
        if (A.s > 9999.0 && B.s < 9999.0) return true;
        if (B.s > 9999.0 && A.s < 9999.0) return false;
        bool Ak = is_killer(plyIndex, A.mv), Bk = is_killer(plyIndex, B.mv);
        if (Ak != Bk) return Ak > Bk;
        if (A.t != B.t) return A.t > B.t;
        int hA = 0, hB = 0;
        auto itA = HISTORY.find(key_of(A.mv)); if (itA != HISTORY.end()) hA = itA->second;
        auto itB = HISTORY.find(key_of(B.mv)); if (itB != HISTORY.end()) hB = itB->second;
        if (hA != hB) return hA > hB;
        return A.s > B.s;
    };
    
    // depth = current node depth, search_depth = starting depth
    int plyFromRoot = search_depth - depth; // 0 = root, 1 = one ply below root, ...
    int K;

    // keep more moves near root, progressively fewer deeper
    if (plyFromRoot <= 0) {
        K = (int)smoves.size();                // root: keep all (or could set a large cap)
    } else if (plyFromRoot == 1) {
        K = std::min((int)smoves.size(), BRANCHING_FACTOR_LIMIT);   // shallow: keep BF_LIMIT
    } else if (plyFromRoot == 2) {
        K = std::min((int)smoves.size(), BRANCHING_FACTOR_LIMIT / 2);
    } else {
        // deeper: aggressively reduce, but keep at least 6 moves
        K = std::min((int)smoves.size(), std::max(6, BRANCHING_FACTOR_LIMIT / 4));
    }

    if (K < (int)smoves.size()) {
        std::nth_element(smoves.begin(), smoves.begin() + K, smoves.end(), cmp);
        smoves.resize(K);
    }

    sort(smoves.begin(), smoves.end(), cmp);

    // --- MINIMAX SEARCH ---
    double max_eval = -numeric_limits<double>::infinity();
    double min_eval =  numeric_limits<double>::infinity();
    vector<Move> best_moves;
    best_moves.reserve(8);

    for (int i = 0; i < (int)smoves.size(); ++i) {
        const Move &cur = smoves[i].mv;
        double eval = 0.0;
        // --- (Apply/Recurse/Undo) ---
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
            PieceMap& pushed_player_pieces = (piece_owner(orig_to) == owner) ? owner_pieces : opponent_pieces;
            if (piece_is_stone(orig_from)) {
                board[pushed_to.second][pushed_to.first] = orig_to; board[to.second][to.first] = orig_from; board[from.second][from.first].clear();
                owner_pieces.erase(from); pushed_player_pieces.erase(to); owner_pieces[to] = orig_from; pushed_player_pieces[pushed_to] = orig_to;
                eval = minimax(board, my_pieces, opp_pieces, depth - 1, (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth, rows, cols, score_cols).second;
                pushed_player_pieces.erase(pushed_to); owner_pieces.erase(to); pushed_player_pieces[to] = orig_to; owner_pieces[from] = orig_from;
                board[from.second][from.first] = orig_from; board[to.second][to.first] = orig_to; board[pushed_to.second][pushed_to.first].clear();
            } else {
                Piece flipped_piece = orig_from; flipped_piece.side = 0; flipped_piece.orientation = 0;
                board[pushed_to.second][pushed_to.first] = orig_to; board[to.second][to.first] = flipped_piece; board[from.second][from.first].clear();
                owner_pieces.erase(from); pushed_player_pieces.erase(to); owner_pieces[to] = flipped_piece; pushed_player_pieces[pushed_to] = orig_to;
                eval = minimax(board, my_pieces, opp_pieces, depth - 1, (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth, rows, cols, score_cols).second;
                pushed_player_pieces.erase(pushed_to); owner_pieces.erase(to); pushed_player_pieces[to] = orig_to; owner_pieces[from] = orig_from;
                board[from.second][from.first] = orig_from; board[to.second][to.first] = orig_to; board[pushed_to.second][pushed_to.first].clear();
            }
        }        
        else if (cur.action == "flip") {
            pair<int, int> from = {cur.from[0], cur.from[1]}; Piece o = board[from.second][from.first]; Piece f = o;
            if (piece_is_river(o)) { f.side = 0; f.orientation = 0; }
            else { f.orientation = cur.orientation; f.side = 1; }
            board[from.second][from.first] = f; owner_pieces[from] = f;
            eval = minimax(board, my_pieces, opp_pieces, depth - 1, (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth, rows, cols, score_cols).second;
            board[from.second][from.first] = o; owner_pieces[from] = o;
        }
        else if (cur.action == "rotate") {
            pair<int, int> from = {cur.from[0], cur.from[1]}; Piece o = board[from.second][from.first]; Piece r = o;
            r.orientation = cur.orientation; board[from.second][from.first] = r; owner_pieces[from] = r;
            eval = minimax(board, my_pieces, opp_pieces, depth - 1, (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth, rows, cols, score_cols).second;
            board[from.second][from.first] = o; owner_pieces[from] = o;
        }

        if (depth == search_depth) { // Log root moves
            root_move_logs.push_back({cur, eval});
        }

        if (owner == MY_SIDE) {
            if (eval > max_eval) { max_eval = eval; best_moves.clear(); best_moves.push_back(cur); }
            else if (abs(eval - max_eval) < EPS) best_moves.push_back(cur);
            if (eval > alpha) { alpha = eval; this->alpha_updates++; }
        } else {
            if (eval < min_eval) { min_eval = eval; best_moves.clear(); best_moves.push_back(cur); }
            else if (abs(eval - min_eval) < EPS) best_moves.push_back(cur);
            //if (eval < beta) { beta = eval; this->alpha_updates++; } // (friend's code had alpha_updates here, seems like a bug, but I'll keep it)
        }
        if (alpha >= beta) {
            this->beta_cutoffs++;
            if (!same_dst(cur, killer1[plyIndex])) { killer2[plyIndex] = killer1[plyIndex]; killer1[plyIndex] = cur; }
            HISTORY[key_of(cur)] += depth * depth;
            break;
        }
    }

    Move final_best_move;
    double final_eval = (owner == MY_SIDE) ? max_eval : min_eval;

    // --- NEW: Tie-breaking logic from friend's code ---
    if (best_moves.size() == 1) {
        final_best_move = *best_moves.begin();
    } else if (!best_moves.empty()) {
        double best_tiebreak_score = (owner == MY_SIDE) ? -numeric_limits<double>::infinity() : numeric_limits<double>::infinity();
        for (const auto& cur : best_moves) {
            double eval = 0.0;
            if (cur.action == "move") {
                pair<int, int> from = {cur.from[0], cur.from[1]}; pair<int, int> to = {cur.to[0], cur.to[1]};
                Piece p = board[from.second][from.first]; board[to.second][to.first] = p; board[from.second][from.first].clear();
                owner_pieces.erase(from); owner_pieces[to] = p;
                eval = evaluate(board, my_pieces, opp_pieces, rows, cols, score_cols);
                owner_pieces.erase(to); owner_pieces[from] = p; board[from.second][from.first] = p; board[to.second][to.first].clear();
            } else if (cur.action == "push") {
                pair<int, int> from = {cur.from[0], cur.from[1]}; pair<int, int> to = {cur.to[0], cur.to[1]}; pair<int, int> pushed_to = {cur.pushed_to[0], cur.pushed_to[1]};
                Piece orig_from = board[from.second][from.first]; Piece orig_to = board[to.second][to.first];
                PieceMap& pushed_player_pieces = (piece_owner(orig_to) == owner) ? owner_pieces : opponent_pieces;
                if (piece_is_stone(orig_from)) {
                    board[pushed_to.second][pushed_to.first] = orig_to; board[to.second][to.first] = orig_from; board[from.second][from.first].clear();
                    owner_pieces.erase(from); pushed_player_pieces.erase(to); owner_pieces[to] = orig_from; pushed_player_pieces[pushed_to] = orig_to;
                    eval = evaluate(board, my_pieces, opp_pieces, rows, cols, score_cols);
                    pushed_player_pieces.erase(pushed_to); owner_pieces.erase(to); pushed_player_pieces[to] = orig_to; owner_pieces[from] = orig_from;
                    board[from.second][from.first] = orig_from; board[to.second][to.first] = orig_to; board[pushed_to.second][pushed_to.first].clear();
                } else {
                    Piece flipped_piece = orig_from; flipped_piece.side = 0; flipped_piece.orientation = 0;
                    board[pushed_to.second][pushed_to.first] = orig_to; board[to.second][to.first] = flipped_piece; board[from.second][from.first].clear();
                    owner_pieces.erase(from); pushed_player_pieces.erase(to); owner_pieces[to] = flipped_piece; pushed_player_pieces[pushed_to] = orig_to;
                    eval = evaluate(board, my_pieces, opp_pieces, rows, cols, score_cols);
                    pushed_player_pieces.erase(pushed_to); owner_pieces.erase(to); pushed_player_pieces[to] = orig_to; owner_pieces[from] = orig_from;
                    board[from.second][from.first] = orig_from; board[to.second][to.first] = orig_to; board[pushed_to.second][pushed_to.first].clear();
                }
            } else if (cur.action == "flip") {
                pair<int, int> from = {cur.from[0], cur.from[1]}; Piece o = board[from.second][from.first]; Piece f = o;
                if (piece_is_river(o)) { f.side = 0; f.orientation = 0; }
                else { f.orientation = cur.orientation; f.side = 1; }
                board[from.second][from.first] = f; owner_pieces[from] = f;
                eval = evaluate(board, my_pieces, opp_pieces, rows, cols, score_cols);
                board[from.second][from.first] = o; owner_pieces[from] = o;
            } else if (cur.action == "rotate") {
                pair<int, int> from = {cur.from[0], cur.from[1]}; Piece o = board[from.second][from.first]; Piece r = o;
                r.orientation = cur.orientation; board[from.second][from.first] = r; owner_pieces[from] = r;
                eval = evaluate(board, my_pieces, opp_pieces, rows, cols, score_cols);
                board[from.second][from.first] = o; owner_pieces[from] = o;
            }
            if (owner == MY_SIDE) {
                if (eval > best_tiebreak_score) { best_tiebreak_score = eval; final_best_move = cur; }
            } else {
                if (eval < best_tiebreak_score) { best_tiebreak_score = eval; final_best_move = cur; }
            }
        }
    } else {
        if (!isfinite(final_eval)) {
             final_eval = evaluate(board, my_pieces, opp_pieces, rows, cols, score_cols);
        }
        if (best_moves.empty() && !smoves.empty()) {
            final_best_move = smoves[0].mv;
        }
    }
    // --- END of Tie-breaking ---

    TTEntry entry;
    entry.score = final_eval;
    entry.depth = depth;
    entry.best_move = final_best_move;
    if (final_eval <= original_alpha) entry.type = UPPER_BOUND;
    else if (final_eval >= beta) entry.type = LOWER_BOUND;
    else entry.type = EXACT;
    this->transposition_table[current_hash] = entry;

    return {final_best_move, final_eval};
}