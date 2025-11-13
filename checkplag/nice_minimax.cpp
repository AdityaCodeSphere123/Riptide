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
static Move primary_killer[MAX_PLY], secondary_killer[MAX_PLY];

// FIXED: Use bitfields to guarantee everything fits in 64 bits
struct CompactMoveSignature {
    union {
        uint64_t packed;
        struct {
            // Board is 13x12, so 6 bits per coordinate (handles 0-63)
            // 4 bits for action kind (handles 0-15 action types)
            uint64_t fx : 6;    // from_x
            uint64_t fy : 6;    // from_y
            uint64_t tx : 6;    // to_x
            uint64_t ty : 6;    // to_y
            uint64_t px : 6;    // pushed_to_x
            uint64_t py : 6;    // pushed_to_y
            uint64_t kind : 4;  // action type
            // Total: 6*6 + 4 = 40 bits (fits perfectly in 64 bits)
        };
    };
    
    CompactMoveSignature() : packed(0) {}
    
    // NOW this comparison works correctly - compares all fields
    inline bool operator==(const CompactMoveSignature& o) const {
        return packed == o.packed;
    }
};

struct CompactMoveHasher { 
    // Optimized: Direct hash of packed value using faster multiplication
    inline size_t operator()(const CompactMoveSignature& k) const {
        // MurmurHash3 finalizer - very fast and high quality
        uint64_t h = k.packed;
        h ^= h >> 33;
        h *= 0xff51afd7ed558ccdULL;
        h ^= h >> 33;
        h *= 0xc4ceb9fe1a85ec53ULL;
        h ^= h >> 33;
        return static_cast<size_t>(h);
    }
};

// Preallocate with reasonable size to reduce rehashing
static unordered_map<CompactMoveSignature,int,CompactMoveHasher> move_history_table(4096);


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

    static double compute_network_transport_value(
        const Board& game_board, int start_x, int start_y, const std::string& player_side,
        const std::vector<std::vector<int>>& distance_map,
        int board_rows, int board_cols, const std::vector<int>& scoring_columns,
        const Piece* replacement_piece = nullptr, int replace_x = -1, int replace_y = -1)
    {
        if (!in_bounds(start_x, start_y, board_cols, board_rows)) return 0.0;

        // Lambda to fetch cell, using replacement when coordinates match
        auto fetch_cell = [&](int pos_x, int pos_y) -> const Piece& {
            if (replacement_piece && pos_x == replace_x && pos_y == replace_y) return *replacement_piece;
            return game_board[pos_y][pos_x];
        };

        const auto& starting_cell = fetch_cell(start_x, start_y);
        if (starting_cell.empty() || piece_is_stone(starting_cell)) return 0.0;

        // OPTIMIZATION 1: Use std::vector as a faster queue
        // More cache-friendly than std::queue (std::deque)
        std::vector<std::pair<int,int>> bfs_queue;
        bfs_queue.reserve(64); // Reserve initial space to avoid early reallocations
        size_t queue_front_idx = 0; // Index acts as the "front" of the queue
        
        std::unordered_set<uint64_t> visited_cells;
        
        bfs_queue.push_back({start_x, start_y}); // push_back = enqueue
        visited_cells.insert(packXY(start_x, start_y));
        double total_value = 0.0;

        // Loop while index is less than size (BFS traversal)
        while(queue_front_idx < bfs_queue.size()){
            // Dequeue by advancing index (no actual removal)
            auto [current_x, current_y] = bfs_queue[queue_front_idx++];
            
            const Piece& current_cell = fetch_cell(current_x, current_y);
            if (current_cell.empty() || piece_is_stone(current_cell)) continue;
            
            // OPTIMIZATION 2: Use integer orientation code instead of string
            const uint8_t direction_code = current_cell.orientation; // 1=horizontal, 2=vertical
            
            for (int path_direction = 0; path_direction < 2; ++path_direction){
                // OPTIMIZATION 3: Integer comparison with if-else instead of ternary
                int delta_x, delta_y;
                
                if (direction_code == 1) { // 1 = horizontal orientation
                    if (path_direction == 0) {
                        delta_x = 1;
                        delta_y = 0;
                    } else {
                        delta_x = -1;
                        delta_y = 0;
                    }
                } else { // vertical orientation
                    if (path_direction == 0) {
                        delta_x = 0;
                        delta_y = 1;
                    } else {
                        delta_x = 0;
                        delta_y = -1;
                    }
                }
                
                int next_x = current_x + delta_x;
                int next_y = current_y + delta_y;
                
                while (in_bounds(next_x, next_y, board_cols, board_rows)) {
                    if (is_opponent_score_cell(next_x, next_y, player_side, board_rows, scoring_columns)) break;
                    
                    const auto& next_cell = fetch_cell(next_x, next_y);
                    if (next_cell.empty()) {
                        total_value += dv_cell(distance_map, next_x, next_y);
                        if (is_my_score_cell(next_x, next_y, player_side, board_rows, scoring_columns)) {
                            total_value += 2.0;
                        }
                        next_x += delta_x;
                        next_y += delta_y;
                        continue;
                    }
                    if (piece_is_river(next_cell)) {
                        uint64_t cell_key = packXY(next_x, next_y);
                        // OPTIMIZATION 4: Use insert() return value to avoid double lookup
                        auto [iterator, is_new_cell] = visited_cells.insert(cell_key);
                        if (is_new_cell) {
                            bfs_queue.push_back({next_x, next_y}); // enqueue
                        }
                        break;
                    }
                    break;
                }
            }
        }
        return total_value;
    }

    // It still uses the cache for the normal case (no override). If an override is provided,
    // bypass the cache and call the nocache version directly.
    // COMMENTED OUT - Inlined directly at call sites for performance
    /*
    static double river_lane_gain_from_cell(
        const Board& board, int rx, int ry, const std::string& owner,
        const std::vector<std::vector<int>>& dist_grid,
        int rows, int cols, const std::vector<int>& score_cols,
        const Piece* override_piece = nullptr, int ox = -1, int oy = -1)
    {
        // If an override is requested, bypass cache because cached value depends on board state.
        if (override_piece != nullptr) {
            return compute_network_transport_value(board, rx, ry, owner, dist_grid, rows, cols, score_cols, override_piece, ox, oy);
        }

        // OPTIMIZATION: Store the result of the char check to avoid multiple string operations
        bool is_circle = (owner[0] == 'c');
        
        // Use the bool for the key
        uint64_t key = (packXY(rx,ry) ^ (is_circle ? 0x9e3779b97f4a7c15ULL : 0x85ebca6bUL));
        
        // Use the bool for cache selection (avoids string compare)
        auto& cache = is_circle ? cache_lane_gain_circle : cache_lane_gain_square;
        
        auto it = cache.find(key);
        if (it!=cache.end() && it->second.epoch==EPOCH) return it->second.val;

        double v = compute_network_transport_value(board, rx, ry, owner, dist_grid, rows, cols, score_cols, nullptr, -1, -1);
        cache[key] = {EPOCH, v};
        return v;
    }
    */


    // Inlined directly into evaluate() for performance
    /*
    static double river_lane_potential(
        const Board& board, const string& owner,
        const vector<vector<int>>& dist_grid,
        int rows, int cols, const vector<int>& score_cols)
    {
        double total = 0.0;
        
        int y = 0;
        while (y < rows) {
            int x = 0;
            while (x < cols) {
                const auto& p = board[y][x];
                if (!p.empty() && piece_owner(p) == owner && piece_is_river(p)) {
                    total += river_lane_gain_from_cell(board, x, y, owner, dist_grid, rows, cols, score_cols);
                }
                x++; // Increment x for the inner loop
            }
            y++; // Increment y for the outer loop
        }
        return total;
    }
    */

    static int compute_min_opponent_goal_distance_fast(
        const Board& game_state, int start_x, int start_y,
        const vector<vector<int>>& opponent_distance_grid,
        int board_rows, int board_cols, const vector<int>& scoring_columns)
    {
        int min_distance = opponent_distance_grid[start_y][start_x];
        const vector<pair<int, int>> adjacent_directions = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

        // 1. Check adjacent empty cells (1-step move)
        int direction_idx = 0;
        while(direction_idx < 4){
            int neighbor_x = start_x + adjacent_directions[direction_idx].first;
            int neighbor_y = start_y + adjacent_directions[direction_idx].second;
            if (in_bounds(neighbor_x, neighbor_y, board_cols, board_rows) && game_state[neighbor_y][neighbor_x].empty()) {
                int candidate_distance = opponent_distance_grid[neighbor_y][neighbor_x];
                if (candidate_distance < min_distance) min_distance = candidate_distance;
            }
            ++direction_idx;
        }

        if (min_distance == 0) return 0; // Early exit: can score in 1 move

        // --- OPTIMIZED BFS FOR RIVERS ---

        // Use a single 'seen' set
        unordered_set<uint64_t> visited_river_cells;
        
        // Use a 'fast queue' (std::vector + index) - much lower overhead
        vector<pair<int,int>> bfs_queue;
        bfs_queue.reserve(32); // Pre-allocate some space
        size_t queue_read_index = 0; 

        // 2. Seed the queue with adjacent rivers
        direction_idx = 0;
        while(direction_idx < 4){
            int neighbor_x = start_x + adjacent_directions[direction_idx].first;
            int neighbor_y = start_y + adjacent_directions[direction_idx].second;
            if (in_bounds(neighbor_x, neighbor_y, board_cols, board_rows)) {
                const auto& adjacent_cell = game_state[neighbor_y][neighbor_x];
                if (!adjacent_cell.empty() && piece_is_river(adjacent_cell)) {
                    // Add to seen *immediately* when enqueuing.
                    // .second is true if the insert was new.
                    if (visited_river_cells.insert(packXY(neighbor_x, neighbor_y)).second) { 
                        bfs_queue.push_back({neighbor_x, neighbor_y});
                    }
                }
            }
            ++direction_idx;
        }

        // 3. Run the fast BFS
        while (queue_read_index < bfs_queue.size()) {
            auto [river_x, river_y] = bfs_queue[queue_read_index++]; // Fast "dequeue"
            
            const auto& river_piece = game_state[river_y][river_x];
            // We know river_piece is a river and not empty because we only add rivers
            
            // --- CRITICAL OPTIMIZATION: No strings! ---
            // Use the raw integer orientation code. 1=horizontal, 2=vertical
            const uint8_t orientation_code = river_piece.orientation; 

            int branch_direction = 0;
            while (branch_direction < 2){
                // --- CRITICAL OPTIMIZATION: Compare integers, not strings ---
                int flow_delta_x, flow_delta_y;
                if (orientation_code == 1) {
                    if (branch_direction == 0) {
                        flow_delta_x = 1;
                    } else {
                        flow_delta_x = -1;
                    }
                    flow_delta_y = 0;
                } else {
                    flow_delta_x = 0;
                    if (branch_direction == 0) {
                        flow_delta_y = 1;
                    } else {
                        flow_delta_y = -1;
                    }
                }
                
                int current_x = river_x + flow_delta_x;
                int current_y = river_y + flow_delta_y;
                while (in_bounds(current_x, current_y, board_cols, board_rows)) {
                    const auto& current_cell = game_state[current_y][current_x];
                    if (current_cell.empty()) {
                        // This is an empty, reachable square
                        int candidate_distance = opponent_distance_grid[current_y][current_x];
                        if (candidate_distance < min_distance) { 
                            min_distance = candidate_distance; 
                            if (min_distance == 0) return 0; // Best possible, exit now
                        }
                        current_x += flow_delta_x;
                        current_y += flow_delta_y; // Continue along the river path
                        continue;
                    }
                    if (piece_is_river(current_cell)) {
                        // This is another river, add it to the queue
                        uint64_t river_key = packXY(current_x, current_y);
                        // Use .insert().second for a single atomic lookup/insert
                        if (visited_river_cells.insert(river_key).second) { 
                            bfs_queue.push_back({current_x, current_y});
                        }
                    }
                    break; // Path is blocked by a stone or end of board
                }
                ++branch_direction;
            }
        }
        return min_distance;
    }

    /*
    static int min_reachable_opp_goal_dist_from(
        const Board& board, int sx, int sy,
        const vector<vector<int>>& oppDistGrid,
        int rows, int cols, const vector<int>& score_cols)
    {
        uint64_t key = packXY(sx,sy);
        auto it = cache_min_opp_goal_dist.find(key);
        if (it!=cache_min_opp_goal_dist.end() && it->second.epoch==EPOCH) return (int)it->second.val;
        int v = compute_min_opponent_goal_distance_fast(board,sx,sy,oppDistGrid,rows,cols,score_cols);
        cache_min_opp_goal_dist[key] = {EPOCH, (double)v};
        return v;
    }
    */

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

        // call with override pointer (bypasses board copy and caching)
        return compute_network_transport_value(board, x, y, owner, dist_grid, rows, cols, score_cols, &override_p, x, y);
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
        return m == primary_killer[ply] || m == secondary_killer[ply];
    }

    static inline CompactMoveSignature compute_move_signature(const Move& m) {
        CompactMoveSignature k;
        // Optimized: Direct assignment, union handles packing
        k.fx = m.from.empty() ? 0 : m.from[0];
        k.fy = m.from.empty() ? 0 : m.from[1];
        k.tx = m.to.empty() ? 0 : m.to[0];
        k.ty = m.to.empty() ? 0 : m.to[1];
        k.px = m.pushed_to.empty() ? 0 : m.pushed_to[0];
        k.py = m.pushed_to.empty() ? 0 : m.pushed_to[1];
        
        // Optimized: Use first char comparison instead of string comparison
        char a0 = m.action[0];
        k.kind = (a0 == 'm') ? 0 : (a0 == 'p') ? 1 : (a0 == 'f') ? 2 : (a0 == 'r') ? 3 : 4;
        return k;
    }

    static inline bool same_dst(const Move& a, const Move& b) {
        // Optimized: Check action with char comparison first (fastest)
        if (a.action[0] != b.action[0]) return false;
        if (a.to != b.to) return false;
        // Only check pushed_to for push actions
        if (a.action[0] == 'p') {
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

    // Inlined river lane potential calculation for MY_SIDE
    double my_corr = 0.0;
    {
        int row_iter = 0;
        while (row_iter < rows) {
            int col_iter = 0;
            while (col_iter < cols) {
                const auto& cell_piece = board[row_iter][col_iter];
                if (!cell_piece.empty() && piece_owner(cell_piece) == MY_SIDE && piece_is_river(cell_piece)) {
                    // Inlined river_lane_gain_from_cell logic with renamed variables
                    double lane_value = 0.0;
                    {
                        // Check if player is circle
                        bool player_is_circle = (MY_SIDE[0] == 'c');
                        
                        // Compute cache key
                        uint64_t cache_key = (packXY(col_iter, row_iter) ^ (player_is_circle ? 0x9e3779b97f4a7c15ULL : 0x85ebca6bUL));
                        
                        // Select appropriate cache
                        auto& lane_cache = player_is_circle ? cache_lane_gain_circle : cache_lane_gain_square;
                        
                        auto cache_iter = lane_cache.find(cache_key);
                        if (cache_iter != lane_cache.end() && cache_iter->second.epoch == EPOCH) {
                            lane_value = cache_iter->second.val;
                        } else {
                            lane_value = compute_network_transport_value(board, col_iter, row_iter, MY_SIDE, my_dist_grid, rows, cols, score_cols, nullptr, -1, -1);
                            lane_cache[cache_key] = {EPOCH, lane_value};
                        }
                    }
                    my_corr += lane_value;
                }
                col_iter++;
            }
            row_iter++;
        }
    }
    
    // Inlined river lane potential calculation for OPP_SIDE
    double op_corr = 0.0;
    {
        int grid_row = 0;
        while (grid_row < rows) {
            int grid_col = 0;
            while (grid_col < cols) {
                const auto& tile_piece = board[grid_row][grid_col];
                if (!tile_piece.empty() && piece_owner(tile_piece) == OPP_SIDE && piece_is_river(tile_piece)) {
                    // Inlined river_lane_gain_from_cell logic with renamed variables
                    double network_score = 0.0;
                    {
                        // Check if opponent is circle
                        bool opponent_is_circle = (OPP_SIDE[0] == 'c');
                        
                        // Compute cache lookup key
                        uint64_t lookup_key = (packXY(grid_col, grid_row) ^ (opponent_is_circle ? 0x9e3779b97f4a7c15ULL : 0x85ebca6bUL));
                        
                        // Select cache based on opponent side
                        auto& transport_cache = opponent_is_circle ? cache_lane_gain_circle : cache_lane_gain_square;
                        
                        auto cache_lookup = transport_cache.find(lookup_key);
                        if (cache_lookup != transport_cache.end() && cache_lookup->second.epoch == EPOCH) {
                            network_score = cache_lookup->second.val;
                        } else {
                            network_score = compute_network_transport_value(board, grid_col, grid_row, OPP_SIDE, opp_dist_grid, rows, cols, score_cols, nullptr, -1, -1);
                            transport_cache[lookup_key] = {EPOCH, network_score};
                        }
                    }
                    op_corr += network_score;
                }
                grid_col++;
            }
            grid_row++;
        }
    }
    
    double corridor_term = (my_corr - op_corr) * W.river_corridor;
    double opp_path_risk_sum = 0.0;
    for (const auto& pr : opp_pieces) {
        if (!piece_is_stone(pr.second)) continue;
        int sx = pr.first.first, sy = pr.first.second;
        // Inlined min_reachable_opp_goal_dist_from with caching
        int md;
        {
            uint64_t key = packXY(sx,sy);
            auto it = cache_min_opp_goal_dist.find(key);
            if (it!=cache_min_opp_goal_dist.end() && it->second.epoch==EPOCH) {
                md = (int)it->second.val;
            } else {
                md = compute_min_opponent_goal_distance_fast(board,sx,sy,opp_dist_grid,rows,cols,score_cols);
                cache_min_opp_goal_dist[key] = {EPOCH, (double)md};
            }
        }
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
    
    auto end_time = chrono::high_resolution_clock::now();
    this->time_in_evaluate_ms += (end_time - start_time);
    
    return (my_done * W.my_done) + (opp_scored * W.opp_done) + offensive_score +
           defensive_score + corridor_term + beam_term + feeder_term +
           stage_term + edge_term - opp_path_penalty - opp_doorstep_penalty;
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
            return val;
        } else {
            const uint8_t ori = p.orientation;
            double old_lane = ori == 0 ? 0.0 : hypothetical_river_lane_gain_here(board, x, y, owner, ori, my_dist_grid, rows, cols, score_cols);
            return my_gradient[y][x] * Wt.flip_to_stone_value - 0.5 * old_lane;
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
        for(int i=0; i<MAX_PLY; ++i) primary_killer[i] = secondary_killer[i] = Move{};
        for(auto& entry : move_history_table) entry.second /= 2;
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
    // ---------- IMMEDIATE-SCORE/WIN PRECHECK (ROOT ONLY) ----------
    /*
    If at the root we can *safely* increase our count of stones in the scoring band
    in one move without moving/removing any already-counted scored stones, play it.
    This is conservative: we reject any candidate that touches any currently-scored cell.
    */
    if (depth == search_depth) {
        // compute set of currently scored positions for 'owner'
        int ownRow = own_score_row(owner, rows);
        std::set<std::pair<int,int>> current_scored;
        for (int x : score_cols) {
            if (in_bounds(x, ownRow, cols, rows)) {
                const Piece &pc = board[ownRow][x];
                if (!pc.empty() && piece_owner(pc) == owner && piece_is_stone(pc)) {
                    current_scored.insert({x, ownRow});
                }
            }
        }
        int current_count = (int)current_scored.size();
        // only attempt improvement if not already full
        if (current_count < (int)score_cols.size()) {
            std::vector<std::pair<double, Move>> immediate_candidates; // (cheap_score, move)

            for (const auto &ch : cheap) {
                const Move &mv = ch.mv;
                bool preserves = true;
                int gain = 0;

                // For each scoring cell check "was" and "after"
                for (int x : score_cols) {
                    int y = ownRow;
                    bool was = current_scored.count({x,y}) > 0;
                    bool after = false;

                    // move: from -> to
                    if (mv.action == "move") {
                        int fx = mv.from.empty() ? -1 : mv.from[0];
                        int fy = mv.from.empty() ? -1 : mv.from[1];
                        int tx = mv.to.empty()   ? -1 : mv.to[0];
                        int ty = mv.to.empty()   ? -1 : mv.to[1];

                        // if we remove an existing scored piece, reject candidate
                        if (fx == x && fy == y) { preserves = false; break; }

                        if (tx == x && ty == y) {
                            // destination will contain the moved piece (owner = piece at from)
                            const Piece &p_from = board[fy][fx];
                            if (!p_from.empty() && piece_owner(p_from) == owner && piece_is_stone(p_from)) after = true;
                        } else {
                            // unchanged
                            const Piece &p = board[y][x];
                            if (!p.empty() && piece_owner(p) == owner && piece_is_stone(p)) after = true;
                        }
                    }

                    // push: from pushes to -> pushed_to
                    else if (mv.action == "push") {
                        int fx = mv.from.empty() ? -1 : mv.from[0];
                        int fy = mv.from.empty() ? -1 : mv.from[1];
                        int tx = mv.to.empty()   ? -1 : mv.to[0];
                        int ty = mv.to.empty()   ? -1 : mv.to[1];
                        int px = mv.pushed_to.empty() ? -1 : mv.pushed_to[0];
                        int py = mv.pushed_to.empty() ? -1 : mv.pushed_to[1];

                        // conservative rule: if this move touches an already-scored cell -> reject
                        if ( current_scored.count({fx,fy}) || current_scored.count({tx,ty}) || current_scored.count({px,py}) ) {
                            preserves = false;
                            break;
                        }

                        // check if this move will *create* a scored stone at (x,y)
                        if (tx == x && ty == y) {
                            // after push, `to` becomes the pushing piece (orig_from).
                            const Piece &p_from = board[fy][fx];
                            // both stone pushes and river->stone flips produce a stone at 'to'
                            if (!p_from.empty() && piece_owner(p_from) == owner) {
                                // pushing piece will occupy 'to' as a stone in your implementation
                                after = true;
                            }
                        } else {
                            // unchanged
                            const Piece &p = board[y][x];
                            if (!p.empty() && piece_owner(p) == owner && piece_is_stone(p)) after = true;
                        }
                    }

                    // flip: changes a river <-> stone at from
                    else if (mv.action == "flip") {
                        int fx = mv.from.empty() ? -1 : mv.from[0];
                        int fy = mv.from.empty() ? -1 : mv.from[1];

                        if (fx == x && fy == y) {
                            const Piece &p = board[fy][fx];
                            if (!p.empty() && piece_owner(p) == owner) {
                                if (piece_is_river(p)) {
                                    // flipping a river -> stone can create a score at this cell
                                    after = true;
                                } else {
                                    // flipping a stone -> river would remove a scored stone -> reject
                                    preserves = false;
                                    break;
                                }
                            }
                        } else {
                            const Piece &p = board[y][x];
                            if (!p.empty() && piece_owner(p) == owner && piece_is_stone(p)) after = true;
                        }
                    }

                    // rotate: orientation only; stoneness/owner unchanged
                    else if (mv.action == "rotate") {
                        int fx = mv.from.empty() ? -1 : mv.from[0];
                        int fy = mv.from.empty() ? -1 : mv.from[1];
                        if (fx == x && fy == y) {
                            const Piece &p = board[fy][fx];
                            if (!p.empty() && piece_owner(p) == owner && piece_is_stone(p)) after = true;
                        } else {
                            const Piece &p = board[y][x];
                            if (!p.empty() && piece_owner(p) == owner && piece_is_stone(p)) after = true;
                        }
                    }

                    else {
                        // conservative fallback: assume unchanged
                        const Piece &p = board[y][x];
                        if (!p.empty() && piece_owner(p) == owner && piece_is_stone(p)) after = true;
                    }

                    if (was && !after) { preserves = false; break; }
                    if (!was && after) ++gain;
                } // end: for each scoring col

                if (!preserves) continue;
                if (gain > 0) immediate_candidates.emplace_back(ch.c, mv);
            } // end: for each cheap candidate

            if (!immediate_candidates.empty()) {
                // pick best cheap-score candidate, tie-break with fast_move_score
                std::sort(immediate_candidates.begin(), immediate_candidates.end(),
                        [](const std::pair<double,Move>& a, const std::pair<double,Move>& b){
                            return a.first > b.first;
                        });
                Move best = immediate_candidates.front().second;
                double best_eval = this->fast_move_score(best, board, owner, rows, cols, score_cols);
                return { best, best_eval };
            }
        } // end if (current_count < score_cols.size())
    } // end root precheck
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
        auto itA = move_history_table.find(compute_move_signature(A.mv)); if (itA != move_history_table.end()) hA = itA->second;
        auto itB = move_history_table.find(compute_move_signature(B.mv)); if (itB != move_history_table.end()) hB = itB->second;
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
            if (eval < beta) { beta = eval; this->alpha_updates++; } // (friend's code had alpha_updates here, seems like a bug, but I'll keep it)
        }
        if (alpha >= beta) {
            this->beta_cutoffs++;
            if (!same_dst(cur, primary_killer[plyIndex])) { secondary_killer[plyIndex] = primary_killer[plyIndex]; primary_killer[plyIndex] = cur; }
            move_history_table[compute_move_signature(cur)] += depth * depth;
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