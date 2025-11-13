// minimax.cpp — tuned with borrowed strengths + bugfixes + doorstep & anti-beam
// - Adds horizontal beam pressure, vertical-feeder clearance,
//   distance-bucket staging, edge pressure, and a relaxed throw filter.
// - Fixes: missing hypothetical_river_lane_gain_here, typos, and brace mismatches.
// - NEW: opp doorstep penalty (1-move-to-band) & anti-beam flip (stone→horizontal river).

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
#include <chrono> // <<< Required for timers
#include <algorithm>
#include <limits>
#include <cmath>
#include <unordered_map>
#include <cstdint>
#include <unordered_set>
#include <functional>
#include <array>

using namespace std;

const int BRANCHING_FACTOR_LIMIT = 500;
const double EPS = 1e-9;
using Piece = map<string, string>;
using PieceMap = map<pair<int, int>, Piece>;

static inline uint64_t packXY(int x, int y) {
    return (static_cast<uint64_t>(static_cast<uint32_t>(y)) << 32)
         | static_cast<uint32_t>(x);
}

static inline bool in_bounds(int x, int y, int cols, int rows) {
    return x >= 0 && x < cols && y >= 0 && y < rows;
}

vector<pair<int,int>> dirs = {{1,0},{-1,0},{0,1},{0,-1}};
vector<vector<double>> gradient={
    {100,110,120,1300,1400,1500,1500,1400,1300,120,110,100},
    {100,140,1000,2500,10000,10000,10000,10000,2500,1000,140,100},
    {0,120,1000,15000,15000,15000,15000,15000,15000,1000,120,0},
    {-200,80,1000,2500,10000,10000,10000,10000,2500,1000,80,-200},
    {-200,70,700,1000,100,100,100,100,1000,700,70,-200},
    {-200,60,60,70,60,60,60,60,70,60,60,-200},
    {50,50,50,50,40,40,40,40,50,50,50,50},
    {40,40,40,40,30,30,30,30,40,40,40,40},
    {30,30,30,20,20,20,20,20,20,30,30,30},
    {20,20,20,10,10,10,10,10,10,20,20,20},
    {0,0,0,0,0,0,0,0,0,0,0,0},
    {0,0,0,0,0,0,0,0,0,0,0,0},
    {0,0,0,0,0,0,0,0,0,0,0,0}
};

// Distance grid for Circle (goal y=2)
const std::vector<std::vector<int>> distanceGridCircle = {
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

// Flip for Square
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

inline bool is_in_score_cols(int x, int /*cols*/) {
    const int SCORE_COL_START = 4;
    const int SCORE_COL_END = 7;
    return x >= SCORE_COL_START && x <= SCORE_COL_END;
}

inline bool piece_is_river(const Piece &p) {
    auto it = p.find("side");
    return it != p.end() && it->second == "river";
}
inline bool piece_is_stone(const Piece &p) {
    auto it = p.find("side");
    return it != p.end() && it->second == "stone";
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

/* ===== Helpers specific to goal-band ===== */

inline bool in_goal_band_for_me(int y, const string& me, int rows) {
    int gy = (me == "circle") ? 2 : rows - 3;
    if (me == "circle") return (y >= gy && y <= gy + 2);
    return (y <= gy && y >= gy - 2);
}
inline bool would_be_side_lane(int x, int cols) {
    return !is_in_score_cols(x, cols); // outside 4..7
}
inline bool is_center_cols(int x){ return x==5 || x==6; }

/* ========= Quick score row helpers ========= */
inline int own_score_row(const string& who, int rows){
    return (who=="circle") ? 2 : (rows-3);
}
inline int opp_score_row(const string& who, int rows){
    return (who=="circle") ? (rows-3) : 2;
}

/* ========= Fast 1/(1+d) lookups ========= */

static double DV_CIRCLE[13][12];
static double DV_SQUARE[13][12];
static bool DV_READY = ([](){
    for (int y=0;y<13;++y) for (int x=0;x<12;++x){
        DV_CIRCLE[y][x] = 1.0 / (1.0 + distanceGridCircle[y][x]);
        DV_SQUARE[y][x] = 1.0 / (1.0 + distanceGridSquare[y][x]);
    }
    return true;
})();

static inline double dv_cell(const std::vector<std::vector<int>>& grid, int x, int y) {
    if (&grid == &distanceGridCircle) return DV_CIRCLE[y][x];
    return DV_SQUARE[y][x];
}

/* ========= Position-scoped caches (epoch) ========= */

// MINIMAL FIX: per-node epoch via RAII guard (replaces global ++EPOCH)
static thread_local uint64_t EPOCH = 0;
static thread_local uint64_t EPOCH_GEN = 0;
struct EpochGuard {
    uint64_t saved;
    EpochGuard() : saved(EPOCH) { EPOCH = ++EPOCH_GEN; }
    ~EpochGuard() { EPOCH = saved; }
};

struct EpochDouble { uint64_t epoch; double val; };
static thread_local unordered_map<uint64_t, EpochDouble> cache_lane_gain_circle;
static thread_local unordered_map<uint64_t, EpochDouble> cache_lane_gain_square;
static thread_local unordered_map<uint64_t, EpochDouble> cache_min_opp_goal_dist;

/* ========= River-corridor helpers ========= */

static double river_lane_gain_from_cell_nocache(
    const std::vector<std::vector<Piece>>& board,
    int rx, int ry, const std::string& owner,
    const std::vector<std::vector<int>>& dist_grid,
    int rows, int cols)
{
    if (!in_bounds(rx, ry, cols, rows)) return 0.0;
    const auto& cell0 = board[ry][rx];
    if (cell0.empty()) return 0.0;
    if (piece_is_stone(cell0)) return 0.0;

    std::queue<std::pair<int,int>> q;
    std::unordered_set<uint64_t> seen;
    q.push({rx,ry});
    seen.insert(packXY(rx,ry));

    double acc = 0.0;

    while(!q.empty()){
        auto [cx, cy] = q.front(); q.pop();
        const Piece& cell = board[cy][cx];
        if (cell.empty() || piece_is_stone(cell)) continue;

        const std::string ori = piece_orientation(cell);
        for (int branch=0; branch<2; ++branch){
            int dx = (ori=="horizontal") ? (branch==0? 1:-1) : 0;
            int dy = (ori=="horizontal") ? 0 : (branch==0? 1:-1);
            int x = cx + dx, y = cy + dy;
            while (in_bounds(x,y,cols,rows)) {
                if (is_opponent_score_cell(x,y,owner,rows,cols)) break;
                const auto& nxt = board[y][x];

                if (nxt.empty()) {
                    acc += dv_cell(dist_grid, x, y);
                    if (is_my_score_cell(x,y,owner,rows,cols)) acc += 2.0;
                    x += dx; y += dy;
                    continue;
                }
                auto itSide = nxt.find("side");
                if (itSide!=nxt.end() && itSide->second == "river") {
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

static double river_lane_gain_from_cell(
    const std::vector<std::vector<Piece>>& board,
    int rx, int ry, const std::string& owner,
    const std::vector<std::vector<int>>& dist_grid,
    int rows, int cols)
{
    uint64_t key = (packXY(rx,ry) ^ (owner[0]=='c' ? 0x9e3779b97f4a7c15ULL : 0x85ebca6b97f4a7c1ULL));
    auto& cache = (owner=="circle") ? cache_lane_gain_circle : cache_lane_gain_square;
    auto it = cache.find(key);
    if (it!=cache.end() && it->second.epoch==EPOCH) return it->second.val;

    double v = river_lane_gain_from_cell_nocache(board, rx, ry, owner, dist_grid, rows, cols);
    cache[key] = {EPOCH, v};
    return v;
}

static double river_lane_potential(
    const std::vector<std::vector<Piece>>& board,
    const std::string& owner, int rows, int cols)
{
    const auto& grid = (owner == "circle") ? distanceGridCircle : distanceGridSquare;
    double total = 0.0;

    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            const auto& p = board[y][x];
            if (!p.empty() && piece_owner(p) == owner && piece_is_river(p)) {
                total += river_lane_gain_from_cell(board, x, y, owner, grid, rows, cols);
            }
        }
    }
    return total;
}

/* ========= NEW: Opponent path-to-his-goal (direct or via rivers) risk ========= */

static int min_reachable_opp_goal_dist_from_nocache(
    const std::vector<std::vector<Piece>>& board,
    int sx, int sy,
    const std::vector<std::vector<int>>& oppDistGrid,
    int rows, int cols)
{
    int best = oppDistGrid[sy][sx];

    for (int k=0;k<4;++k) {
        int nx = sx + dirs[k].first, ny = sy + dirs[k].second;
        if (!in_bounds(nx,ny,cols,rows)) continue;
        if (board[ny][nx].empty()) {
            int cand = oppDistGrid[ny][nx];
            if (cand < best) best = cand;
        }
    }

    std::unordered_set<uint64_t> seen_river, queued_river;
    std::queue<pair<int,int>> q;

    for (int k=0;k<4;++k) {
        int nx = sx + dirs[k].first, ny = sy + dirs[k].second;
        if (!in_bounds(nx,ny,cols,rows)) continue;
        const auto& cell = board[ny][nx];
        if (!cell.empty()) {
            auto itSide = cell.find("side");
            if (itSide!=cell.end() && itSide->second == "river") {
                uint64_t pk = packXY(nx,ny);
                if (!queued_river.count(pk)) { q.push({nx,ny}); queued_river.insert(pk); }
            }
        }
    }

    while (!q.empty()) {
        auto [rx,ry] = q.front(); q.pop();
        uint64_t pk = packXY(rx,ry);
        if (seen_river.count(pk)) continue;
        seen_river.insert(pk);

        const auto& r = board[ry][rx];
        if (r.empty()) continue;
        auto itSide = r.find("side");
        if (itSide==r.end() || itSide->second != "river") continue;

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
                auto itS = c.find("side");
                if (itS!=c.end() && itS->second=="river") {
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
    const std::vector<std::vector<Piece>>& board,
    int sx, int sy,
    const std::vector<std::vector<int>>& oppDistGrid,
    int rows, int cols)
{
    uint64_t key = packXY(sx,sy);
    auto it = cache_min_opp_goal_dist.find(key);
    if (it!=cache_min_opp_goal_dist.end() && it->second.epoch==EPOCH) return (int)it->second.val;
    int v = min_reachable_opp_goal_dist_from_nocache(board,sx,sy,oppDistGrid,rows,cols);
    cache_min_opp_goal_dist[key] = {EPOCH, (double)v};
    return v;
}

/* ========= Borrowed/Added Feature Extractors ========= */

struct BeamStats {
    int total = 0;
    int near_band_edges = 0;
    int run2plus = 0;
    int border_count = 0;
};

static BeamStats beam_stats_for_owner(const vector<vector<Piece>>& board,
                                      const string& owner, int rows, int cols)
{
    BeamStats bs;
    int oppRow = opp_score_row(owner, rows);

    int yStart = (owner=="circle") ? (rows/2) : 0;
    int yEnd   = (owner=="circle") ? (rows-1)   : (rows/2-1);

    auto is_border = [&](int x,int y){ return (x==0 || y==0 || x==cols-1 || y==rows-1); };
    auto is_side_edge_col = [&](int x){ return (x==3 || x==4 || x==7 || x==8); };

    for (int y=0;y<rows;++y){
        for (int x=0;x<cols;++x){
            const auto& p = board[y][x];
            if (p.empty()) continue;
            if (piece_owner(p)!=owner) continue;

            if (is_border(x,y)) bs.border_count++;

            if (!piece_is_river(p)) continue;
            if (piece_orientation(p)!="horizontal") continue;

            if (y>=yStart && y<=yEnd) bs.total++;

            if ( (y==oppRow-1 || y==oppRow+1) && is_side_edge_col(x) )
                bs.near_band_edges++;

            if (x+1<cols){
                const auto& q = board[y][x+1];
                if (!q.empty() && piece_owner(q)==owner && piece_is_river(q)
                    && piece_orientation(q)=="horizontal")
                    bs.run2plus++;
            }
        }
    }
    return bs;
}

static array<int,3> vertical_feeder_obstacles(const vector<vector<Piece>>& board,
                                              const string& owner, int rows, int cols)
{
    array<int,3> cnt{0,0,0};
    int targetRow = opp_score_row(owner, rows);

    for (int y=0;y<rows;++y){
        for (int x=0;x<cols;++x){
            const auto& p = board[y][x];
            if (p.empty()) continue;
            if (piece_owner(p)!=owner) continue;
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

static array<int,9> distance_histogram(const vector<vector<Piece>>& board,
                                       const string& owner, int rows, int cols)
{
    array<int,9> h{}; h.fill(0);
    const auto& grid = (owner=="circle")? distanceGridCircle : distanceGridSquare;
    for (int y=0;y<rows;++y){
        for (int x=0;x<cols;++x){
            const auto& p = board[y][x];
            if (p.empty() || piece_owner(p)!=owner || !piece_is_stone(p)) continue;
            int d = grid[y][x];
            if (d<0) d=0; if (d>8) d=8;
            h[d]++;
        }
    }
    return h;
}

/* ========= EVAL ========= */
double StudentAgent::evaluate(std::vector<std::vector<Piece>>& board,
                              PieceMap& my_pieces,
                              PieceMap& opp_pieces)
{
    if (board.empty() || board[0].empty()) return 0.0;

    struct Weights {
        // existing
        double my_done = 50000.0;
        double opp_done = -100000.0;
        double attacker_min_dist = -20.0;
        double attacker_avg_dist = -15.0;
        double attacker_gradient = 2.0;
        double adj_friendly_stone = -12.0;
        double adj_opponent_stone = -8.0;
        double adj_friendly_river = 4.0;
        double adj_opponent_river = -4.0;
        double defensive_posture = 20.0;
        double threat_response = -80.0;
        double penetration_multiplier = 15.0;
        double river_corridor = 12.0;

        // structure
        double lane_hold_bonus     = 250.0;
        int    lane_hold_cap       = 3;
        double anchor_bonus        = 55.0;

        // circle extras
        double centerline_bonus    = 50.0;
        double band_holes_penalty  = -150.0;

        // opponent path closeness
        double opp_path_risk_weight = 2200.0;

        // Borrowed parts
        double beam_total_w        = 28.0;
        double beam_near_edges_w   = 85.0;
        double beam_run2_w         = 55.0;

        double feed_clear0_w       = 26.0;
        double feed_clear1_w       = 10.0;
        double feed_blocked_w      = -8.0;

        double bucket1_w           = 9.0;
        double bucket2_w           = 8.0;
        double bucket3_w           = 6.0;
        double bucket4_w           = 4.0;

        double edge_diff_w         = 7.0;

        // NEW: heavy doorstep punishment (opponent one move from *their* band)
        double opp_doorstep_weight = 30000.0;      // heavy — tune up/down
        double opp_doorstep_edge_fraction = 0.6;  // edges (x==3 or x==8) slightly less severe
        double horiz_rivers_in_my_score_w = 0.0;
    } W;

    const int rows = (int)board.size();
    const int cols = (int)board[0].size();

    const int DEFENSE_THRESHOLD_ROW = rows / 2;

    double offensive_score = 0.0;
    double defensive_score = 0.0;
    int attacker_count = 0;
    int my_done = 0, opp_scored = 0;
    int min_attacker_dist = 1000;
    double sum_attacker_dist = 0.0;

    std::vector<std::pair<int, int>> all_my_positions;
    all_my_positions.reserve(my_pieces.size());
    for (const auto& pr : my_pieces) all_my_positions.push_back(pr.first);
    auto is_rearmost = [&](const std::pair<int, int>& a, const std::pair<int, int>& b) {
        return (MY_SIDE == "circle") ? (a.second > b.second) : (a.second < b.second);
    };
    size_t num_defenders = std::min((size_t)4, all_my_positions.size());
    if (!all_my_positions.empty()) {
        std::partial_sort(all_my_positions.begin(), all_my_positions.begin()+num_defenders, all_my_positions.end(), is_rearmost);
    }
    std::set<std::pair<int,int>> defender_positions(all_my_positions.begin(), all_my_positions.begin()+num_defenders);

    for (const auto& pr : my_pieces) {
        const auto& pos = pr.first;
        const auto& piece = pr.second;
        const int x = pos.first, y = pos.second;

        if (is_my_score_cell(x,y,MY_SIDE,rows,cols)) my_done++;

        if (defender_positions.count(pos)) {
            if (piece_is_river(piece)) defensive_score += 3.0;
            bool out_of_position = (MY_SIDE == "circle" && y < DEFENSE_THRESHOLD_ROW) || (MY_SIDE != "circle" && y > DEFENSE_THRESHOLD_ROW);
            if (out_of_position) defensive_score -= 6.0;
        } else {
            attacker_count++;
            int dist = (MY_SIDE == "circle") ? distanceGridCircle[y][x] : distanceGridSquare[y][x];
            if (dist < min_attacker_dist) min_attacker_dist = dist;
            sum_attacker_dist += dist;

            for (int k=0;k<4;++k) {
                int nx = x+dirs[k].first, ny = y+dirs[k].second;
                if (in_bounds(nx,ny,cols,rows) && !board[ny][nx].empty()) {
                    const auto& np = board[ny][nx];
                    const bool my = (piece_owner(np) == MY_SIDE);
                    offensive_score += my
                        ? (piece_is_stone(np) ? W.adj_friendly_stone : W.adj_friendly_river)
                        : (piece_is_stone(np) ? W.adj_opponent_stone : W.adj_opponent_river);
                }
            }
            offensive_score += ((MY_SIDE == "circle") ? gradient[y][x] : gradient2[y][x]) * W.attacker_gradient;
        }
    }

    if (attacker_count > 0) {
        offensive_score += min_attacker_dist * W.attacker_min_dist;
        offensive_score += (sum_attacker_dist / std::max(1, attacker_count)) * W.attacker_avg_dist;
    }

    int blockers = 0, center_blockers = 0;
    for (const auto& pr : my_pieces) {
        int x = pr.first.first, y = pr.first.second;
        if (is_in_score_cols(x, cols) && in_goal_band_for_me(y, MY_SIDE, rows) && piece_is_stone(pr.second)) {
            blockers++;
            if (is_center_cols(x)) center_blockers++;
        }
    }
    blockers = std::min(blockers, W.lane_hold_cap);
    defensive_score += blockers * W.lane_hold_bonus;
    defensive_score += center_blockers * W.centerline_bonus;

    {
        int gy = (MY_SIDE == "circle") ? 2 : rows - 3;
        int key_row = (MY_SIDE == "circle") ? gy + 1 : gy - 1;
        int empties = 0;
        for (int x = 4; x <= 7; ++x) {
            if (board[key_row][x].empty() || piece_owner(board[key_row][x]) != MY_SIDE) empties++;
        }
        if (empties > 1) defensive_score += (empties - 1) * W.band_holes_penalty;
    }

    defensive_score *= W.defensive_posture;

    for (const auto& pr : opp_pieces) {
        int ex = pr.first.first, ey = pr.first.second;
        const Piece& ep = pr.second;
        if (is_opponent_score_cell(ex,ey,MY_SIDE,rows,cols)) opp_scored++;
    }

    if (my_done == 4) my_done = 1000000000;
    if (opp_scored == 4) opp_scored = 1000000000;

    double my_corr = river_lane_potential(board, MY_SIDE, rows, cols);
    double op_corr = river_lane_potential(board, OPP_SIDE, rows, cols);
    double corridor_term = (my_corr - op_corr) * W.river_corridor;

    const auto& oppDistGrid = (MY_SIDE == "circle") ? distanceGridSquare : distanceGridCircle;
    double opp_path_risk_sum = 0.0;
    for (const auto& pr : opp_pieces) {
        const auto& pos = pr.first;
        const auto& p = pr.second;
        if (!piece_is_stone(p)) continue;
        int sx = pos.first, sy = pos.second;
        int md = min_reachable_opp_goal_dist_from(board, sx, sy, oppDistGrid, rows, cols);
        opp_path_risk_sum += 1.0 / (1.0 + (double)md);
    }
    double opp_path_penalty = W.opp_path_risk_weight * opp_path_risk_sum;

    // NEW: heavy doorstep threat — opponent 1 move away from their band
    auto doorstep_threat = [&](const PieceMap& opp) {
        int oppRow = opp_score_row(MY_SIDE, rows);
        int count_center = 0, count_edge = 0;
        for (const auto& pr : opp) {
            const Piece& p = pr.second;
            int x = pr.first.first, y = pr.first.second;
            if (abs(y - oppRow) != 1) continue;        // only rows adjacent to their band
            if (x < 3 || x > 8) continue;              // columns 3..8 (edges included)
            // cell in front (into the band)
            int bx = x, by = oppRow;
            bool front_ok = false;
            if (in_bounds(bx,by,cols,rows)) {
                const auto& cell = board[by][bx];
                // If band cell is empty or occupied by *our* stone, they are dangerously close
                if (cell.empty()) front_ok = true;
                else if (piece_owner(cell) == MY_SIDE && piece_is_stone(cell)) front_ok = true;
            }
            if (!front_ok) continue;
            if (is_in_score_cols(x, cols)) count_center++;
            else /* x==3 or x==8 */ count_edge++;
        }
        return W.opp_doorstep_weight * (count_center + W.opp_doorstep_edge_fraction * count_edge);
    };

    double opp_doorstep_penalty = doorstep_threat(opp_pieces);

    BeamStats myB = beam_stats_for_owner(board, MY_SIDE, rows, cols);
    BeamStats opB = beam_stats_for_owner(board, OPP_SIDE, rows, cols);
    double beam_term =
        (myB.total        - opB.total)        * W.beam_total_w +
        (myB.near_band_edges - opB.near_band_edges) * W.beam_near_edges_w +
        (myB.run2plus     - opB.run2plus)     * W.beam_run2_w;

    auto myV = vertical_feeder_obstacles(board, MY_SIDE, rows, cols);
    auto opV = vertical_feeder_obstacles(board, OPP_SIDE, rows, cols);
    double feeder_term =
          ( (myV[0]-opV[0]) * W.feed_clear0_w )
        + ( (myV[1]-opV[1]) * W.feed_clear1_w )
        + ( (myV[2]-opV[2]) * W.feed_blocked_w );

    auto myH = distance_histogram(board, MY_SIDE, rows, cols);
    auto opH = distance_histogram(board, OPP_SIDE, rows, cols);
    double stage_term =
        ( (myH[1]-opH[1]) * W.bucket1_w ) +
        ( (myH[2]-opH[2]) * W.bucket2_w ) +
        ( (myH[3]-opH[3]) * W.bucket3_w ) +
        ( (myH[4]-opH[4]) * W.bucket4_w );

    double edge_term = (opB.border_count - myB.border_count) * W.edge_diff_w;
    // NEW: count my horizontal rivers sitting exactly on my scoring cells (score row, cols 4..7)
    int my_horiz_rivers_in_score = 0;
    {
        for (const auto& pr : my_pieces) {
            const int x = pr.first.first, y = pr.first.second;
            const Piece& p = pr.second;
            if (piece_is_river(p) && piece_orientation(p) == "horizontal"
                && is_my_score_cell(x, y, MY_SIDE, rows, cols)) {
                ++my_horiz_rivers_in_score;
            }
        }
    }

    return (my_done * W.my_done)
         + (opp_scored * W.opp_done)
         + offensive_score
         + defensive_score
         + corridor_term
         + beam_term
         + feeder_term
         + stage_term
         + edge_term
         + my_horiz_rivers_in_score * W.horiz_rivers_in_my_score_w
         - opp_path_penalty
         - opp_doorstep_penalty;   // NEW
}

/* ========= Opponent beam detector (for blocking bonuses) ========= */
static bool opp_has_horiz_run2_near_my_band_at(const vector<vector<Piece>>& board,
                                               const string& me, int rows, int cols, int cx, int cy)
{
    int myRow = own_score_row(me, rows);
    if (!(cy==myRow || cy==myRow+1 || cy==myRow-1)) return false;

    auto is_opp_horiz_river = [&](int x,int y){
        if (!in_bounds(x,y,cols,rows)) return false;
        const auto& p = board[y][x];
        if (p.empty()) return false;
        if (piece_owner(p)==me) return false;
        if (!piece_is_river(p)) return false;
        return piece_orientation(p)=="horizontal";
    };
    bool left = is_opp_horiz_river(cx-1,cy);
    bool right= is_opp_horiz_river(cx+1,cy);
    return (left || right);
}

/* ========= HYPOTHETICAL RIVER LANE GAIN (missing helper) ========= */
static double hypothetical_river_lane_gain_here(const std::vector<std::vector<Piece>>& board,
                                                int x, int y,
                                                const std::string& owner,
                                                const std::string& orientation,
                                                int rows, int cols)
{
    if (orientation.empty()) return 0.0;
    if (!in_bounds(x,y,cols,rows)) return 0.0;

    // Make a tiny local copy at (x,y) as a river owned by 'owner' with 'orientation'
    std::vector<std::vector<Piece>> tmp = board;
    Piece p = tmp[y][x];
    p["side"] = "river";
    p["owner"] = owner;
    p["orientation"] = orientation;
    tmp[y][x] = p;

    const auto& grid = (owner=="circle") ? distanceGridCircle : distanceGridSquare;
    return river_lane_gain_from_cell_nocache(tmp, x, y, owner, grid, rows, cols);
}

/* ======== NEW helper: is there an opponent horizontal river that can beam through (x,y)? ======== */
static bool opp_horiz_beam_targets_cell(const std::vector<std::vector<Piece>>& board,
                                        int x, int y, const std::string& owner,
                                        int rows, int cols)
{
    auto is_opp_horiz = [&](int qx, int qy)->bool{
        if (!in_bounds(qx,qy,cols,rows)) return false;
        const auto& p = board[qy][qx];
        if (p.empty()) return false;
        if (piece_owner(p)==owner) return false;
        if (!piece_is_river(p)) return false;
        return piece_orientation(p)=="horizontal";
    };
    // Left or right neighbor is an opponent horizontal river: that beam can push a stone at (x,y).
    if (is_opp_horiz(x-1,y)) return true;
    if (is_opp_horiz(x+1,y)) return true;
    return false;
}
/* ========= CHEAP (O(1)) LANE GAIN APPROXIMATION ========= */
static double approximate_lane_gain_here(
    const std::vector<std::vector<Piece>>& board,
    int x, int y, const std::string& owner,
    const std::string& orientation,
    const std::vector<std::vector<int>>& dist_grid,
    int rows, int cols)
{
    if (orientation.empty()) return 0.0;
    
    double acc = 0.0;
    // Helper to check a single cell
    auto check_cell = [&](int cx, int cy) {
        if (in_bounds(cx, cy, cols, rows) && board[cy][cx].empty()) {
            // This is the *exact* value the real BFS sums up
            acc += dv_cell(dist_grid, cx, cy); 
            // And the same bonus
            if (is_my_score_cell(cx, cy, owner, rows, cols)) acc += 2.0;
        }
    };

    if (orientation == "horizontal") {
        check_cell(x - 1, y); // Check left
        check_cell(x + 1, y); // Check right
    } else { // vertical
        check_cell(x, y - 1); // Check up
        check_cell(x, y + 1); // Check down
    }
    return acc;
}
/* ========= FAST MOVE SCORE (Refactored for O(1) Speed) ========= */
double fast_move_score(const Move& m,
                       const std::vector<std::vector<Piece>>& board,
                       const std::string& owner,
                       const PieceMap& owner_pieces,
                       const PieceMap& opponent_pieces)
{
    struct W {
        double progress_to_goal        = 6.0;
        double positional_gradient     = 1.0;
        double push_opponent_bonus     = 18.0;
        double push_opponent_penalty   = -35.0;
        double flip_to_river_defender  = 28.0;
        double flip_to_river_attacker  = 6.0;
        double flip_to_stone_value     = 2.5;
        double rotate_value            = 0.5;
        double local_enemy_adj_bonus   = 3.0;
        double local_friendly_penalty  = -7.0;
        double score_goal_bonus        = 8000.0;
        double push_to_score_bonus     = 4500.0;

        double push_sideways_big       = 1000.0;
        double push_increase_dist      = 200;

        double guard_fill_bonus_circle = 200.0;
        double guard_fill_bonus_square = 200.0;

        double river_flip_gain         = 8.0;
        double river_rotate_gain       = 6.0;
        double river_move_gain         = 3.0;

        double river_throw_reward_per_row = 200.0;
        double flip_horiz_near_band_edges = 1000.0;
        double rotate_join_bonus          = 40.0;
        double plug_opp_beam_bonus        = 55.0;

        // NEW: anti-beam conversion bonus (stone -> horizontal river when next to opp horiz beam)
        double anti_beam_convert_bonus    = 900.0;
    } Wt;

    if (board.empty() || board[0].empty()) return 0.0;
    const int rows = (int)board.size();
    const int cols = (int)board[0].size();

    const auto& my_dist_grid  = (owner == "circle") ? distanceGridCircle : distanceGridSquare;
    const auto& opp_dist_grid = (owner == "circle") ? distanceGridSquare : distanceGridCircle;
    const auto& my_gradient   = (owner == "circle") ? gradient : gradient2;
    const int DEFENSE_ROW = (owner == "circle") ? 8 : 4;

    // <<< NEW: Count how many pieces are already scored >>>
    int pieces_already_scored = 0;
    for (const auto& pr : owner_pieces) {
        if (is_my_score_cell(pr.first.first, pr.first.second, owner, rows, cols)) {
            // Only count stones, not rivers on the scoring line
            if (pr.second.find("side") != pr.second.end() && pr.second.at("side") == "stone") {
                pieces_already_scored++;
            }
        }
    }
    // <<< END NEW >>>

    auto inb = [&](int x, int y){ return in_bounds(x,y,cols,rows); };
    auto cell_at = [&](int x, int y) -> const Piece& { return board[y][x]; };
    auto is_my_score = [&](int x, int y)->bool { return is_my_score_cell(x,y,owner,rows,cols); };
    auto in_my_band = [&](int y)->bool { return in_goal_band_for_me(y, owner, rows); };
    auto is_side_edge_col = [&](int x){ return (x==3 || x==4 || x==7 || x==8); };

    auto neighbor_enemy_friendly_delta = [&](int tx, int ty) {
        // ... (function unchanged)
        int enemies = 0, friendlies = 0;
        if (inb(tx-1, ty) && !cell_at(tx-1,ty).empty()) { if (piece_owner(cell_at(tx-1,ty)) == owner) ++friendlies; else ++enemies; }
        if (inb(tx+1, ty) && !cell_at(tx+1,ty).empty()) { if (piece_owner(cell_at(tx+1,ty)) == owner) ++friendlies; else ++enemies; }
        if (inb(tx, ty-1) && !cell_at(tx,ty-1).empty()) { if (piece_owner(cell_at(tx,ty-1)) == owner) ++friendlies; else ++enemies; }
        if (inb(tx, ty+1) && !cell_at(tx,ty+1).empty()) { if (piece_owner(cell_at(tx,ty+1)) == owner) ++friendlies; else ++enemies; }
        return std::make_pair(enemies, friendlies);
    };

    auto is_defender_by_start = [&](int sx, int sy)->bool {
        return (owner == "circle") ? (sy >= DEFENSE_ROW) : (sy <= DEFENSE_ROW);
    };

    if (m.action == "move") {
        int sx = m.from[0], sy = m.from[1];
        int tx = m.to[0], ty = m.to[1];

        double score = (double)(my_dist_grid[sy][sx] - my_dist_grid[ty][tx]) * Wt.progress_to_goal;
        score += (my_gradient[ty][tx] - my_gradient[sy][sx]) * Wt.positional_gradient;

        // <<< MODIFIED: Add winning move and scaled scoring bonus >>>
        if (inb(sx,sy) && inb(tx,ty) && !cell_at(sx,sy).empty() && piece_is_stone(cell_at(sx,sy)) && is_my_score(tx,ty)) {
            if (pieces_already_scored == 3) {
                return 1e12; // This is the 4th piece - WIN THE GAME!
            }
            // Add a bonus that scales with how many pieces we've already scored
            score += Wt.score_goal_bonus + (Wt.score_goal_bonus * pieces_already_scored);
            return score;
        }
        // <<< END MODIFIED >>>

        if (is_in_score_cols(tx, cols) && in_my_band(ty)) {
            // ... (rest of logic unchanged)
            score += (owner=="circle" ? Wt.guard_fill_bonus_circle : Wt.guard_fill_bonus_square);
            if (is_center_cols(tx)) score += 20.0;
        }

        if (opp_has_horiz_run2_near_my_band_at(board, owner, rows, cols, tx, ty))
            score += Wt.plug_opp_beam_bonus;

        if (!cell_at(sx,sy).empty() && piece_is_river(cell_at(sx,sy))) {
            // ... (rest of logic unchanged)
            const std::string ori = piece_orientation(cell_at(sx,sy));
            if (!ori.empty()) {
                // <<< CHANGED TO CHEAP APPROXIMATION >>>
                double before = approximate_lane_gain_here(board, sx, sy, owner, ori, my_dist_grid, rows, cols);
                double after  = approximate_lane_gain_here(board, tx, ty, owner, ori, my_dist_grid, rows, cols);
                score += (after - before) * Wt.river_move_gain;
            }
        }

        if (is_defender_by_start(sx, sy)) {
            // ... (rest of logic unchanged)
            auto pr = neighbor_enemy_friendly_delta(tx, ty);
            score += pr.first * Wt.local_enemy_adj_bonus;
            score += pr.second * Wt.local_friendly_penalty;
        }

        return score;
    }

    if (m.action == "push") {
        int sx = m.from[0], sy = m.from[1];
        int mx = m.to[0],   my = m.to[1];
        int fx = m.pushed_to[0], fy = m.pushed_to[1];

        double score = (double)(my_dist_grid[sy][sx] - my_dist_grid[my][mx]) * Wt.progress_to_goal;
        score += (my_gradient[my][mx] - my_gradient[sy][sx]) * Wt.positional_gradient;

        bool pushed_cell_valid = inb(mx,my) && !cell_at(mx,my).empty();
        bool pushed_is_opponent = false;
        if (pushed_cell_valid) pushed_is_opponent = (piece_owner(cell_at(mx,my)) != owner);

        if (pushed_is_opponent) {
            // ... (rest of logic unchanged)
            if (would_be_side_lane(fx, cols)) score += Wt.push_sideways_big;

            double before = (double)opp_dist_grid[my][mx];
            double after  = (double)opp_dist_grid[fy][fx];
            score += (after - before) * Wt.push_increase_dist;

            if (after < before) score += Wt.push_opponent_penalty;

            if (!board[sy][sx].empty() && piece_is_river(board[sy][sx])) {
                string oppSide = (owner == "circle") ? string("square") : string("circle");
                int target_row = (oppSide == "circle") ? (rows - 1) : 0;
                int closeness = (int)(rows - 1) - std::abs(fy - target_row);
                if (closeness < 0) closeness = 0;
                score += Wt.river_throw_reward_per_row * (double)closeness;
            }

            if (opp_has_horiz_run2_near_my_band_at(board, owner, rows, cols, fx, fy))
                score += Wt.plug_opp_beam_bonus * 0.6;

        } else { // Pushing our own piece
            double before = (double)my_dist_grid[my][mx];
            double after  = (double)my_dist_grid[fy][fx];
            score += (before - after) * (Wt.progress_to_goal * 0.5);

            // <<< BUG FIX & FEATURE: Only add bonus if pushing OWN STONE to score >>>
            if (inb(fx,fy) && is_my_score(fx,fy) && pushed_cell_valid && piece_is_stone(cell_at(mx,my))) {
                if (pieces_already_scored == 3) {
                    score += 1e12; // This is the 4th piece - WIN THE GAME!
                } else {
                    // Add a bonus that scales with how many pieces we've already scored
                    score += Wt.push_to_score_bonus + (Wt.push_to_score_bonus * pieces_already_scored);
                }
            }
            // <<< END BUG FIX & FEATURE >>>
        }

        // <<< BUG FIX: Removed the old scoring line that was here >>>
        // if (inb(fx,fy) && is_my_score(fx,fy)) score += Wt.push_to_score_bonus; // <-- This was a bug

        if (is_defender_by_start(sx, sy)) {
            // ... (rest of logic unchanged)
            auto pr = neighbor_enemy_friendly_delta(mx, my);
            score += pr.first * (Wt.local_enemy_adj_bonus * 1.2);
            score += pr.second * (Wt.local_friendly_penalty * 0.6);
        }

        return score;
    }

    if (m.action == "flip") {
        // ... (function unchanged)
        int x = m.from[0], y = m.from[1];
        if (!inb(x,y) || board[y][x].empty()) return 0.0;
        const Piece &p = board[y][x];

        if (piece_is_stone(p)) {
            const int DEFENSE_ROW2 = (owner == "circle") ? 8 : 4;
            bool in_def_band = (owner == "circle") ? (y >= DEFENSE_ROW2) : (y <= DEFENSE_ROW2);

            double lane_gain = 0.0;
            if (!m.orientation.empty()) {
                // <<< CHANGED TO CHEAP APPROXIMATION >>>
                lane_gain = approximate_lane_gain_here(board, x, y, owner, m.orientation, my_dist_grid, rows, cols);
            }
            double def_boost = (owner=="circle" ? 1.0 : 1.0);
            double val = (in_def_band ? Wt.flip_to_river_defender*def_boost : Wt.flip_to_river_attacker)
                         + lane_gain * Wt.river_flip_gain;

            int oppRow = opp_score_row(owner, rows);
            if (m.orientation=="horizontal" && (y==oppRow-1 || y==oppRow+1) &&
                (is_side_edge_col(x)))
                val += Wt.flip_horiz_near_band_edges;

            // NEW: anti-beam conversion — if opp has a horizontal river next to us, prefer flipping to horizontal
            if (m.orientation=="horizontal" && opp_horiz_beam_targets_cell(board, x, y, owner, rows, cols)) {
                val += Wt.anti_beam_convert_bonus;
            }

            return val;
        } else {
            const std::string ori = piece_orientation(p);
            // <<< CHANGED TO CHEAP APPROXIMATION >>>
            double old_lane = ori.empty() ? 0.0
                                          : approximate_lane_gain_here(board, x, y, owner, ori, my_dist_grid, rows, cols);
            return ( (owner == "circle") ? gradient[y][x] : gradient2[y][x] ) * Wt.flip_to_stone_value
                   - 0.5 * old_lane;
        }
    }

    if (m.action == "rotate") {
        // ... (function unchanged)
        int x = m.from[0], y = m.from[1];
        double score = Wt.rotate_value;
        if (!inb(x,y) || board[y][x].empty()) return score;

        const Piece& p = board[y][x];
        if (!piece_is_river(p)) return score;

        const std::string old_ori = piece_orientation(p);
        const std::string new_ori = m.orientation;
        if (!old_ori.empty() && !new_ori.empty()) {
            // <<< CHANGED TO CHEAP APPROXIMATION >>>
            double before = approximate_lane_gain_here(board, x, y, owner, old_ori, my_dist_grid, rows, cols);
            double after  = approximate_lane_gain_here(board, x, y, owner, new_ori, my_dist_grid, rows, cols);
            score += (after - before) * Wt.river_rotate_gain;

            if (new_ori=="horizontal") {
                auto is_our_horiz = [&](int xx){ if (!inb(xx,y)) return false;
                    const auto& q=board[y][xx]; return !q.empty() && piece_owner(q)==owner
                        && piece_is_river(q) && piece_orientation(q)=="horizontal"; };
                if ( (is_our_horiz(x-1) && is_our_horiz(x+1)) || is_our_horiz(x-1) || is_our_horiz(x+1) )
                    score += Wt.rotate_join_bonus;
            }
        }

        return score;
    }

    return 0.0;
}
/* ========= MOVE ORDERING SUPPORT ========= */
enum Tactic : uint8_t { QUIET=0, TACTICAL=1, BIG_PUSH=2, GOAL=3 };

static inline Tactic classify_move(const Move& m,
                                   const vector<vector<Piece>>&,
                                   const string& owner,
                                   int rows, int cols)
{
    if (m.action == "move") {
        int tx = m.to[0], ty = m.to[1];
        if (is_my_score_cell(tx,ty,owner,rows,cols)) return GOAL;
        return QUIET;
    }
    if (m.action == "push") return BIG_PUSH;
    if (m.action == "flip" || m.action == "rotate") return TACTICAL;
    return QUIET;
}

struct ScoredMove {
    double s;
    Tactic t;
    Move   mv;
};

static const int MAX_PLY = 128;
static Move killer1[MAX_PLY], killer2[MAX_PLY];

static inline bool same_dst(const Move& a, const Move& b) {
    return a.action==b.action && a.from==b.from && a.to==b.to &&
           a.pushed_to==b.pushed_to && a.orientation==b.orientation;
}
static inline bool is_killer(int ply, const Move& m) {
    return same_dst(m, killer1[ply]) || same_dst(m, killer2[ply]);
}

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
static inline MoveKey key_of(const Move& m){
    MoveKey k{};
    k.fx = (uint16_t)m.from[0]; k.fy = (uint16_t)m.from[1];
    k.tx = (uint16_t)m.to[0];   k.ty = (uint16_t)m.to[1];
    if (!m.pushed_to.empty()) { k.px = (uint16_t)m.pushed_to[0]; k.py = (uint16_t)m.pushed_to[1]; }
    else { k.px = 0xFFFF; k.py = 0xFFFF; }
    if (m.action=="move") k.kind=0; else if (m.action=="push") k.kind=1; else if (m.action=="flip") k.kind=2; else k.kind=3;
    return k;
}
static std::unordered_map<MoveKey,int,MoveKeyHash> HISTORY;

// TT (ordering only)
struct TTEntry { int depth; Move best; };
static std::unordered_map<uint64_t, TTEntry> TT;

/* ========= MINIMAX ========= */

// <<< MODIFIED: Signature changed to return MinimaxResult >>>
MinimaxResult StudentAgent::minimax(vector<vector<map<string, string>>> &board, PieceMap &my_pieces, PieceMap &opp_pieces, int depth, string owner, double alpha, double beta,
 const std::set<uint64_t>& history, int search_depth) {
    
    this->nodes_visited++; // <<< ADDED: Count every node visited
    
    // MINIMAL FIX: per-node epoch scope (replaces the old "++EPOCH;")
    EpochGuard epoch_scope;

    // <<< ADDED: Set default bad fast score based on owner >>>
    double bad_fast_score = (owner == MY_SIDE) ? -numeric_limits<double>::infinity() : numeric_limits<double>::infinity();

    int rows = (int)board.size();
    if (rows == 0) return {Move(), 0.0, {}, bad_fast_score}; // <<< MODIFIED: Return with fast_score
    int cols = (int)board[0].size();

    uint64_t current_hash = this->calculate_zobrist_hash(board, rows, cols);

    if (depth == search_depth - 1) {
        if (history.count(current_hash)) {
            return {Move(), -1e18, {}, bad_fast_score}; // <<< MODIFIED: Return with fast_score
        }
    }
    if (depth == 0) {
        // <<< ADDED: Timer for leaf evaluations >>>
        auto start_eval = std::chrono::high_resolution_clock::now();
        double eval = this->evaluate(board, my_pieces, opp_pieces);
        auto end_eval = std::chrono::high_resolution_clock::now();
        this->time_in_evaluate_ms += (end_eval - start_eval);
        return {Move(), eval, {}, bad_fast_score}; // <<< MODIFIED: Return with fast_score
    }

    // <<< ADDED: If not a leaf, it's an internal node >>>
    this->internal_nodes_visited++;

    auto tt_it = TT.find(current_hash);

    PieceMap &owner_pieces = (owner == MY_SIDE) ? my_pieces : opp_pieces;
    PieceMap &opponent_pieces = (owner == MY_SIDE) ? opp_pieces : my_pieces;

    // <<< ADDED: Timer for move generation >>>
    auto start_movegen = std::chrono::high_resolution_clock::now();

    vector<pair<int,int>> starts;
    starts.reserve(owner_pieces.size());
    for (const auto &pr : owner_pieces) starts.push_back(pr.first);

    std::vector<ScoredMove> smoves;
    smoves.reserve(256);

    for (const auto &start : starts) {
        if (owner_pieces.find(start) == owner_pieces.end()) continue;
        int x = start.first, y = start.second;
        const Piece &piece = owner_pieces.at(start);
        auto itSideSelf = piece.find("side");
        const string side_type = (itSideSelf==piece.end()? string() : itSideSelf->second);

        for (int k=0;k<4;++k) {
            int dx = dirs[k].first, dy = dirs[k].second;
            int nx = x + dx, ny = y + dy;
            if (!in_bounds(nx, ny, cols, rows)) continue;
            if (is_opponent_score_cell(nx, ny, owner, rows, cols)) continue;

            if (board[ny][nx].empty()) {
                Move cur = {"move", {x,y}, {nx,ny}, {}, ""};
                double s = fast_move_score(cur, board, owner, owner_pieces, opponent_pieces);
                smoves.push_back({s, classify_move(cur, board, owner, rows, cols), cur});
            }
            else {
                const Piece &adj_piece = board[ny][nx];
                auto itAdjSide = adj_piece.find("side");
                const string adjSide = (itAdjSide==adj_piece.end()? string() : itAdjSide->second);

                if (side_type == "stone") {
                    if (adjSide == "river") {
                        unordered_set<uint64_t> vis, evaluated_destinations, queued;
                        queue<pair<int,int>> q;
                        q.push({nx,ny}); queued.insert(packXY(nx,ny));
                        while (!q.empty()) {
                            auto [x1,y1] = q.front(); q.pop();
                            uint64_t pk = packXY(x1,y1);
                            if (vis.count(pk)) continue;
                            vis.insert(pk);
                            const auto& cell = board[y1][x1];
                            if (cell.empty()) continue;
                            auto itS = cell.find("side");
                            if (itS==cell.end() || itS->second!="river") continue;

                            const string orientation = piece_orientation(cell);
                            for (int b=0;b<2;++b){
                                int fdx = (orientation=="horizontal") ? (b==0?1:-1) : 0;
                                int fdy = (orientation=="horizontal") ? 0 : (b==0?1:-1);
                                int cx = x1 + fdx, cy = y1 + fdy;
                                while (in_bounds(cx, cy, cols, rows)) {
                                    if (cx == x && cy == y) { cx += fdx; cy += fdy; continue; }
                                    if (is_opponent_score_cell(cx, cy, owner, rows, cols)) break;
                                    const auto &next_cell = board[cy][cx];
                                    if (next_cell.empty()) {
                                        uint64_t dk = packXY(cx,cy);
                                        if (!evaluated_destinations.count(dk)) {
                                            evaluated_destinations.insert(dk);
                                            Move cur = {"move", {x,y}, {cx,cy}, {}, ""};
                                            double s = fast_move_score(cur, board, owner, owner_pieces, opponent_pieces);
                                            smoves.push_back({s, classify_move(cur, board, owner, rows, cols), cur});
                                        }
                                        cx += fdx; cy += fdy;
                                    } else {
                                        auto itRS = next_cell.find("side");
                                        if (itRS!=next_cell.end() && itRS->second=="river") {
                                            uint64_t rk = packXY(cx,cy);
                                            if (!vis.count(rk) && !queued.count(rk)) { q.push({cx,cy}); queued.insert(rk); }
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
                        string pushed_owner = piece_owner(pushed_piece);
                        if (is_opponent_score_cell(nx2, ny2, pushed_owner, rows, cols)) continue;

                        Move cur = {"push", {x,y}, {nx,ny}, {nx2,ny2}, ""};
                        double s = fast_move_score(cur, board, owner, owner_pieces, opponent_pieces);
                        smoves.push_back({s, classify_move(cur, board, owner, rows, cols), cur});
                    }
                } else { // river piece
                    if (adjSide == "river") {
                        unordered_set<uint64_t> vis, evaluated_destinations, queued;
                        queue<pair<int,int>> q;
                        q.push({nx,ny}); queued.insert(packXY(nx,ny));
                        while (!q.empty()) {
                            auto [x1,y1] = q.front(); q.pop();
                            uint64_t pk = packXY(x1,y1);
                            if (vis.count(pk)) continue;
                            vis.insert(pk);
                            const auto& cell = board[y1][x1];
                            if (cell.empty()) continue;
                            auto itS = cell.find("side");
                            if (itS==cell.end() || itS->second!="river") continue;

                            const string orientation = piece_orientation(cell);
                            for (int b=0;b<2;++b){
                                int fdx = (orientation=="horizontal") ? (b==0?1:-1) : 0;
                                int fdy = (orientation=="horizontal") ? 0 : (b==0?1:-1);
                                int cx = x1 + fdx, cy = y1 + fdy;
                                while (in_bounds(cx, cy, cols, rows)) {
                                    if (cx == x && cy == y) { cx += fdx; cy += fdy; continue; }
                                    if (is_opponent_score_cell(cx, cy, owner, rows, cols)) break;
                                    const auto &next_cell = board[cy][cx];
                                    if (next_cell.empty()) {
                                        uint64_t dk = packXY(cx,cy);
                                        if (!evaluated_destinations.count(dk)) {
                                            evaluated_destinations.insert(dk);
                                            Move cur = {"move", {x,y}, {cx,cy}, {}, ""};
                                            double s = fast_move_score(cur, board, owner, owner_pieces, opponent_pieces);
                                            smoves.push_back({s, classify_move(cur, board, owner, rows, cols), cur});
                                        }
                                        cx += fdx; cy += fdy;
                                    } else {
                                        auto itRS = next_cell.find("side");
                                        if (itRS!=next_cell.end() && itRS->second=="river") {
                                            uint64_t rk = packXY(cx,cy);
                                            if (!vis.count(rk) && !queued.count(rk)) { q.push({cx,cy}); queued.insert(rk); }
                                            break;
                                        } else break;
                                    }
                                }
                            }
                        }
                    }
                    else { // River pushing a stone via river flow landing
                        unordered_set<uint64_t> landing_spots, visited_rivers;
                        queue<pair<int, int>> q;
                        q.push({nx, ny});
                        visited_rivers.insert(packXY(nx, ny));
                        const Piece &pushed_piece_check = board[ny][nx];
                        const string pushed_owner_check = piece_owner(pushed_piece_check);
                        while (!q.empty()) {
                            auto [current_x, current_y] = q.front(); q.pop();
                            const string orientation = (current_x == nx && current_y == ny)
                                ? piece_orientation(piece)
                                : piece_orientation(board[current_y][current_x]);
                            for (int b=0;b<2;++b){
                                int fdx = (orientation=="horizontal") ? (b==0?1:-1) : 0;
                                int fdy = (orientation=="horizontal") ? 0 : (b==0?1:-1);
                                int path_x = current_x + fdx, path_y = current_y + fdy;
                                while (in_bounds(path_x, path_y, cols, rows)) {
                                    if (path_x == x && path_y == y) { path_x += fdx; path_y += fdy; continue; }
                                    if (is_opponent_score_cell(path_x, path_y, pushed_owner_check, rows, cols)) break;
                                    const auto& cell_on_path = board[path_y][path_x];
                                    if (cell_on_path.empty()) {
                                        landing_spots.insert(packXY(path_x, path_y));
                                        path_x += fdx; path_y += fdy;
                                    } else {
                                        auto itRS = cell_on_path.find("side");
                                        if (itRS!=cell_on_path.end() && itRS->second == "river") {
                                            uint64_t rk = packXY(path_x,path_y);
                                            if (!visited_rivers.count(rk)) { q.push({path_x, path_y}); visited_rivers.insert(rk); }
                                            break;
                                        } else break;
                                    }
                                }
                            }
                        }

                        for (auto kpack : landing_spots) {
                            int final_x = (int)(kpack & 0xFFFFFFFFu);
                            int final_y = (int)(kpack >> 32);

                            if (pushed_owner_check != owner) {
                                const auto& pushed_grid =
                                    (pushed_owner_check == "circle") ? distanceGridCircle : distanceGridSquare;
                                int beforeD = pushed_grid[ny][nx];
                                int afterD  = pushed_grid[final_y][final_x];
                                bool improves = (afterD < beforeD);
                                bool central  = is_in_score_cols(final_x, cols);
                                if (improves && (beforeD - afterD) >= 2 && central) {
                                    continue;
                                }
                            }

                            Move cur = {"push", {x, y}, {nx, ny}, {final_x, final_y}, ""};
                            double s = fast_move_score(cur, board, owner, owner_pieces, opponent_pieces);
                            smoves.push_back({s, classify_move(cur, board, owner, rows, cols), cur});
                        }

                    }
                }
            }
        }
        if (side_type == "stone") {
            Move curH = {"flip", {x,y}, {x,y}, {}, "horizontal"};
            double sH = fast_move_score(curH, board, owner, owner_pieces, opponent_pieces);
            smoves.push_back({sH, classify_move(curH, board, owner, rows, cols), curH});

            Move curV = {"flip", {x,y}, {x,y}, {}, "vertical"};
            double sV = fast_move_score(curV, board, owner, owner_pieces, opponent_pieces);
            smoves.push_back({sV, classify_move(curV, board, owner, rows, cols), curV});
        } else {
            Move cur = {"flip", {x,y}, {x,y}, {}, ""};
            double s = fast_move_score(cur, board, owner, owner_pieces, opponent_pieces);
            smoves.push_back({s, classify_move(cur, board, owner, rows, cols), cur});
        }
        if (side_type == "river") {
            string new_orientation = (piece_orientation(piece) == "horizontal") ? "vertical" : "horizontal";
            Move cur = {"rotate", {x,y}, {x,y}, {}, new_orientation};
            double s = fast_move_score(cur, board, owner, owner_pieces, opponent_pieces);
            smoves.push_back({s, classify_move(cur, board, owner, rows, cols), cur});
        }
    }

    // <<< ADDED: Stop move generation timer >>>
    auto end_movegen = std::chrono::high_resolution_clock::now();
    this->time_in_movegen_ms += (end_movegen - start_movegen);


    if (tt_it != TT.end()) {
        const Move &ttm = tt_it->second.best;
        auto pos = std::find_if(smoves.begin(), smoves.end(),
            [&](const ScoredMove& pr){ return same_move(pr.mv, ttm); });
        if (pos != smoves.end()) std::iter_swap(smoves.begin(), pos);
    }

    int plyIndex = search_depth - depth;
    auto cmp = [&](const ScoredMove& A, const ScoredMove& B){
        bool Ak = is_killer(plyIndex, A.mv), Bk = is_killer(plyIndex, B.mv);
        if (Ak != Bk) return Ak > Bk;
        if (A.t != B.t) return A.t > B.t;
        int hA = 0, hB = 0;
        auto itA = HISTORY.find(key_of(A.mv)); if (itA != HISTORY.end()) hA = itA->second;
        auto itB = HISTORY.find(key_of(B.mv)); if (itB != HISTORY.end()) hB = itB->second;
        if (hA != hB) return hA > hB;
        return A.s > B.s;
    };

    std::sort(smoves.begin(), smoves.end(), cmp);

    double max_eval = -numeric_limits<double>::infinity();
    double min_eval =  numeric_limits<double>::infinity();

    // <<< MODIFIED: Store the full result for all tied moves >>>
    vector<MinimaxResult> best_results;
    best_results.reserve(8);
    
    for (int i = 0; i < (int)smoves.size(); ++i) {
        const Move &cur = smoves[i].mv;
        const double current_fast_score = smoves[i].s; // <<< Get the fast score
        double eval = 0.0;
        
        MinimaxResult result; // <<< NEW: Store the full result from the child
        
        if (cur.action == "move") {
            pair<int, int> from = {cur.from[0], cur.from[1]};
            pair<int, int> to   = {cur.to[0], cur.to[1]};
            Piece piece_to_move = board[from.second][from.first];

            board[to.second][to.first] = piece_to_move;
            board[from.second][from.first].clear();
            owner_pieces.erase(from);
            owner_pieces[to] = piece_to_move;

            result = minimax(board, my_pieces, opp_pieces, depth - 1, (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth);
            eval = result.eval;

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

            PieceMap& pushed_player_pieces = (piece_owner(orig_to) == owner) ? owner_pieces : opponent_pieces;

            if (orig_from.at("side") == "stone") {
                board[pushed_to.second][pushed_to.first] = orig_to;
                board[to.second][to.first] = orig_from;
                board[from.second][from.first].clear();

                owner_pieces.erase({from.first, from.second});
                pushed_player_pieces.erase({to.first, to.second});
                owner_pieces[{to.first, to.second}] = orig_from;
                pushed_player_pieces[{pushed_to.first, pushed_to.second}] = orig_to;

                result = minimax(board, my_pieces, opp_pieces, depth - 1, (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth);
                eval = result.eval;

                pushed_player_pieces.erase({pushed_to.first, pushed_to.second});
                owner_pieces.erase({to.first, to.second});
                pushed_player_pieces[{to.first, to.second}] = orig_to;
                owner_pieces[{from.first, from.second}] = orig_from;

                board[from.second][from.first] = orig_from;
                board[to.second][to.first] = orig_to;
                board[pushed_to.second][pushed_to.first].clear();
            }
            else { // river pushing a stone -> stone is placed at "to", original river remains at "from"
                Piece flipped_piece = orig_from;
                flipped_piece["side"] = "stone";
                flipped_piece.erase("orientation");

                board[pushed_to.second][pushed_to.first] = orig_to;
                board[to.second][to.first] = flipped_piece;
                board[from.second][from.first].clear();

                owner_pieces.erase({from.first, from.second});
                pushed_player_pieces.erase({to.first, to.second});
                owner_pieces[{to.first, to.second}] = flipped_piece;
                pushed_player_pieces[{pushed_to.first, pushed_to.second}] = orig_to;

                result = minimax(board, my_pieces, opp_pieces, depth - 1, (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth);
                eval = result.eval;

                pushed_player_pieces.erase({pushed_to.first, pushed_to.second});
                owner_pieces.erase({to.first, to.second});
                pushed_player_pieces[{to.first, to.second}] = orig_to;
                owner_pieces[{from.first, from.second}] = orig_from;
                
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
                flipped_piece["side"] = "stone";
                flipped_piece.erase("orientation");
            } else {
                flipped_piece["orientation"] = cur.orientation;
                flipped_piece["side"] = "river";
            }

            board[from.second][from.first] = flipped_piece;
            owner_pieces[from] = flipped_piece;

            result = minimax(board, my_pieces, opp_pieces, depth - 1,
                                  (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth);
            eval = result.eval;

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

            result = minimax(board, my_pieces, opp_pieces, depth - 1, (owner == MY_SIDE) ? OPP_SIDE : MY_SIDE, alpha, beta, history, search_depth);
            eval = result.eval;

            board[from.second][from.first] = original_piece;
            owner_pieces[from] = original_piece;
        }

        // <<< ADDED: Log root move evaluations >>>
        if (depth == search_depth) {
            this->root_move_logs.push_back({cur, eval, alpha, beta});
        }

        // <<< MODIFIED: Store the full result (move + PV + fast_score) >>>
        std::vector<Move> current_pv = result.principal_variation;
        current_pv.insert(current_pv.begin(), cur); // Prepend *this* move

        if (owner == MY_SIDE) {
            if (eval > max_eval) { 
                max_eval = eval; 
                best_results.clear(); // Clear old results
                best_results.push_back({cur, eval, current_pv, current_fast_score}); // Store the whole package
                this->alpha_updates++; 
            }
            else if (std::abs(eval - max_eval) < EPS) {
                best_results.push_back({cur, eval, current_pv, current_fast_score}); // Add to tied results
            }
            alpha = std::max(alpha, max_eval);
        } else {
            if (eval < min_eval) { 
                min_eval = eval; 
                best_results.clear(); // Clear old results
                best_results.push_back({cur, eval, current_pv, current_fast_score}); // Store the whole package
            }
            else if (std::abs(eval - min_eval) < EPS) {
                best_results.push_back({cur, eval, current_pv, current_fast_score}); // Add to tied results
            }
            beta = std::min(beta, min_eval);
        }

        if (alpha >= beta) {
            this->beta_cutoffs++; // <<< ADDED: Count beta cutoff
            if (!same_dst(cur, killer1[plyIndex])) { killer2[plyIndex] = killer1[plyIndex]; killer1[plyIndex] = cur; }
            HISTORY[key_of(cur)] += depth * depth;
            break;
        }
    }

    // <<< MODIFIED: FAST TIE-BREAKING LOGIC >>>
    
    double final_eval = (owner == MY_SIDE) ? max_eval : min_eval;
    // Default result (empty move, eval, empty PV, bad fast score)
    MinimaxResult final_result = {Move(), final_eval, {}, bad_fast_score}; 

    if (best_results.size() == 1) {
        final_result = best_results[0]; // Only one best move, use it
    } 
    else if (!best_results.empty()) {
        // FAST TIE-BREAKER: No re-evaluation, just check the stored fast_move_score
        
        // We want the best fast_move_score from the tied results
        double best_tiebreak_score = (owner == MY_SIDE) 
                                     ? -numeric_limits<double>::infinity() 
                                     : numeric_limits<double>::infinity(); 

        final_result = best_results[0]; // Default to first

        for (const auto& current_result : best_results) {
            if (owner == MY_SIDE) { // Max player wants highest fast score
                if (current_result.fast_move_score > best_tiebreak_score) {
                    best_tiebreak_score = current_result.fast_move_score;
                    final_result = current_result;
                }
            } else { // Min player wants lowest fast score
                if (current_result.fast_move_score < best_tiebreak_score) {
                    best_tiebreak_score = current_result.fast_move_score;
                    final_result = current_result;
                }
            }
        }
    }

    // Fallback for no moves / non-finite eval
    if (!std::isfinite(final_result.eval)) {
        final_result.eval = smoves.empty() ? evaluate(board, my_pieces, opp_pieces)
                                           : smoves[0].s;
    }

    TT[current_hash] = TTEntry{ depth, final_result.best_move };
    if (TT.size() > 200000) TT.clear();

    return final_result; // Return the synced result
}