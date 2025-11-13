#include "student_agent1.hpp"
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
#include <unordered_map>
#include <unordered_set>
#include <array>
#include <chrono> // For logging

// --- Namespaces ---
using namespace std;
namespace py = pybind11;

// --- Constants ---
const int BRANCHING_FACTOR_LIMIT = 200;
const double EPS = 1e-9;
const int MAX_BOARD_ROWS_SEARCH = 13;
const int MAX_BOARD_COLS_SEARCH = 12;
const int MAX_BOARD_ROWS_ZOBRIST = 17;
const int MAX_BOARD_COLS_ZOBRIST = 16;

// --- EPOCH Caching System ---
static thread_local uint64_t EPOCH = 1;
struct EpochDouble { uint64_t epoch; double val; };
static thread_local unordered_map<uint64_t, EpochDouble> cache_lane_gain_circle;
static thread_local unordered_map<uint64_t, EpochDouble> cache_lane_gain_square;
static thread_local unordered_map<uint64_t, EpochDouble> cache_min_opp_goal_dist;

// --- Played Ordering Heuristics ---
enum MoveCategory : uint8_t { PASSIVE=0, POSITIONAL=1, AGGRESSIVE=2, WINNING=3 };
static const int MAX_PLY = 128;
static Played primary_killer[MAX_PLY], secondary_killer[MAX_PLY];

// FIXED: Use bitfields to guarantee everything fits in 64 bits
struct CompactMoveSignature {
    union {
        uint64_t packed;
        struct {
            // GameBoard is 13x12, so 6 bits per coordinate (handles 0-63)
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


// ============================================================================
// CONSTRUCTOR AND MAIN ENTRY POINT
// ============================================================================

/**
 * @brief Constructor
 */
StudentAgent::StudentAgent(std::string side) 
    : MY_SIDE(std::move(side)), rng(1337)
{
    OPP_SIDE = (MY_SIDE == "circle") ? "square" : "circle";
    initialize_zobrist_table(MAX_BOARD_ROWS_ZOBRIST, MAX_BOARD_COLS_ZOBRIST);
}

/**
 * @brief Main 'choose' function (the entry point)
 */
Played StudentAgent::choose(const GameBoard& board, 
                          int rows, 
                          int cols, 
                          const std::vector<int>& score_cols, 
                          float current_player_time, 
                          float opponent_time) 
{
    // --- Reset logging variables (from friend's code) ---
    this->nodes_visited = 0; 
    this->internal_nodes_visited = 0;
    this->beta_cutoffs = 0;
    this->alpha_updates = 0;
    this->time_in_evaluate_ms = std::chrono::duration<double, std::milli>::zero();
    this->time_in_movegen_ms = std::chrono::duration<double, std::milli>::zero();
    
    // --- Clear Transposition Table for the new turn ---
    // this->transposition_table.clear();

    // 1. Initialize Heuristic Grids (if board size changed)
    if (this->distance_grid_circle.empty() || this->distance_grid_circle.size() != rows) {
        generate_distance_grids(rows, cols, score_cols);
        generate_gradient_grids(rows, cols, score_cols); 
    }

    // 2. Setup
    double time_left = (current_player_time > 0.0f) ? current_player_time : 60.0;
    int depth = 3; 
    if (time_left < 5.0) depth = 1;
    else if (time_left < 15.0) depth = 2;

    MpPosition my_pieces, opp_pieces;
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            if (!board[y][x].empty()) {
                (piece_owner(board[y][x]) == this->MY_SIDE ? my_pieces : opp_pieces)[{x, y}] = board[y][x];
            }
        }
    }
    
    uint64_t current_hash = calculate_zobrist_hash(board, rows, cols);
    game_history_hashes.insert(current_hash);
    
    // 3. Call Minimax
    GameBoard search_board = board;
    int search_depth = depth;
    auto result = this->play_moves(
        search_board, my_pieces, opp_pieces, 
        depth, this->MY_SIDE, 
        -1e18, 1e18, 
        game_history_hashes, search_depth,
        rows, cols, score_cols
    );
    Played best_move = result.first;

    
    GameBoard next_board_state = board;
    if (!best_move.action.empty()) {
        if (best_move.action == "move") {
            pair<int, int> from = {best_move.from[0], best_move.from[1]};
            pair<int, int> to   = {best_move.to[0], best_move.to[1]};
            if(in_bounds(from.first, from.second, cols, rows) && in_bounds(to.first, to.second, cols, rows)) {
                Piece piece_to_move = next_board_state[from.second][from.first];
                next_board_state[to.second][to.first] = piece_to_move;
                next_board_state[from.second][from.first].clear();
            }
        } else if (best_move.action == "push") {
            pair<int, int> from = {best_move.from[0], best_move.from[1]};
            pair<int, int> to   = {best_move.to[0],   best_move.to[1]};
            pair<int, int> pushed_to = {best_move.pushed_to[0], best_move.pushed_to[1]};
            if(in_bounds(from.first, from.second, cols, rows) && in_bounds(to.first, to.second, cols, rows) && in_bounds(pushed_to.first, pushed_to.second, cols, rows)) {
                Piece pushing_piece = next_board_state[from.second][from.first];
                Piece pushed_piece  = next_board_state[to.second][to.first];
                next_board_state[pushed_to.second][pushed_to.first] = pushed_piece;
                if (piece_is_river(pushing_piece)) {
                    pushing_piece.side = 0;          // stone
                    pushing_piece.orientation = 0;   // no orientation
                }
                next_board_state[to.second][to.first] = pushing_piece;
                next_board_state[from.second][from.first].clear();
            }
        } else if (best_move.action == "flip") {
            pair<int, int> from = {best_move.from[0], best_move.from[1]};
            if(in_bounds(from.first, from.second, cols, rows)) {
                Piece& piece_to_flip = next_board_state[from.second][from.first];
                if (piece_is_river(piece_to_flip)) {
                    piece_to_flip.side = 0;
                    piece_to_flip.orientation = 0;
                } else {
                    piece_to_flip.side = 1;
                    piece_to_flip.orientation = best_move.orientation;
                }
            }
        } else if (best_move.action == "rotate") {
            pair<int, int> from = {best_move.from[0], best_move.from[1]};
            if(in_bounds(from.first, from.second, cols, rows)) {
                next_board_state[from.second][from.first].orientation = best_move.orientation;
            }
        }
    }

    uint64_t next_hash = calculate_zobrist_hash(next_board_state, rows, cols);
    game_history_hashes.insert(next_hash);
    
    return best_move;
}

// ============================================================================
// ZOBRIST HASHING IMPLEMENTATION
// ============================================================================

int StudentAgent::get_piece_index(const Piece& piece) {
    // mapping to 6 piece types used for zobrist:
    // 0: circle stone
    // 1: circle river horizontal (or river w/ default horizontal)
    // 2: circle river vertical
    // 3: square stone
    // 4: square river horizontal
    // 5: square river vertical
    if (piece.owner == 1) { // circle
        if (piece.side == 0) return 0; // stone
        if (piece.orientation == 2) return 2; // vertical
        return 1; // horizontal (or default)
    } else if (piece.owner == 2) { // square
        if (piece.side == 0) return 3;
        if (piece.orientation == 2) return 5;
        return 4;
    }
    // empty or unknown -> return a safe index (shouldn't be used)
    return 0;
}

void StudentAgent::initialize_zobrist_table(int max_rows, int max_cols) {
    const int total_positions = max_rows * max_cols;
    const int piece_type_count = 6;
    
    // Pre-allocate entire table at once (more cache-friendly)
    zobrist_table.assign(total_positions, std::vector<uint64_t>(piece_type_count));
    
    // Use single loop with pointer arithmetic for better performance
    int position_idx = 0;
    const int total_entries = total_positions * piece_type_count;
    
    while (position_idx < total_positions) {
        int piece_type_idx = 0;
        while (piece_type_idx < piece_type_count) {
            zobrist_table[position_idx][piece_type_idx] = rng();
            ++piece_type_idx;
        }
        ++position_idx;
    }
}

uint64_t StudentAgent::calculate_zobrist_hash(const GameBoard& board, int rows, int cols) {
    uint64_t hash_value = 0;
    
    // OPTIMIZATION 1: Use single loop with direct array access
    int row_idx = 0;
    const int table_size = static_cast<int>(zobrist_table.size());
    
    while (row_idx < rows) {
        int col_idx = 0;
        while (col_idx < cols) {
            const Piece& current_piece = board[row_idx][col_idx];
            
            // OPTIMIZATION 2: Early skip for empty cells
            if (current_piece.owner != 0) {
                int position_index = row_idx * cols + col_idx;
                
                // OPTIMIZATION 3: Bounds check only when needed
                if (position_index < table_size) {
                    // OPTIMIZATION 4: Inline piece index calculation (avoid function call)
                    // Formula: owner*3 + side*2 + orientation_normalized
                    // This replaces get_piece_index() call
                    int piece_idx = (current_piece.owner - 1) * 3;
                    if (current_piece.side == 1) {
                        // River piece
                        piece_idx += (current_piece.orientation == 1) ? 1 : 2;
                    }
                    // Stone pieces: piece_idx stays at (owner-1)*3 + 0
                    
                    hash_value ^= zobrist_table[position_index][piece_idx];
                }
            }
            ++col_idx;
        }
        ++row_idx;
    }
    
    return hash_value;
}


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
        const GameBoard& game_board, int start_x, int start_y, const std::string& player_side,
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

    static int compute_min_opponent_goal_distance_fast(
        const GameBoard& game_state, int start_x, int start_y,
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

    static double compute_hypothetical_transport_gain(const GameBoard& game_board,
        int pos_x, int pos_y, const std::string& player_side, const std::uint8_t& river_direction,
        const std::vector<std::vector<int>>& distance_matrix,
        int board_rows, int board_cols, const std::vector<int>& scoring_columns)
    {
        if (river_direction == 0 || !in_bounds(pos_x, pos_y, board_cols, board_rows)) return 0.0;

        // --- OPTIMIZATION: Set piece members directly ---
        Piece simulated_piece;
        // Fast string-to-code conversion using first character
        simulated_piece.owner = (player_side[0] == 'c' ? 1 : 2);
        // Direct assignment for "river" (side=1)
        simulated_piece.side = 1;
        // Direct assignment for orientation
        simulated_piece.orientation = river_direction;
        // --- End Optimization ---

        // call with override pointer (bypasses board copy and caching)
        return compute_network_transport_value(game_board, pos_x, pos_y, player_side, distance_matrix, board_rows, board_cols, scoring_columns, &simulated_piece, pos_x, pos_y);
    }

    /*
    static bool opp_horiz_beam_targets_cell(const GameBoard& board,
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
    */

    static inline MoveCategory determine_action_priority(const Played& action, const string& player_side, int board_rows, const vector<int>& scoring_columns)
    {
        // Optimized: Use first char comparison
        char action_type = action.action[0];
        
        if (action_type == 'm') {
            if (is_my_score_cell(action.to[0], action.to[1], player_side, board_rows, scoring_columns)) {
                return WINNING;
            }
            return PASSIVE;
        }
        
        if (action_type == 'p') {
            return AGGRESSIVE;
        }
        
        if (action_type == 'f' || action_type == 'r') {
            return POSITIONAL;
        }
        
        return PASSIVE;
    }

    static inline bool check_killer_heuristic(int search_depth, const Played& action) {
        if (search_depth < 0 || search_depth >= MAX_PLY) {
            return false;
        }
        bool matches_primary = (action == primary_killer[search_depth]);
        bool matches_secondary = (action == secondary_killer[search_depth]);
        return matches_primary || matches_secondary;
    }

    static inline CompactMoveSignature generate_compact_hash(const Played& action) {
        CompactMoveSignature hash_key;
        // Optimized: Direct assignment with ternary for empty check
        bool has_from = !action.from.empty();
        bool has_to = !action.to.empty();
        bool has_pushed = !action.pushed_to.empty();
        
        hash_key.fx = has_from ? action.from[0] : 0;
        hash_key.fy = has_from ? action.from[1] : 0;
        hash_key.tx = has_to ? action.to[0] : 0;
        hash_key.ty = has_to ? action.to[1] : 0;
        hash_key.px = has_pushed ? action.pushed_to[0] : 0;
        hash_key.py = has_pushed ? action.pushed_to[1] : 0;
        
        // Optimized: Single char lookup instead of string comparison
        char first_char = action.action[0];
        if (first_char == 'm') {
            hash_key.kind = 0;
        } else if (first_char == 'p') {
            hash_key.kind = 1;
        } else if (first_char == 'f') {
            hash_key.kind = 2;
        } else if (first_char == 'r') {
            hash_key.kind = 3;
        } else {
            hash_key.kind = 4;
        }
        
        return hash_key;
    }

    static inline bool match_destination(const Played& first_action, const Played& second_action) {
        // Optimized: Check action type first (fastest comparison)
        if (first_action.action[0] != second_action.action[0]) {
            return false;
        }
        
        if (first_action.to != second_action.to) {
            return false;
        }
        
        // Only check pushed_to for push actions
        if (first_action.action[0] == 'p') {
            return first_action.pushed_to == second_action.pushed_to;
        }
        
        return true;
    }
    
    struct RankedAction { 
        double eval_score; 
        MoveCategory priority_class; 
        Played action_move; 
        int history_score; // OPTIMIZATION: Cached history score
    };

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
 * @brief Store a position evaluation result in the transposition table
 * 
 * Creates and stores a transposition table entry with the appropriate bound type
 * based on alpha-beta search window results.
 * 
 * @param position_hash Zobrist hash of the current board position
 * @param position_score Evaluated score for this position
 * @param search_depth Remaining search depth when this position was evaluated
 * @param optimal_move Best move found at this position
 * @param original_alpha Alpha value at start of this node's search
 * @param current_beta Beta value (potentially updated during search)
 */
void StudentAgent::store_transposition_entry(
    uint64_t position_hash,
    double position_score,
    int search_depth,
    const Played& optimal_move,
    double original_alpha,
    double current_beta)
{
    TranspositionTble table_entry;
    table_entry.score = position_score;
    table_entry.depth = search_depth;
    table_entry.best_move = optimal_move;
    
    // Determine node type based on final score relative to search window
    if (position_score <= original_alpha) {
        // Score failed low - this is an upper bound
        table_entry.type = UPPER_BOUND;
    } else if (position_score >= current_beta) {
        // Score failed high - this is a lower bound
        table_entry.type = LOWER_BOUND;
    } else {
        // Score is within window - this is an exact score
        table_entry.type = EXACT;
    }
    
    this->transposition_table[position_hash] = table_entry;
}

/**
 * @brief Evaluate a single move by applying it, evaluating the position, and undoing it
 * 
 * This helper applies a move to the board, evaluates the resulting position,
 * and then restores the board to its original state. Used for tie-breaking
 * between equally-scored moves.
 * 
 * @return Evaluation score of the position after applying the move
 */
double StudentAgent::evaluate_move_on_board(
    const Played& candidate_move,
    GameBoard& game_board,
    MpPosition& current_player_pieces,
    MpPosition& opposing_player_pieces,
    MpPosition& allied_pieces,
    MpPosition& enemy_pieces,
    const string& active_player,
    int board_rows,
    int board_cols,
    const vector<int>& scoring_columns)
{
    double position_score = 0.0;
    
    char move_type = candidate_move.action[0];
    
    if (move_type == 'm') {  // "move"
        pair<int, int> source_pos = {candidate_move.from[0], candidate_move.from[1]};
        pair<int, int> target_pos = {candidate_move.to[0], candidate_move.to[1]};
        Piece moving_piece = game_board[source_pos.second][source_pos.first];
        
        // Apply move
        game_board[target_pos.second][target_pos.first] = moving_piece;
        game_board[source_pos.second][source_pos.first].clear();
        current_player_pieces.erase(source_pos);
        current_player_pieces[target_pos] = moving_piece;
        
        // Evaluate
        position_score = evaluate(game_board, allied_pieces, enemy_pieces, board_rows, board_cols, scoring_columns);
        
        // Undo move
        current_player_pieces.erase(target_pos);
        current_player_pieces[source_pos] = moving_piece;
        game_board[source_pos.second][source_pos.first] = moving_piece;
        game_board[target_pos.second][target_pos.first].clear();
    }
    else if (move_type == 'p') {  // "push"
        pair<int, int> pusher_start = {candidate_move.from[0], candidate_move.from[1]};
        pair<int, int> pusher_end = {candidate_move.to[0], candidate_move.to[1]};
        pair<int, int> pushed_final = {candidate_move.pushed_to[0], candidate_move.pushed_to[1]};
        
        Piece pusher_piece = game_board[pusher_start.second][pusher_start.first];
        Piece pushed_piece = game_board[pusher_end.second][pusher_end.first];
        
        MpPosition* affected_pieces_map;
        if (piece_owner(pushed_piece) == active_player) {
            affected_pieces_map = &current_player_pieces;
        } else {
            affected_pieces_map = &opposing_player_pieces;
        }
        
        if (piece_is_stone(pusher_piece)) {
            // Stone-on-stone push
            game_board[pushed_final.second][pushed_final.first] = pushed_piece;
            game_board[pusher_end.second][pusher_end.first] = pusher_piece;
            game_board[pusher_start.second][pusher_start.first].clear();
            current_player_pieces.erase(pusher_start);
            affected_pieces_map->erase(pusher_end);
            current_player_pieces[pusher_end] = pusher_piece;
            (*affected_pieces_map)[pushed_final] = pushed_piece;
            
            position_score = evaluate(game_board, allied_pieces, enemy_pieces, board_rows, board_cols, scoring_columns);
            
            // Undo
            affected_pieces_map->erase(pushed_final);
            current_player_pieces.erase(pusher_end);
            (*affected_pieces_map)[pusher_end] = pushed_piece;
            current_player_pieces[pusher_start] = pusher_piece;
            game_board[pusher_start.second][pusher_start.first] = pusher_piece;
            game_board[pusher_end.second][pusher_end.first] = pushed_piece;
            game_board[pushed_final.second][pushed_final.first].clear();
        } else {
            // River push (flips to stone)
            Piece transformed_piece = pusher_piece;
            transformed_piece.side = 0;
            transformed_piece.orientation = 0;
            
            game_board[pushed_final.second][pushed_final.first] = pushed_piece;
            game_board[pusher_end.second][pusher_end.first] = transformed_piece;
            game_board[pusher_start.second][pusher_start.first].clear();
            current_player_pieces.erase(pusher_start);
            affected_pieces_map->erase(pusher_end);
            current_player_pieces[pusher_end] = transformed_piece;
            (*affected_pieces_map)[pushed_final] = pushed_piece;
            
            position_score = evaluate(game_board, allied_pieces, enemy_pieces, board_rows, board_cols, scoring_columns);
            
            // Undo
            affected_pieces_map->erase(pushed_final);
            current_player_pieces.erase(pusher_end);
            (*affected_pieces_map)[pusher_end] = pushed_piece;
            current_player_pieces[pusher_start] = pusher_piece;
            game_board[pusher_start.second][pusher_start.first] = pusher_piece;
            game_board[pusher_end.second][pusher_end.first] = pushed_piece;
            game_board[pushed_final.second][pushed_final.first].clear();
        }
    }
    else if (move_type == 'f') {  // "flip"
        pair<int, int> flip_pos = {candidate_move.from[0], candidate_move.from[1]};
        Piece original_piece = game_board[flip_pos.second][flip_pos.first];
        Piece flipped_piece = original_piece;
        
        if (piece_is_river(original_piece)) {
            flipped_piece.side = 0;
            flipped_piece.orientation = 0;
        } else {
            flipped_piece.orientation = candidate_move.orientation;
            flipped_piece.side = 1;
        }
        
        game_board[flip_pos.second][flip_pos.first] = flipped_piece;
        current_player_pieces[flip_pos] = flipped_piece;
        
        position_score = evaluate(game_board, allied_pieces, enemy_pieces, board_rows, board_cols, scoring_columns);
        
        // Undo
        game_board[flip_pos.second][flip_pos.first] = original_piece;
        current_player_pieces[flip_pos] = original_piece;
    }
    else if (move_type == 'r') {  // "rotate"
        pair<int, int> rotate_pos = {candidate_move.from[0], candidate_move.from[1]};
        Piece original_piece = game_board[rotate_pos.second][rotate_pos.first];
        Piece rotated_piece = original_piece;
        rotated_piece.orientation = candidate_move.orientation;
        
        game_board[rotate_pos.second][rotate_pos.first] = rotated_piece;
        current_player_pieces[rotate_pos] = rotated_piece;
        
        position_score = evaluate(game_board, allied_pieces, enemy_pieces, board_rows, board_cols, scoring_columns);
        
        // Undo
        game_board[rotate_pos.second][rotate_pos.first] = original_piece;
        current_player_pieces[rotate_pos] = original_piece;
    }
    
    return position_score;
}

/**
 * @brief Select the best move from a list of equally-scored candidates
 * 
 * When multiple moves have the same minimax score, this function breaks the tie
 * by evaluating each move's resulting position using the full evaluation function.
 * Returns the move that leads to the best/worst position (depending on player).
 * 
 * @param tied_moves Vector of moves with equal minimax scores
 * @return The move with the best static evaluation
 */
Played StudentAgent::select_best_from_tied_moves(
    const vector<Played>& tied_moves,
    GameBoard& game_board,
    MpPosition& current_player_pieces,
    MpPosition& opposing_player_pieces,
    MpPosition& allied_pieces,
    MpPosition& enemy_pieces,
    const string& active_player,
    int board_rows,
    int board_cols,
    const vector<int>& scoring_columns)
{
    // Handle single move case
    if (tied_moves.size() == 1) {
        return tied_moves[0];
    }
    
    // Initialize best score based on player perspective
    double optimal_score;
    if (active_player == MY_SIDE) {
        optimal_score = -numeric_limits<double>::infinity();
    } else {
        optimal_score = numeric_limits<double>::infinity();
    }
    
    Played optimal_move = tied_moves[0];
    
    // Evaluate each tied move
    int move_index = 0;
    while (move_index < tied_moves.size()) {
        const Played& current_move = tied_moves[move_index];
        
        double move_score = evaluate_move_on_board(
            current_move,
            game_board,
            current_player_pieces,
            opposing_player_pieces,
            allied_pieces,
            enemy_pieces,
            active_player,
            board_rows,
            board_cols,
            scoring_columns
        );
        
        // Update best move based on player perspective
        bool is_better;
        if (active_player == MY_SIDE) {
            is_better = (move_score > optimal_score);
        } else {
            is_better = (move_score < optimal_score);
        }
        
        if (is_better) {
            optimal_score = move_score;
            optimal_move = current_move;
        }
        
        ++move_index;
    }
    
    return optimal_move;
}


/**
 * @brief UPDATED 'evaluate' function
 */
double StudentAgent::evaluate(vector<vector<Piece>>& board,
                              MpPosition& my_pieces,
                              MpPosition& opp_pieces,
                              int rows, int cols, const vector<int>& score_cols)
{
    auto start_time = chrono::high_resolution_clock::now(); // For logging

    // --- Determine owner codes based on player side ---
    uint8_t allied_player_code;
    uint8_t enemy_player_code;
    if (MY_SIDE[0] == 'c') {  // Check first character: 'c' for circle
        allied_player_code = 1;
    } else {
        allied_player_code = 2;
    }
    if (OPP_SIDE[0] == 'c') {
        enemy_player_code = 1;
    } else {
        enemy_player_code = 2;
    }

    // --- Select appropriate distance grids and gradients ---
    const vector<vector<int>>* allied_distance_map;
    const vector<vector<int>>* enemy_distance_map;
    const vector<vector<double>>* allied_gradient_map;
    if (MY_SIDE[0] == 'c') {
        allied_distance_map = &(this->distance_grid_circle);
        enemy_distance_map = &(this->distance_grid_square);
        allied_gradient_map = &(this->gradient_circle);
    } else {
        allied_distance_map = &(this->distance_grid_square);
        enemy_distance_map = &(this->distance_grid_circle);
        allied_gradient_map = &(this->gradient_square);
    }

    const int midline_separation_row = rows / 2;
    double attack_evaluation = 0.0;
    double defense_evaluation = 0.0;
    int forward_unit_count = 0;
    int completed_allied_stones = 0;
    int completed_enemy_stones = 0;
    int nearest_attacker_range = 1000;
    double total_attacker_range = 0.0;
    vector<pair<int, int>> allied_piece_coordinates;
    allied_piece_coordinates.reserve(my_pieces.size());
    
    // Collect all allied piece positions using while loop
    int piece_index = 0;
    int total_allied_pieces = my_pieces.size();
    {
        auto piece_iter = my_pieces.begin();
        while (piece_index < total_allied_pieces) {
            allied_piece_coordinates.push_back(piece_iter->first);
            ++piece_iter;
            ++piece_index;
        }
    }
    
    // Lambda to determine rearmost pieces based on player side
    auto compare_rearmost_position = [&](const auto& coord_a, const auto& coord_b) {
        bool result;
        if (MY_SIDE[0] == 'c') {
            result = (coord_a.second > coord_b.second);
        } else {
            result = (coord_a.second < coord_b.second);
        }
        return result;
    };
    
    size_t defensive_unit_count;
    if (allied_piece_coordinates.size() < 4) {
        defensive_unit_count = allied_piece_coordinates.size();
    } else {
        defensive_unit_count = 4;
    }
    
    if (!allied_piece_coordinates.empty()) {
        partial_sort(allied_piece_coordinates.begin(), 
                    allied_piece_coordinates.begin() + defensive_unit_count, 
                    allied_piece_coordinates.end(), 
                    compare_rearmost_position);
    }
    
    set<pair<int,int>> rearguard_positions(allied_piece_coordinates.begin(), 
                                           allied_piece_coordinates.begin() + defensive_unit_count);
    const vector<pair<int, int>> cardinal_offsets = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};

    // Create references for compatibility with existing code
    const uint8_t& my_owner_code = allied_player_code;
    const uint8_t& opp_owner_code = enemy_player_code;
    const auto& my_dist_grid = *allied_distance_map;
    const auto& opp_dist_grid = *enemy_distance_map;
    const auto& my_gradient = *allied_gradient_map;
    const auto& defender_positions = rearguard_positions;
    const auto& ADJ_DIRS = cardinal_offsets;
    double& offensive_score = attack_evaluation;
    double& defensive_score = defense_evaluation;
    int& attacker_count = forward_unit_count;
    int& my_done = completed_allied_stones;
    int& opp_scored = completed_enemy_stones;
    int& min_attacker_dist = nearest_attacker_range;
    double& sum_attacker_dist = total_attacker_range;

    // Process each allied piece for scoring and positioning
    {
        auto unit_iter = my_pieces.begin();
        auto unit_end = my_pieces.end();
        while (unit_iter != unit_end) {
            const auto& current_position = unit_iter->first;
            const auto& current_piece = unit_iter->second;
            const int pos_x = current_position.first;
            const int pos_y = current_position.second;
            
            // Direct check: is_my_score_cell + piece_is_stone
            int allied_goal_row;
            if (allied_player_code == 1) {
                allied_goal_row = rows - 3;
            } else {
                allied_goal_row = 2;
            }
            
            bool position_in_scoring_column = false;
            int scoring_col_index = 0;
            while (scoring_col_index < score_cols.size()) {
                if (score_cols[scoring_col_index] == pos_x) {
                    position_in_scoring_column = true;
                    break;
                }
                ++scoring_col_index;
            }
            
            if (pos_y == allied_goal_row && position_in_scoring_column && current_piece.side == 0) {
                completed_allied_stones++;
            }
            
            if (rearguard_positions.count(current_position)) {
                if (current_piece.side == 1) {
                    defense_evaluation += 3.0;
                }
                
                bool mispositioned_defender;
                if (MY_SIDE[0] == 'c') {
                    mispositioned_defender = (pos_y < midline_separation_row);
                } else {
                    mispositioned_defender = (pos_y > midline_separation_row);
                }
                
                if (mispositioned_defender) {
                    defense_evaluation -= 6.0;
                }
            } else {
                forward_unit_count++;
                int distance_to_goal = (*allied_distance_map)[pos_y][pos_x];
                if (distance_to_goal < nearest_attacker_range) {
                    nearest_attacker_range = distance_to_goal;
                }
                total_attacker_range += distance_to_goal;
                
                // Weight: Adjacency bonuses for attacking pieces
                const double PENALTY_adjacent_allied_stone = -12.0;  // Penalty for friendly stones blocking attackers
                const double PENALTY_adjacent_enemy_stone = -8.0;  // Penalty for enemy stones obstructing movement
                const double BONUS_adjacent_allied_river = 4.0;      // Bonus for friendly rivers aiding transport
                const double PENALTY_adjacent_enemy_river = -4.0;  // Penalty for enemy rivers blocking paths
                
                int direction_index = 0;
                while (direction_index < 4) {
                    int neighbor_x = pos_x + cardinal_offsets[direction_index].first;
                    int neighbor_y = pos_y + cardinal_offsets[direction_index].second;
                    if (in_bounds(neighbor_x, neighbor_y, cols, rows) && !board[neighbor_y][neighbor_x].empty()) {
                        const auto& neighbor_piece = board[neighbor_y][neighbor_x];
                        bool is_allied;
                        if (neighbor_piece.owner == allied_player_code) {
                            is_allied = true;
                        } else {
                            is_allied = false;
                        }
                        
                        if (is_allied) {
                            if (neighbor_piece.side == 0) {
                                attack_evaluation += PENALTY_adjacent_allied_stone;
                            } else {
                                attack_evaluation += BONUS_adjacent_allied_river;
                            }
                        } else {
                            if (neighbor_piece.side == 0) {
                                attack_evaluation += PENALTY_adjacent_enemy_stone;
                            } else {
                                attack_evaluation += PENALTY_adjacent_enemy_river;
                            }
                        }
                    }
                    ++direction_index;
                }
                
                // Weight: Gradient field positional advantage for attackers
                const double MULTIPLIER_gradient_positioning = 2.0;  // Bonus for pieces in favorable gradient positions
                attack_evaluation += (*allied_gradient_map)[pos_y][pos_x] * MULTIPLIER_gradient_positioning;
            }
            ++unit_iter;
        }
    }
    
    if (forward_unit_count > 0) {
        // Weight: Distance-based offensive pressure
        const double PENALTY_minimum_forward_distance = -20.0;  // Penalty proportional to minimum attacker distance
        const double PENALTY_average_forward_distance = -15.0;  // Penalty proportional to average attacker distance
        attack_evaluation += nearest_attacker_range * PENALTY_minimum_forward_distance;
        
        int denominator;
        if (forward_unit_count > 1) {
            denominator = forward_unit_count;
        } else {
            denominator = 1;
        }
        attack_evaluation += (total_attacker_range / denominator) * PENALTY_average_forward_distance;
    }
    
    // === DEFENSIVE EVALUATION: Lane Blocking & Goal Protection ===
    int lane_blocking_units = 0;
    int center_lane_blockers = 0;
    {
        auto defensive_piece_iter = my_pieces.begin();
        auto defensive_piece_end = my_pieces.end();
        while (defensive_piece_iter != defensive_piece_end) {
            int unit_x = defensive_piece_iter->first.first;
            int unit_y = defensive_piece_iter->first.second;
            
            // Direct checks: is_in_score_cols_anon, in_goal_band_for_me, piece_is_stone
            bool in_scoring_column = false;
            int col_check_index = 0;
            while (col_check_index < score_cols.size()) {
                if (score_cols[col_check_index] == unit_x) {
                    in_scoring_column = true;
                    break;
                }
                ++col_check_index;
            }
            
            int defensive_goal_row;
            if (allied_player_code == 1) {
                defensive_goal_row = rows - 3;
            } else {
                defensive_goal_row = 2;
            }
            
            if (in_scoring_column && unit_y == defensive_goal_row && defensive_piece_iter->second.side == 0) {
                lane_blocking_units++;
                if (is_center_cols(unit_x, score_cols)) {
                    center_lane_blockers++;
                }
            }
            ++defensive_piece_iter;
        }
    }
    
    // Weight: Lane defense and centerline control
    const int CAP_blocking_pieces = 3;               // Cap on number of counted blocking pieces
    const double REWARD_each_lane_blocker = 250.0;      // Reward for each stone blocking scoring lanes
    const double BONUS_centerline_blocking = 50.0; // Extra bonus for center lane blockers
    
    if (lane_blocking_units > CAP_blocking_pieces) {
        lane_blocking_units = CAP_blocking_pieces;
    }
    defense_evaluation += lane_blocking_units * REWARD_each_lane_blocker;
    defense_evaluation += center_lane_blockers * BONUS_centerline_blocking;
    
    {
        int gy = own_score_row(MY_SIDE, rows);
        int key_row = (MY_SIDE == "circle") ? gy + 1 : gy - 1;
        int empties = 0;
        for (int x : score_cols) {
            if (in_bounds(x, key_row, cols, rows) && (board[key_row][x].empty() || board[key_row][x].owner != my_owner_code)) empties++;
        }
        
        // Weight: Penalty for gaps in defensive line
        const double WEIGHT_defensive_gap_penalty = -150.0;  // Penalty for each empty cell in key defensive row
        if (empties > 1) defensive_score += (empties - 1) * WEIGHT_defensive_gap_penalty;
    }
    
    // Weight: Overall defensive posture multiplier
    const double MULTIPLIER_defensive_stance = 20.0;  // Global multiplier for all defensive contributions
    defensive_score *= MULTIPLIER_defensive_stance;
    
    for (const auto& pr : opp_pieces) {
        int ex = pr.first.first, ey = pr.first.second;
        // Direct check: is_opponent_score_cell
        const int opp_score_row = (opp_owner_code == 1) ? (rows - 3) : 2;
        const bool in_score_col = (find(score_cols.begin(), score_cols.end(), ex) != score_cols.end());
        if (ey == opp_score_row && in_score_col) opp_scored++;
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
                if (!cell_piece.empty() && cell_piece.owner == my_owner_code && cell_piece.side == 1) {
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
                if (!tile_piece.empty() && tile_piece.owner == opp_owner_code && tile_piece.side == 1) {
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
    
    // === RIVER NETWORK EVALUATION ===
    // Weight: River transport corridor advantage
    const double WEIGHT_transport_network_value = 12.0;  // Bonus for superior river network connectivity
    double corridor_term = (my_corr - op_corr) * WEIGHT_transport_network_value;
    
    // === OPPONENT THREAT ASSESSMENT ===
    double opp_path_risk_sum = 0.0;
    for (const auto& pr : opp_pieces) {
        if (pr.second.side != 0) continue;  // Direct check: piece_is_stone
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
    
    // Weight: Opponent threat urgency based on goal proximity
    const double WEIGHT_opponent_proximity_threat = 2200.0;  // High penalty for opponents close to scoring
    double opp_path_penalty = WEIGHT_opponent_proximity_threat * opp_path_risk_sum;
    
    // === DOORSTEP THREAT EVALUATION ===
    auto doorstep_threat = [&](const MpPosition& opp) {
        int oppRow = opp_score_row(MY_SIDE, rows);
        int count_center = 0, count_edge = 0;
        int sc_start = score_cols.front(); int sc_end = score_cols.back();
        for (const auto& pr : opp) {
            if (pr.second.side != 0) continue;  // Direct check: piece_is_stone
            int x = pr.first.first, y = pr.first.second;
            if (abs(y - oppRow) != 1) continue;
            if (x < sc_start - 1 || x > sc_end + 1) continue;
            int bx = x, by = oppRow;
            bool front_ok = false;
            if (in_bounds(bx,by,cols,rows)) {
                const auto& cell = board[by][bx];
                if (cell.empty()) front_ok = true;
                else if (cell.owner == my_owner_code && cell.side == 0) front_ok = true;  // Direct checks
            }
            if (!front_ok) continue;
            if (is_in_score_cols_anon(x, score_cols)) count_center++;
            else count_edge++;
        }
        
        // Weight: Critical threat from pieces one row away from scoring
        const double WEIGHT_imminent_scoring_threat = 30000.0;  // Massive penalty for opponent pieces at doorstep
        const double RATIO_edge_threat_discount = 0.6;          // Edge threats count less than center threats
        return WEIGHT_imminent_scoring_threat * (count_center + RATIO_edge_threat_discount * count_edge);
    };
    double opp_doorstep_penalty = doorstep_threat(opp_pieces);

    // === HORIZONTAL RIVER BEAM ANALYSIS ===
    // Inlined beam stats calculation for my side with renamed variables
    int my_horizontal_river_count = 0, my_edge_adjacent_rivers = 0, my_consecutive_rivers = 0, my_perimeter_pieces = 0;
    {
        const bool owner_is_circle = (my_owner_code == 1);
        int scan_row_start, scan_row_end;
        if (owner_is_circle) {
            scan_row_start = rows / 2 + 1;
            scan_row_end = rows - 1;
        } else {
            scan_row_start = 0;
            scan_row_end = rows / 2 - 1;
        }
        int opponent_scoring_row = owner_is_circle ? (rows - 3) : 2;
        auto cell_on_border = [&](int pos_x, int pos_y){ return (pos_x==0 || pos_y==0 || pos_x==cols-1 || pos_y==rows-1); };
        int scoring_col_min = score_cols.front(); 
        int scoring_col_max = score_cols.back();
        auto near_scoring_edge = [&](int pos_x){ return (pos_x==scoring_col_min-1 || pos_x==scoring_col_min || pos_x==scoring_col_max || pos_x==scoring_col_max+1); };
        
        int row_iter = 0;
        while (row_iter < rows) {
            int col_iter = 0;
            while (col_iter < cols) {
                const auto& current_piece = board[row_iter][col_iter];
                if (current_piece.owner != my_owner_code) {
                    col_iter++;
                    continue; 
                }
                if (cell_on_border(col_iter, row_iter)) my_perimeter_pieces++;
                if (current_piece.side != 1 || current_piece.orientation != 1) {
                    col_iter++;
                    continue;
                }
                if (row_iter >= scan_row_start && row_iter <= scan_row_end) my_horizontal_river_count++;
                if ((row_iter == opponent_scoring_row - 1 || row_iter == opponent_scoring_row + 1) && near_scoring_edge(col_iter))
                    my_edge_adjacent_rivers++;
                if (col_iter + 1 < cols) {
                    const auto& adjacent_piece = board[row_iter][col_iter + 1];
                    if (adjacent_piece.owner == my_owner_code && adjacent_piece.side == 1 && adjacent_piece.orientation == 1)
                        my_consecutive_rivers++;
                }
                col_iter++;
            }
            row_iter++;
        }
    }

    // Inlined beam stats calculation for opponent side with renamed variables
    int opp_horizontal_river_count = 0, opp_edge_adjacent_rivers = 0, opp_consecutive_rivers = 0, opp_perimeter_pieces = 0;
    {
        const bool owner_is_circle = (opp_owner_code == 1);
        int scan_row_start, scan_row_end;
        if (owner_is_circle) {
            scan_row_start = rows / 2 + 1;
            scan_row_end = rows - 1;
        } else {
            scan_row_start = 0;
            scan_row_end = rows / 2 - 1;
        }
        int opponent_scoring_row = owner_is_circle ? (rows - 3) : 2;
        auto cell_on_border = [&](int pos_x, int pos_y){ return (pos_x==0 || pos_y==0 || pos_x==cols-1 || pos_y==rows-1); };
        int scoring_col_min = score_cols.front(); 
        int scoring_col_max = score_cols.back();
        auto near_scoring_edge = [&](int pos_x){ return (pos_x==scoring_col_min-1 || pos_x==scoring_col_min || pos_x==scoring_col_max || pos_x==scoring_col_max+1); };
        
        int row_iter = 0;
        while (row_iter < rows) {
            int col_iter = 0;
            while (col_iter < cols) {
                const auto& current_piece = board[row_iter][col_iter];
                if (current_piece.owner != opp_owner_code) {
                    col_iter++;
                    continue; 
                }
                if (cell_on_border(col_iter, row_iter)) opp_perimeter_pieces++;
                if (current_piece.side != 1 || current_piece.orientation != 1) {
                    col_iter++;
                    continue;
                }
                if (row_iter >= scan_row_start && row_iter <= scan_row_end) opp_horizontal_river_count++;
                if ((row_iter == opponent_scoring_row - 1 || row_iter == opponent_scoring_row + 1) && near_scoring_edge(col_iter))
                    opp_edge_adjacent_rivers++;
                if (col_iter + 1 < cols) {
                    const auto& adjacent_piece = board[row_iter][col_iter + 1];
                    if (adjacent_piece.owner == opp_owner_code && adjacent_piece.side == 1 && adjacent_piece.orientation == 1)
                        opp_consecutive_rivers++;
                }
                col_iter++;
            }
            row_iter++;
        }
    }

    // Weight: Horizontal river beam strength in scoring band
    const double WEIGHT_total_horizontal_rivers = 28.0;      // Value of each horizontal river in scoring zone
    const double WEIGHT_edge_adjacent_rivers = 85.0;         // Bonus for rivers adjacent to board edges
    const double WEIGHT_consecutive_river_sequences = 55.0;  // Bonus for runs of 2+ consecutive horizontal rivers
    double beam_term = (my_horizontal_river_count - opp_horizontal_river_count) * WEIGHT_total_horizontal_rivers +
                       (my_edge_adjacent_rivers - opp_edge_adjacent_rivers) * WEIGHT_edge_adjacent_rivers +
                       (my_consecutive_rivers - opp_consecutive_rivers) * WEIGHT_consecutive_river_sequences;
    
    // === VERTICAL FEEDER ANALYSIS ===
    // Inlined vertical feeder obstacles calculation for my side with renamed variables
    array<int,3> my_vertical_river_blockage = {0,0,0};
    {
        const bool player_is_circle = (my_owner_code == 1);
        int goal_row_target = player_is_circle ? (rows - 3) : 2;
        
        int grid_y = 0;
        while(grid_y < rows) {
            int grid_x = 0;
            while(grid_x < cols) {
                const auto& tile_piece = board[grid_y][grid_x];
                if (tile_piece.owner != my_owner_code) {
                    grid_x++;
                    continue;
                }
                if (tile_piece.side != 1 || tile_piece.orientation != 2) {
                    grid_x++;
                    continue;
                }
                int blockage_count = 0;
                int scan_y_min = min(grid_y, goal_row_target);
                int scan_y_max = max(grid_y, goal_row_target);
                
                int scan_y = scan_y_min;
                while(scan_y <= scan_y_max) {
                    if (scan_y == grid_y) {
                        scan_y++;
                        continue;
                    }
                    const auto& path_cell = board[scan_y][grid_x];
                    if (path_cell.owner == 0) {
                        scan_y++;
                        continue;
                    }
                    if (path_cell.side == 0) {
                        blockage_count++;
                    } else if (path_cell.orientation == 1) {
                        blockage_count++;
                    }
                    scan_y++;
                }
                if (blockage_count >= 2) {
                    my_vertical_river_blockage[2]++;
                } else {
                    my_vertical_river_blockage[blockage_count]++;
                }
                grid_x++;
            }
            grid_y++;
        }
    }
    
    // Inlined vertical feeder obstacles calculation for opponent side with renamed variables
    array<int,3> opp_vertical_river_blockage = {0,0,0};
    {
        const bool player_is_circle = (opp_owner_code == 1);
        int goal_row_target = player_is_circle ? (rows - 3) : 2;
        
        int grid_y = 0;
        while(grid_y < rows) {
            int grid_x = 0;
            while(grid_x < cols) {
                const auto& tile_piece = board[grid_y][grid_x];
                if (tile_piece.owner != opp_owner_code) {
                    grid_x++;
                    continue;
                }
                if (tile_piece.side != 1 || tile_piece.orientation != 2) {
                    grid_x++;
                    continue;
                }
                int blockage_count = 0;
                int scan_y_min = min(grid_y, goal_row_target);
                int scan_y_max = max(grid_y, goal_row_target);
                
                int scan_y = scan_y_min;
                while(scan_y <= scan_y_max) {
                    if (scan_y == grid_y) {
                        scan_y++;
                        continue;
                    }
                    const auto& path_cell = board[scan_y][grid_x];
                    if (path_cell.owner == 0) {
                        scan_y++;
                        continue;
                    }
                    if (path_cell.side == 0) {
                        blockage_count++;
                    } else if (path_cell.orientation == 1) {
                        blockage_count++;
                    }
                    scan_y++;
                }
                if (blockage_count >= 2) {
                    opp_vertical_river_blockage[2]++;
                } else {
                    opp_vertical_river_blockage[blockage_count]++;
                }
                grid_x++;
            }
            grid_y++;
        }
    }
    
    // Weight: Vertical river obstruction and clearance
    const double WEIGHT_clear_vertical_lane_0 = 26.0;   // Value of completely clear vertical lane
    const double WEIGHT_clear_vertical_lane_1 = 10.0;   // Value of mostly clear vertical lane
    const double WEIGHT_blocked_vertical_lane = -8.0;   // Penalty for blocked vertical lanes
    double feeder_term = ( (my_vertical_river_blockage[0] - opp_vertical_river_blockage[0]) * WEIGHT_clear_vertical_lane_0 ) +
                         ( (my_vertical_river_blockage[1] - opp_vertical_river_blockage[1]) * WEIGHT_clear_vertical_lane_1 ) +
                         ( (my_vertical_river_blockage[2] - opp_vertical_river_blockage[2]) * WEIGHT_blocked_vertical_lane );
    
    // === DISTANCE STAGING ANALYSIS ===
    // Inlined distance histogram calculation for my side with renamed variables
    array<int,9> my_stone_distance_buckets{};
    my_stone_distance_buckets.fill(0);
    {
        int row_index = 0;
        while(row_index < rows) {
            int col_index = 0;
            while(col_index < cols) {
                const auto& board_cell = board[row_index][col_index];
                if (board_cell.owner != my_owner_code || board_cell.side != 0) {
                    col_index++;
                    continue;
                }
                int distance_value = max(0, min(my_dist_grid[row_index][col_index], 8));
                my_stone_distance_buckets[distance_value]++;
                col_index++;
            }
            row_index++;
        }
    }
    
    // Inlined distance histogram calculation for opponent side with renamed variables
    array<int,9> opp_stone_distance_buckets{};
    opp_stone_distance_buckets.fill(0);
    {
        int row_index = 0;
        while(row_index < rows) {
            int col_index = 0;
            while(col_index < cols) {
                const auto& board_cell = board[row_index][col_index];
                if (board_cell.owner != opp_owner_code || board_cell.side != 0) {
                    col_index++;
                    continue;
                }
                int distance_value = max(0, min(opp_dist_grid[row_index][col_index], 8));
                opp_stone_distance_buckets[distance_value]++;
                col_index++;
            }
            row_index++;
        }
    }
    
    // Weight: Stone staging by distance from goal
    const double WEIGHT_distance_bucket_1 = 9.0;  // Value for stones 1 unit from goal
    const double WEIGHT_distance_bucket_2 = 8.0;  // Value for stones 2 units from goal
    const double WEIGHT_distance_bucket_3 = 6.0;  // Value for stones 3 units from goal
    const double WEIGHT_distance_bucket_4 = 4.0;  // Value for stones 4 units from goal
    double stage_term = ( (my_stone_distance_buckets[1] - opp_stone_distance_buckets[1]) * WEIGHT_distance_bucket_1 ) +
                        ( (my_stone_distance_buckets[2] - opp_stone_distance_buckets[2]) * WEIGHT_distance_bucket_2 ) +
                        ( (my_stone_distance_buckets[3] - opp_stone_distance_buckets[3]) * WEIGHT_distance_bucket_3 ) +
                        ( (my_stone_distance_buckets[4] - opp_stone_distance_buckets[4]) * WEIGHT_distance_bucket_4 );
    
    // Weight: Edge piece differential
    const double WEIGHT_perimeter_control = 7.0;  // Bonus for opponent pieces on edges (easier to block)
    double edge_term = (opp_perimeter_pieces - my_perimeter_pieces) * WEIGHT_perimeter_control;
    
    auto end_time = chrono::high_resolution_clock::now();
    this->time_in_evaluate_ms += (end_time - start_time);
    
    // === FINAL SCORE AGGREGATION ===
    // Weight: Game completion rewards/penalties
    const double REWARD_completed_stone = 50000.0;    // Massive reward for each stone that reached goal
    const double PENALTY_opponent_scored = -100000.0; // Critical penalty for each opponent stone scored
    
    return (my_done * REWARD_completed_stone) + (opp_scored * PENALTY_opponent_scored) + offensive_score +
           defensive_score + corridor_term + beam_term + feeder_term +
           stage_term + edge_term - opp_path_penalty - opp_doorstep_penalty;
}

double StudentAgent::fast_move_score(const Played& m,
                       const GameBoard& board,
                       const string& owner,
                       int rows, int cols, const vector<int>& score_cols)
{
    // OPTIMIZATION: Convert owner string to integer code once
    const uint8_t owner_code = (owner[0] == 'c' ? 1 : 2);

    // OPTIMIZATION: Select grid references based on owner code instead of string comparison
    const auto& my_dist_grid = (owner_code == 1) ? this->distance_grid_circle : this->distance_grid_square;
    const auto& opp_dist_grid = (owner_code == 1) ? this->distance_grid_square : this->distance_grid_circle;
    const auto& my_gradient = (owner_code == 1) ? this->gradient_circle : this->gradient_square;
    
    // OPTIMIZATION: Convert ternary to if-else for DEFENSE_ROW calculation
    int DEFENSE_ROW;
    if (owner_code == 1) {
        DEFENSE_ROW = (rows * 2/3);
    } else {
        DEFENSE_ROW = (rows * 1/3);
    }
    
    int sc_start = score_cols.front();
    int sc_end = score_cols.back();
    
    // OPTIMIZATION: Lambda with integer comparisons only
    auto is_side_edge_col = [&](int x){
        if (x == sc_start - 1) return true;
        if (x == sc_start) return true;
        if (x == sc_end) return true;
        if (x == sc_end + 1) return true;
        return false;
    };

    auto inb = [&](int x, int y){ return in_bounds(x,y,cols,rows); };
    auto cell_at = [&](int x, int y) -> const Piece& { return board[y][x]; };
    auto is_my_score = [&](int x, int y)->bool { return is_my_score_cell(x,y,owner,rows,score_cols); };
    auto in_my_band = [&](int y)->bool { return in_goal_band_for_me(y, owner, rows); };
    
    // OPTIMIZATION: Eliminated all string operations - compare owner codes directly
    auto neighbor_enemy_friendly_delta = [&](int tx, int ty) {
        int e = 0;
        int f = 0;
        
        // Check left neighbor
        if (inb(tx-1, ty)) {
            const Piece& left_piece = cell_at(tx-1, ty);
            if (left_piece.owner != 0) {
                if (left_piece.owner == owner_code) {
                    ++f;
                } else {
                    ++e;
                }
            }
        }
        
        // Check right neighbor
        if (inb(tx+1, ty)) {
            const Piece& right_piece = cell_at(tx+1, ty);
            if (right_piece.owner != 0) {
                if (right_piece.owner == owner_code) {
                    ++f;
                } else {
                    ++e;
                }
            }
        }
        
        // Check top neighbor
        if (inb(tx, ty-1)) {
            const Piece& top_piece = cell_at(tx, ty-1);
            if (top_piece.owner != 0) {
                if (top_piece.owner == owner_code) {
                    ++f;
                } else {
                    ++e;
                }
            }
        }
        
        // Check bottom neighbor
        if (inb(tx, ty+1)) {
            const Piece& bottom_piece = cell_at(tx, ty+1);
            if (bottom_piece.owner != 0) {
                if (bottom_piece.owner == owner_code) {
                    ++f;
                } else {
                    ++e;
                }
            }
        }
        
        return make_pair(e, f);
    };
    
    auto is_defender_by_start = [&](int sx, int sy)->bool {
        if (owner_code == 1) {
            return (sy >= DEFENSE_ROW);
        } else {
            return (sy <= DEFENSE_ROW);
        }
    };
    
    // OPTIMIZATION: Inlined all helper functions, using integer comparisons
    auto opp_has_horiz_run2_near_my_band_at = [&](int cx, int cy) {
        int myRow = own_score_row(owner, rows);
        
        // Check if near my band
        bool near_band = false;
        if (cy == myRow) near_band = true;
        if (cy == myRow + 1) near_band = true;
        if (cy == myRow - 1) near_band = true;
        if (!near_band) return false;
        
        // OPTIMIZATION: Inlined lambda with integer/raw field comparisons
        auto is_opp_horiz_river = [&](int x,int y){
            if (!inb(x,y)) return false;
            const Piece& p = board[y][x];
            // Inlined: !empty, is opponent, is river, is horizontal
            if (p.owner == 0) return false;
            if (p.owner == owner_code) return false;
            if (p.side != 1) return false;
            if (p.orientation != 1) return false;
            return true;
        };
        
        if (is_opp_horiz_river(cx-1, cy)) return true;
        if (is_opp_horiz_river(cx+1, cy)) return true;
        return false;
    };

    // OPTIMIZATION: Use character comparison instead of string comparison
    char action_char = m.action[0];
    
    if (action_char == 'm') {  // "move"
        int sx = m.from[0];
        int sy = m.from[1];
        int tx = m.to[0];
        int ty = m.to[1];
        
        // Weight: Reward for reducing distance to goal with each move
        const double WEIGHT_distance_improvement = 6.0;
        double score = (double)(my_dist_grid[sy][sx] - my_dist_grid[ty][tx]) * WEIGHT_distance_improvement;
        
        // Weight: Positional quality based on gradient field evaluation
        const double WEIGHT_gradient_position_value = 1.0;
        score += (my_gradient[ty][tx] - my_gradient[sy][sx]) * WEIGHT_gradient_position_value;
        
        // OPTIMIZATION: Inlined piece_is_stone check (p.side == 0)
        // Check if this move scores a stone - highest priority move
        if (inb(sx,sy) && inb(tx,ty)) {
            const Piece& source_piece = cell_at(sx, sy);
            if (source_piece.owner != 0 && source_piece.side == 0 && is_my_score(tx,ty)) {
                // Weight: Massive reward for completing a stone to the goal
                const double REWARD_stone_reaches_goal = 8000.0;
                score += REWARD_stone_reaches_goal; 
                return score;
            }
        }
        
        // Bonus for filling defensive positions in scoring columns
        if (is_in_score_cols_anon(tx, score_cols) && in_my_band(ty)) {
            // Weight: Reward for occupying goal band scoring lane to block opponent
            const double REWARD_defensive_lane_coverage = 200.0;
            score += REWARD_defensive_lane_coverage;
            
            // Weight: Extra bonus for center column control
            const double BONUS_centerline_defense = 20.0;
            if (is_center_cols(tx, score_cols)) {
                score += BONUS_centerline_defense;
            }
        }
        
        // Reward for disrupting opponent's horizontal river chains near our goal
        if (opp_has_horiz_run2_near_my_band_at(tx, ty)) {
            // Weight: Bonus for blocking opponent's river beam network
            const double REWARD_disrupt_opponent_corridor = 55.0;
            score += REWARD_disrupt_opponent_corridor;
        }
        
        // OPTIMIZATION: Inlined piece_is_river check (p.side == 1)
        // Evaluate river movement - track transport network changes
        if (inb(sx,sy)) {
            const Piece& source_piece = cell_at(sx, sy);
            if (source_piece.owner != 0 && source_piece.side == 1) {
                const uint8_t ori = source_piece.orientation;
                if (ori != 0) {
                    double before = compute_hypothetical_transport_gain(board, sx, sy, owner, ori, my_dist_grid, rows, cols, score_cols);
                    double after  = compute_hypothetical_transport_gain(board, tx, ty, owner, ori, my_dist_grid, rows, cols, score_cols);
                    
                    // Weight: Value of river network connectivity improvement
                    const double MULTIPLIER_transport_gain_change = 3.0;
                    score += (after - before) * MULTIPLIER_transport_gain_change;
                }
            }
        }
        
        // Tactical bonuses for defensive pieces based on adjacency
        if (is_defender_by_start(sx, sy)) {
            auto pr = neighbor_enemy_friendly_delta(tx, ty);
            
            // Weight: Reward defenders for being adjacent to enemy pieces (control)
            const double REWARD_defender_enemy_contact = 3.0;
            score += pr.first * REWARD_defender_enemy_contact;
            
            // Weight: Penalty for defenders clustering with friendly pieces
            const double PENALTY_defender_overcrowding = -7.0;
            score += pr.second * PENALTY_defender_overcrowding;
        }
        return score;
    }

    if (action_char == 'p') {  // "push"
        int sx = m.from[0];
        int sy = m.from[1];
        int mx = m.to[0];
        int my = m.to[1];
        int fx = m.pushed_to[0];
        int fy = m.pushed_to[1];
        
        // Weight: Reward for pusher piece getting closer to goal
        const double WEIGHT_pusher_distance_reduction = 6.0;
        double score = (double)(my_dist_grid[sy][sx] - my_dist_grid[my][mx]) * WEIGHT_pusher_distance_reduction;
        
        // Weight: Positional gradient improvement for pusher
        const double WEIGHT_pusher_gradient_gain = 1.0;
        score += (my_gradient[my][mx] - my_gradient[sy][sx]) * WEIGHT_pusher_gradient_gain;
        
        // OPTIMIZATION: Inline all checks with integer comparison
        bool pushed_cell_valid = false;
        bool pushed_is_opponent = false;
        
        if (inb(mx, my)) {
            const Piece& pushed_piece = cell_at(mx, my);
            if (pushed_piece.owner != 0) {
                pushed_cell_valid = true;
                if (pushed_piece.owner != owner_code) {
                    pushed_is_opponent = true;
                }
            }
        }
        
        if (pushed_is_opponent) {
            // Pushing opponent piece away from their goal
            if (!is_in_score_cols_anon(fx, score_cols)) {
                // Weight: Large reward for pushing opponent sideways (off scoring lanes)
                const double REWARD_lateral_displacement = 1000.0;
                score += REWARD_lateral_displacement;
            }
            
            double before = (double)opp_dist_grid[my][mx];
            double after  = (double)opp_dist_grid[fy][fx];
            
            // Weight: Reward proportional to distance increase for opponent piece
            const double MULTIPLIER_opponent_setback = 50.0;
            score += (after - before) * MULTIPLIER_opponent_setback;
            
            // Penalty if push accidentally helps opponent get closer to goal
            if (after < before) {
                // Weight: Penalty for counterproductive pushes that help opponent
                const double PENALTY_helping_opponent_advance = -35.0;
                score += PENALTY_helping_opponent_advance;
            }
            
            // OPTIMIZATION: Inlined piece_is_river check (p.side == 1)
            // Special bonus for rivers throwing opponent pieces toward board edge
            if (inb(sy,sx)) {
                const Piece& pusher_piece = board[sy][sx];
                if (pusher_piece.owner != 0 && pusher_piece.side == 1) {
                    // OPTIMIZATION: Eliminated string operations
                    uint8_t opp_code;
                    if (owner_code == 1) {
                        opp_code = 2;
                    } else {
                        opp_code = 1;
                    }
                    
                    int target_row;
                    if (opp_code == 1) {
                        target_row = rows - 1;
                    } else {
                        target_row = 0;
                    }
                    
                    int closeness = (int)(rows - 1) - abs(fy - target_row);
                    if (closeness < 0) {
                        closeness = 0;
                    }
                    
                    // Weight: Bonus per row for river ejecting opponent toward wrong goal
                    const double REWARD_ejection_per_row = 200.0;
                    score += REWARD_ejection_per_row * (double)closeness;
                }
            }
            
            // Bonus for disrupting opponent river chains
            if (opp_has_horiz_run2_near_my_band_at(fx, fy)) {
                // Weight: Partial bonus for displacing opponent's beam network
                const double REWARD_break_opponent_network = 55.0 * 0.6;
                score += REWARD_break_opponent_network;
            }
        } else {
            // Pushing our own piece - usually for repositioning
            double before = (double)my_dist_grid[my][mx];
            double after  = (double)my_dist_grid[fy][fx];
            
            // Weight: Reduced reward for advancing our own pieces via push
            const double WEIGHT_friendly_push_advancement = 6.0 * 0.5;
            score += (before - after) * WEIGHT_friendly_push_advancement;
        }
        
        // High reward if push completes a stone to goal
        if (inb(fx,fy) && is_my_score(fx,fy)) {
            // Weight: Large bonus for pushing piece to scoring position
            const double REWARD_push_to_completion = 4500.0;
            score += REWARD_push_to_completion;
        }
        
        // Tactical bonuses for defensive pushes
        if (is_defender_by_start(sx, sy)) {
            auto pr = neighbor_enemy_friendly_delta(mx, my);
            
            // Weight: Enhanced reward for defensive pieces engaging enemies
            const double REWARD_defensive_push_enemy_contact = 3.0 * 1.2;
            score += pr.first * REWARD_defensive_push_enemy_contact;
            
            // Weight: Reduced penalty for defensive push clustering
            const double PENALTY_defensive_push_crowding = -7.0 * 0.6;
            score += pr.second * PENALTY_defensive_push_crowding;
        }
        return score;
    }

    if (action_char == 'f') {  // "flip"
        int x = m.from[0];
        int y = m.from[1];
        
        if (!inb(x,y)) return 0.0;
        const Piece &p = board[y][x];
        if (p.owner == 0) return 0.0;
        
        // OPTIMIZATION: Inlined piece_is_stone (p.side == 0)
        if (p.side == 0) {
            // Flipping stone to river - creates transport infrastructure
            
            // OPTIMIZATION: Convert ternary to if-else
            bool in_def_band;
            if (owner_code == 1) {
                in_def_band = (y >= DEFENSE_ROW);
            } else {
                in_def_band = (y <= DEFENSE_ROW);
            }
            
            double lane_gain = 0.0;
            if (m.orientation != 0) {
                lane_gain = compute_hypothetical_transport_gain(board, x, y, owner, m.orientation, my_dist_grid, rows, cols, score_cols);
            }
            
            // Defensive rivers are more valuable for circle (bottom player)
            double def_boost;
            if (owner_code == 1) {
                def_boost = 1.3;
            } else {
                def_boost = 1.0;
            }
            
            // Weight: Base value for converting defensive stone to river
            const double REWARD_defensive_stone_to_river = 28.0;
            // Weight: Base value for converting attacking stone to river
            const double REWARD_offensive_stone_to_river = 6.0;
            // Weight: Multiplier for transport lane network connectivity gain
            const double MULTIPLIER_network_connectivity = 8.0;
            
            double val;
            if (in_def_band) {
                val = REWARD_defensive_stone_to_river * def_boost + lane_gain * MULTIPLIER_network_connectivity;
            } else {
                val = REWARD_offensive_stone_to_river + lane_gain * MULTIPLIER_network_connectivity;
            }
            
            int oppRow = opp_score_row(owner, rows);
            
            bool is_edge_blockade = false;
            if (m.orientation == 1) {
                if (y == oppRow - 1 || y == oppRow + 1) {
                    if (is_side_edge_col(x)) {
                        is_edge_blockade = true;
                    }
                }
            }
            
            if (is_edge_blockade) {
                // Weight: Huge bonus for creating horizontal river at edge of opponent goal band
                const double REWARD_edge_horizontal_blockade = 1000.0;
                val += REWARD_edge_horizontal_blockade;
            }
            
            // OPTIMIZATION: Inlined all checks with raw field comparisons
            // Check if this flip blocks opponent's horizontal river chain
            if (m.orientation == 1) {
                bool enemy_horiz_adjacent = false;
                
                // Check left cell
                if (in_bounds(x-1, y, cols, rows)) {
                    const Piece& left_cell = board[y][x-1];
                    // Inlined: not empty, is opponent, is river, is horizontal
                    if (left_cell.owner != 0 && left_cell.owner != owner_code && left_cell.side == 1 && left_cell.orientation == 1) {
                        enemy_horiz_adjacent = true;
                    }
                }
                
                // Check right cell if not found yet
                if (!enemy_horiz_adjacent && in_bounds(x+1, y, cols, rows)) {
                    const Piece& right_cell = board[y][x+1];
                    if (right_cell.owner != 0 && right_cell.owner != owner_code && right_cell.side == 1 && right_cell.orientation == 1) {
                        enemy_horiz_adjacent = true;
                    }
                }
                
                if (enemy_horiz_adjacent) {
                    // Weight: Massive bonus for disrupting opponent's horizontal beam network
                    const double REWARD_sever_opponent_beam = 900.0;
                    val += REWARD_sever_opponent_beam;
                }
            }
            return val;
        } else {
            // Flipping river back to stone - usually tactical
            const uint8_t ori = p.orientation;
            
            double old_lane;
            if (ori == 0) {
                old_lane = 0.0;
            } else {
                old_lane = compute_hypothetical_transport_gain(board, x, y, owner, ori, my_dist_grid, rows, cols, score_cols);
            }
            
            // Weight: Gradient-based positional value for new stone
            const double WEIGHT_river_to_stone_conversion = 2.5;
            return my_gradient[y][x] * WEIGHT_river_to_stone_conversion - 0.5 * old_lane;
        }
    }

    if (action_char == 'r') {  // "rotate"
        int x = m.from[0];
        int y = m.from[1];
        
        // Weight: Small base value for any rotation
        const double BASE_rotation_value = 0.5;
        double score = BASE_rotation_value;
        
        if (!inb(x,y)) return score;
        const Piece& p = board[y][x];
        if (p.owner == 0) return score;
        
        // OPTIMIZATION: Inlined piece_is_river (p.side == 1)
        if (p.side != 1) return score;
        
        const uint8_t old_ori = p.orientation;
        const uint8_t new_ori = m.orientation;
        
        if (old_ori != 0 && new_ori != 0) {
            // Calculate network connectivity change from rotation
            double before = compute_hypothetical_transport_gain(board, x, y, owner, old_ori, my_dist_grid, rows, cols, score_cols);
            double after  = compute_hypothetical_transport_gain(board, x, y, owner, new_ori, my_dist_grid, rows, cols, score_cols);
            
            // Weight: Multiplier for transport network gain from reorientation
            const double MULTIPLIER_reorientation_network_gain = 6.0;
            score += (after - before) * MULTIPLIER_reorientation_network_gain;
            
            // Bonus for creating horizontal river chains
            if (new_ori == 1) {
                // OPTIMIZATION: Inlined lambda with raw field comparisons, no string operations
                auto is_our_horiz = [&](int xx){
                    if (!inb(xx,y)) return false;
                    const Piece& q = board[y][xx];
                    // Inlined: not empty, is ours, is river, is horizontal
                    if (q.owner == 0) return false;
                    if (q.owner != owner_code) return false;
                    if (q.side != 1) return false;
                    if (q.orientation != 1) return false;
                    return true;
                };
                
                bool left_horiz = is_our_horiz(x-1);
                bool right_horiz = is_our_horiz(x+1);
                
                bool has_chain = false;
                if (left_horiz && right_horiz) {
                    has_chain = true;
                }
                if (left_horiz) {
                    has_chain = true;
                }
                if (right_horiz) {
                    has_chain = true;
                }
                
                if (has_chain) {
                    // Weight: Bonus for joining horizontal river segments into longer chain
                    const double REWARD_extend_horizontal_chain = 40.0;
                    score += REWARD_extend_horizontal_chain;
                }
            }
        }
        
        // OPTIMIZATION: Eliminated string comparison
        // Special bonus for circle player rotating to vertical in goal band scoring column
        if (owner_code == 1 && is_in_score_cols_anon(x, score_cols) && in_my_band(y) && new_ori == 2) {
            // Weight: Small tactical bonus for vertical rivers in defensive scoring lanes
            const double BONUS_vertical_lane_defense = 2.0;
            score += BONUS_vertical_lane_defense;
        }
        return score;
    }
    return 0.0;
}


pair<Played,double> StudentAgent::play_moves(
    GameBoard &game_board, MpPosition &allied_pieces, MpPosition &enemy_pieces, int current_depth, 
    string active_player, double alpha_value, double beta_value,
    const set<uint64_t>& position_history, int maximum_depth,
    int board_rows, int board_cols, const vector<int>& scoring_columns) 
{
    if (current_depth == maximum_depth) {
        ++EPOCH;
        int ply_index = 0;
        while (ply_index < MAX_PLY) {
            primary_killer[ply_index] = secondary_killer[ply_index] = Played{};
            ++ply_index;
        }
        for(auto& history_entry : move_history_table) {
            history_entry.second /= 2;
        }
    }
    this->internal_nodes_visited++;
    
    double initial_alpha = alpha_value;
    uint64_t board_hash = this->calculate_zobrist_hash(game_board, board_rows, board_cols);

    auto transposition_iterator = this->transposition_table.find(board_hash);
    bool found_in_table = (transposition_iterator != this->transposition_table.end());
    if (found_in_table) {
        TranspositionTble& table_entry = transposition_iterator->second;
        bool depth_sufficient = (table_entry.depth >= current_depth);
        if (depth_sufficient) {
            if (table_entry.type == EXACT) {
                return {table_entry.best_move, table_entry.score};
            }
            if (table_entry.type == LOWER_BOUND) {
                double new_alpha = max(alpha_value, table_entry.score);
                alpha_value = new_alpha;
            }
            if (table_entry.type == UPPER_BOUND) {
                double new_beta = min(beta_value, table_entry.score);
                beta_value = new_beta;
            }
            bool cutoff_occurred = (alpha_value >= beta_value);
            if (cutoff_occurred) {
                return {table_entry.best_move, table_entry.score};
            }
        }
    }

    bool is_near_root = (current_depth == maximum_depth - 1);
    bool position_repeated = position_history.count(board_hash) > 0;
    if (is_near_root && position_repeated) {
        return {Played(), -1e18};
    }
    bool reached_leaf = (current_depth == 0);
    if (reached_leaf) {
        this->nodes_visited++;
        return {Played(), this->evaluate(game_board, allied_pieces, enemy_pieces, board_rows, board_cols, scoring_columns)};
    }

    MpPosition *current_player_pieces_ptr;
    MpPosition *opposing_player_pieces_ptr;
    if (active_player == MY_SIDE) {
        current_player_pieces_ptr = &allied_pieces;
        opposing_player_pieces_ptr = &enemy_pieces;
    } else {
        current_player_pieces_ptr = &enemy_pieces;
        opposing_player_pieces_ptr = &allied_pieces;
    }
    MpPosition &current_player_pieces = *current_player_pieces_ptr;
    MpPosition &opposing_player_pieces = *opposing_player_pieces_ptr;
    vector<pair<int,int>> piece_start_positions;
    piece_start_positions.reserve(current_player_pieces.size());
    for (const auto &piece_entry : current_player_pieces) {
        piece_start_positions.push_back(piece_entry.first);
    }
    
    // ---------- TWO-PASS MOVE FILTERING: cheap first, full score second ----------
    vector<RankedAction> ranked_move_list;
    ranked_move_list.reserve(256);
    const vector<pair<int,int>> DIRECTION_OFFSETS = {{1,0},{-1,0},{0,1},{0,-1}};

    auto move_generation_start_time = chrono::high_resolution_clock::now();

    // Fast scoring container (first pass - lightweight evaluation)
    struct FastScore { double cheap_value; Played action_move; MoveCategory priority_class; };
    vector<FastScore> quick_evaluated_moves;
    quick_evaluated_moves.reserve(512);

    // cheap scoring helpers (very cheap, avoid board copies / heavy helpers)
    const auto* current_player_distance_grid = (active_player == "circle") ? &(this->distance_grid_circle) : &(this->distance_grid_square);
    const auto* opponent_distance_grid = (active_player == "circle") ? &(this->distance_grid_square) : &(this->distance_grid_circle);
    const auto* current_player_gradient = (active_player == "circle") ? &(this->gradient_circle) : &(this->gradient_square);


    // very small fast-weight constants (only for cheap ordering)
    const double WEIGHT_DISTANCE_PROGRESS = 6.0;     // match fast_move_score progress weight
    const double WEIGHT_POSITIONAL_GRADIENT = 0.6;     // small positional tie-breaker
    const double BONUS_PUSH_ACTION = 8.0;   // encourage pushes (cheap)
    const double BONUS_GOAL_DESTINATION = 8000.0;  // huge for goal destinations

    // generate moves but only compute a very cheap score
    
    // helper lambda to compute cheap move score for a move candidate
    auto quick_score_action = [&](const Played &candidate_move, MoveCategory move_category) {
        double quick_eval = 0.0;
        // distance delta using precomputed simple grids (cheap)
        bool has_from_and_to = (!candidate_move.from.empty() && !candidate_move.to.empty());
        if (has_from_and_to) {
            int source_x = candidate_move.from[0], source_y = candidate_move.from[1];
            int target_x = candidate_move.to[0], target_y = candidate_move.to[1];
            bool both_positions_valid = (in_bounds(source_x, source_y, board_cols, board_rows) && in_bounds(target_x, target_y, board_cols, board_rows));
            if (both_positions_valid) {
                double distance_improvement = (double)((*current_player_distance_grid)[source_y][source_x] - (*current_player_distance_grid)[target_y][target_x]);
                quick_eval += distance_improvement * WEIGHT_DISTANCE_PROGRESS;
                // gradient small tie-break
                quick_eval += ((*current_player_gradient)[target_y][target_x] - (*current_player_gradient)[source_y][source_x]) * WEIGHT_POSITIONAL_GRADIENT;
            }
        }
        // push-specific cheap bonus (optimized with char comparison)
        char action_first_char = candidate_move.action[0];
        bool is_push_action = (action_first_char == 'p');
        if (is_push_action) {
            // reward pushing opponent pieces cheaply
            bool has_destination = (!candidate_move.to.empty());
            if (has_destination && in_bounds(candidate_move.to[0], candidate_move.to[1], board_cols, board_rows)) {
                const Piece &pushed_piece_ref = game_board[candidate_move.to[1]][candidate_move.to[0]];
                bool pushed_piece_is_opponent = (!pushed_piece_ref.empty() && piece_owner(pushed_piece_ref) != active_player);
                if (pushed_piece_is_opponent) {
                    quick_eval += BONUS_PUSH_ACTION;
                }
            }
            // large bonus if final landing is a scoring cell for us (cheap check)
            bool has_pushed_destination = !candidate_move.pushed_to.empty();
            if (has_pushed_destination && is_my_score_cell(candidate_move.pushed_to[0], candidate_move.pushed_to[1], active_player, board_rows, scoring_columns)) {
                quick_eval += BONUS_GOAL_DESTINATION;
            }
        }
        // big direct goal move
        bool is_move_action = (action_first_char == 'm');
        bool move_to_goal = (is_move_action && !candidate_move.to.empty() && is_my_score_cell(candidate_move.to[0], candidate_move.to[1], active_player, board_rows, scoring_columns));
        if (move_to_goal) {
            quick_eval += BONUS_GOAL_DESTINATION;
        }
        // flip/rotate tiny constant bias to allow some of them through
        bool is_flip_or_rotate = (action_first_char == 'f' || action_first_char == 'r');
        if (is_flip_or_rotate) {
            quick_eval += 1.0;
        }
        quick_evaluated_moves.push_back({quick_eval, candidate_move, move_category});
    };
    
    // --- Optimized Played Generation Loop ---
    
    // Create BFS helpers once. These are faster than std::queue/std::unordered_set
    // We use C-style arrays for maximum speed as the board size is fixed and small.
    bool visited[MAX_BOARD_ROWS_SEARCH][MAX_BOARD_COLS_SEARCH];
    bool queued[MAX_BOARD_ROWS_SEARCH][MAX_BOARD_COLS_SEARCH];
    vector<pair<int,int>> q;
    q.reserve(64); // Reserve space to avoid reallocations
    size_t q_idx;

    // --- Helper: BFS for River-Chain Moves ---
    // This helper is now used for BOTH stone-on-river and river-on-river moves.
    auto generate_river_chain_moves = 
        [&](int start_x, int start_y, int piece_x, int piece_y) 
    {
        memset(visited, 0, sizeof(visited));
        memset(queued, 0, sizeof(queued));
        q.clear();
        q_idx = 0;

        q.push_back({start_x, start_y});
        queued[start_y][start_x] = true;

        int queue_position = 0;
        while (queue_position < q.size()) {
            auto [x1, y1] = q[queue_position];
            ++queue_position;
            
            if (visited[y1][x1]) {
                continue;
            }
            visited[y1][x1] = true;

            const auto& cell = game_board[y1][x1];
            // Cell must be a river to continue the chain
            if (cell.empty() || !piece_is_river(cell)) {
                continue;
            }
            
            const string orientation = piece_orientation(cell);
            
            int branch_index = 0;
            while (branch_index < 2) {
                // Use orientation strings for compatibility
                int fdx;
                int fdy;
                if (orientation == "horizontal") {
                    fdx = (branch_index == 0 ? 1 : -1);
                    fdy = 0;
                } else {
                    fdx = 0;
                    fdy = (branch_index == 0 ? 1 : -1);
                }

                // Skip if river has no orientation
                if (fdx == 0 && fdy == 0) {
                    ++branch_index;
                    continue;
                }

                int cx = x1 + fdx;
                int cy = y1 + fdy;
                while (in_bounds(cx, cy, board_cols, board_rows)) {
                    // Don't move back onto the starting piece
                    if (cx == piece_x && cy == piece_y) { 
                        cx += fdx;
                        cy += fdy;
                        continue; 
                    } 
                    if (is_opponent_score_cell(cx, cy, active_player, board_rows, scoring_columns)) {
                        break;
                    }

                    const auto &next_cell = game_board[cy][cx];
                    if (next_cell.empty()) {
                        // Found a valid landing spot
                        if (!queued[cy][cx]) { // Use 'queued' as "evaluated_destinations"
                            queued[cy][cx] = true; 
                            Played cur = {"move", {piece_x, piece_y}, {cx, cy}, {}, 0};
                            quick_score_action(cur, determine_action_priority(cur, active_player, board_rows, scoring_columns));
                        }
                        cx += fdx;
                        cy += fdy; // Continue sliding
                    } else {
                        // Path is blocked or is another river
                        if (piece_is_river(next_cell) && !visited[cy][cx] && !queued[cy][cx]) {
                            q.push_back({cx, cy});
                            queued[cy][cx] = true;
                        }
                        break; // Stop sliding
                    }
                }
                ++branch_index;
            }
        }
    };

    // --- Helper: BFS for River-Push ("Throw") Moves ---
    auto generate_river_push_moves = 
        [&](int push_x, int push_y, const Piece& pushed_piece, const string& pusher_ori, int piece_x, int piece_y)
    {
        memset(visited, 0, sizeof(visited));
        memset(queued, 0, sizeof(queued)); // 'queued' tracks landing spots
        q.clear();
        q_idx = 0;

        q.push_back({push_x, push_y});
        visited[push_y][push_x] = true;
        const string pushed_owner = piece_owner(pushed_piece);

        int queue_position = 0;
        while (queue_position < q.size()) {
            auto [x1, y1] = q[queue_position];
            ++queue_position;
            
            // Orientation is from the pushing river OR the river it lands on
            const string ori = (x1 == push_x && y1 == push_y) ? pusher_ori : piece_orientation(game_board[y1][x1]);

            int branch_index = 0;
            while (branch_index < 2) {
                int fdx;
                int fdy;
                if (ori == "horizontal") {
                    fdx = (branch_index == 0 ? 1 : -1);
                    fdy = 0;
                } else {
                    fdx = 0;
                    fdy = (branch_index == 0 ? 1 : -1);
                }

                if (fdx == 0 && fdy == 0) {
                    ++branch_index;
                    continue;
                }

                int cx = x1 + fdx;
                int cy = y1 + fdy;
                while (in_bounds(cx, cy, board_cols, board_rows)) {
                    if (cx == piece_x && cy == piece_y) { 
                        cx += fdx;
                        cy += fdy;
                        continue; 
                    }
                    if (is_opponent_score_cell(cx, cy, pushed_owner, board_rows, scoring_columns)) {
                        break;
                    }

                    const auto& cell_on_path = game_board[cy][cx];
                    if (cell_on_path.empty()) {
                        if (!queued[cy][cx]) { // If not already a landing spot
                            queued[cy][cx] = true; // Mark as landing spot
                        }
                        cx += fdx;
                        cy += fdy; // Continue sliding
                    } else if (piece_is_river(cell_on_path)) { // Is a river
                        if (!visited[cy][cx]) {
                            q.push_back({cx, cy});
                            visited[cy][cx] = true;
                        }
                        break;
                    } else {
                        break; // Blocked by a stone
                    }
                }
                ++branch_index;
            }
        }

        // Add all valid landing spots as moves
        int fly_coord = 0;
        while (fly_coord < board_rows) {
            int flx_coord = 0;
            while (flx_coord < board_cols) {
                if (queued[fly_coord][flx_coord]) { // 'queued' now holds all landing spots
                    // Filter bad pushes
                    if (pushed_owner != active_player) {
                        const auto& pushed_grid = (pushed_owner == "circle") ? this->distance_grid_circle : this->distance_grid_square;
                        int beforeD = pushed_grid[push_y][push_x];
                        int afterD  = pushed_grid[fly_coord][flx_coord];
                        if (afterD < beforeD && (beforeD - afterD) >= 2 && is_in_score_cols_anon(flx_coord, scoring_columns)) {
                            ++flx_coord;
                            continue;
                        }
                    }
                    Played cur = {"push", {piece_x, piece_y}, {push_x, push_y}, {flx_coord, fly_coord}, 0};
                    quick_score_action(cur, determine_action_priority(cur, active_player, board_rows, scoring_columns));
                }
                ++flx_coord;
            }
            ++fly_coord;
        }
    };


    // --- Main Generation Loop ---
    // Use C++17 structured binding to get key/value directly
    for (const auto &[start, piece] : current_player_pieces) {
        int x = start.first;
        int y = start.second;
        const bool isStone = piece_is_stone(piece);
        const string orientationStr = isStone ? "" : piece_orientation(piece);

        // --- 1. 1-Step Moves & Pushes ---
        int direction_index = 0;
        while (direction_index < 4) {
            auto [dx, dy] = DIRECTION_OFFSETS[direction_index];
            int nx = x + dx;
            int ny = y + dy;
            
            bool is_valid_bound = in_bounds(nx, ny, board_cols, board_rows);
            bool is_opponent_goal = false;
            if (is_valid_bound) {
                is_opponent_goal = is_opponent_score_cell(nx, ny, active_player, board_rows, scoring_columns);
            }
            
            if (!is_valid_bound || is_opponent_goal) {
                ++direction_index;
                continue;
            }

            const auto& adj_piece = game_board[ny][nx];

            if (adj_piece.empty()) {
                // Case A: Simple 1-Step Played
                Played cur = {"move", {x, y}, {nx, ny}, {}, 0};
                quick_score_action(cur, determine_action_priority(cur, active_player, board_rows, scoring_columns));
            
            } else if (piece_is_river(adj_piece)) { 
                // Case B: Adjacent to a River -> River-Chain Played
                // This logic is the same for both stones and rivers
                generate_river_chain_moves(nx, ny, x, y);
            
            } else { 
                // Case C: Adjacent to a Stone -> Push Played
                if (isStone) {
                    // Stone-on-Stone Push (Simple 1-step)
                    int nx2 = x + 2 * dx;
                    int ny2 = y + 2 * dy;
                    
                    bool second_cell_valid = in_bounds(nx2, ny2, board_cols, board_rows);
                    bool second_cell_empty = false;
                    if (second_cell_valid) {
                        second_cell_empty = game_board[ny2][nx2].empty();
                    }
                    
                    if (second_cell_valid && second_cell_empty) {
                        const string pushed_owner = piece_owner(adj_piece);
                        bool is_opponent_score_for_pushed = is_opponent_score_cell(nx2, ny2, pushed_owner, board_rows, scoring_columns);
                        if (!is_opponent_score_for_pushed) {
                            Played cur = {"push", {x, y}, {nx, ny}, {nx2, ny2}, 0};
                            quick_score_action(cur, determine_action_priority(cur, active_player, board_rows, scoring_columns));
                        }
                    }
                } else {
                    // River-on-Stone Push (Complex "Throw")
                    // Pass the pusher's orientation
                    generate_river_push_moves(nx, ny, adj_piece, orientationStr, x, y);
                }
            }
            ++direction_index;
        }

        // --- 2. Flips & Rotates ---
        if (isStone) {
            Played curH = {"flip", {x, y}, {x, y}, {}, 1}; // 1 = Horizontal
            quick_score_action(curH, determine_action_priority(curH, active_player, board_rows, scoring_columns));
            Played curV = {"flip", {x, y}, {x, y}, {}, 2}; // 2 = Vertical
            quick_score_action(curV, determine_action_priority(curV, active_player, board_rows, scoring_columns));
        } else {
            // Flip river to stone
            Played cur = {"flip", {x, y}, {x, y}, {}, 0};
            quick_score_action(cur, determine_action_priority(cur, active_player, board_rows, scoring_columns));
            
            // Rotate river
            uint8_t new_orientation;
            if (orientationStr == "horizontal") {
                new_orientation = 2;
            } else {
                new_orientation = 1;
            }
            Played rcur = {"rotate", {x, y}, {x, y}, {}, new_orientation};
            quick_score_action(rcur, determine_action_priority(rcur, active_player, board_rows, scoring_columns));
        }
    }
    // ---------- OPTIMIZED: IMMEDIATE-SCORE/WIN PRECHECK (ROOT ONLY) ----------
    /*
    If at the root we can *safely* increase our count of stones in the scoring band
    in one move without moving/removing any already-counted scored stones, play it.
    This is conservative: we reject any candidate that touches any currently-scored cell.
    */
    if (current_depth == maximum_depth) {
        int ownRow = own_score_row(active_player, board_rows);
        
        // OPTIMIZATION: Use a bool array for O(1) 'was' lookup instead of std::set::count
        bool current_scored_lookup[MAX_BOARD_ROWS_SEARCH][MAX_BOARD_COLS_SEARCH] = {};
        int current_count = 0;
        
        int scoring_col_index = 0;
        while (scoring_col_index < scoring_columns.size()) {
            int x = scoring_columns[scoring_col_index];
            if (in_bounds(x, ownRow, board_cols, board_rows)) {
                const Piece &pc = game_board[ownRow][x];
                if (!pc.empty() && piece_owner(pc) == active_player && piece_is_stone(pc)) {
                    current_scored_lookup[ownRow][x] = true; // Mark as scored
                    current_count++;
                }
            }
            ++scoring_col_index;
        }

        if (current_count < (int)scoring_columns.size()) {
            std::vector<std::pair<double, Played>> immediate_candidates; 

            int fast_move_index = 0;
            while (fast_move_index < quick_evaluated_moves.size()) {
                const auto &fast_move = quick_evaluated_moves[fast_move_index];
                const Played &mv = fast_move.action_move;
                bool preserves = true;
                int gain = 0;

                // OPTIMIZATION: Fast-skip moves that can't possibly affect the score row
                int fy;
                int ty;
                int py;
                if (mv.from.empty()) {
                    fy = -1;
                } else {
                    fy = mv.from[1];
                }
                if (mv.to.empty()) {
                    ty = -1;
                } else {
                    ty = mv.to[1];
                }
                if (mv.pushed_to.empty()) {
                    py = -1;
                } else {
                    py = mv.pushed_to[1];
                }
                
                if (fy != ownRow && ty != ownRow && py != ownRow) {
                    ++fast_move_index;
                    continue;
                }

                int score_check_index = 0;
                while (score_check_index < scoring_columns.size()) {
                    int x = scoring_columns[score_check_index];
                    int y = ownRow;
                    bool was = current_scored_lookup[y][x]; // O(1) lookup
                    bool after = false;

                    char action_char = mv.action[0];
                    int fx;
                    int tx;
                    int px;
                    if (mv.from.empty()) {
                        fx = -1;
                    } else {
                        fx = mv.from[0];
                    }
                    if (mv.to.empty()) {
                        tx = -1;
                    } else {
                        tx = mv.to[0];
                    }
                    if (mv.pushed_to.empty()) {
                        px = -1;
                    } else {
                        px = mv.pushed_to[0];
                    }

                    if (action_char == 'm') { // move
                        if (fx == x && fy == y) {
                            preserves = false;
                            break;
                        } // Moving a scored piece
                        if (tx == x && ty == y) {
                            const Piece &p_from = game_board[fy][fx];
                            if (!p_from.empty() && piece_owner(p_from) == active_player && piece_is_stone(p_from)) {
                                after = true;
                            }
                        } else {
                            after = was; // Unchanged
                        }
                    }
                    else if (action_char == 'p') { // push
                        // OPTIMIZATION: More accurate and less conservative push logic
                        if ((fx == x && fy == y) || (tx == x && ty == y)) {
                            // Played touches a scored cell. 
                            // If it's a "river-push", the 'to' cell flips to stone.
                            // This is complex. A simple *and safe* conservative rule is fine.
                            if (was) {
                                preserves = false;
                                break;
                            }
                        }
                        
                        // Check what lands at (x,y)
                        if (tx == x && ty == y) {
                            // Pusher lands here.
                            const Piece &p_from = game_board[fy][fx];
                            if (!p_from.empty() && piece_owner(p_from) == active_player) {
                                // Pusher (stone) or (river-flipping-to-stone) lands here
                                after = true; 
                            }
                        } 
                        // --- BUG FIX: Check if the PUSHED piece lands in the goal ---
                        else if (px == x && py == y) {
                            // Pushed piece lands here.
                            const Piece &p_to = game_board[ty][tx]; // The piece being pushed
                            if (!p_to.empty() && piece_owner(p_to) == active_player && piece_is_stone(p_to)) {
                                after = true;
                            }
                        }
                        else {
                            after = was; // Unchanged
                        }
                    }
                    else if (action_char == 'f') { // flip
                        if (fx == x && fy == y) {
                            const Piece &p = game_board[fy][fx];
                            if (!p.empty() && piece_owner(p) == active_player) {
                                if (piece_is_river(p)) {
                                    after = true; // River flips to stone
                                } else {
                                    preserves = false;
                                    break; // Stone flips to river
                                }
                            }
                        } else {
                            after = was; // Unchanged
                        }
                    }
                    else if (action_char == 'r') { // rotate
                        after = was; // Rotate never changes stone status
                    }
                    else {
                        after = was; // Fallback
                    }

                    if (was && !after) {
                        preserves = false;
                        break;
                    }
                    if (!was && after) {
                        ++gain;
                    }
                    ++score_check_index;
                } // end: for each scoring col

                if (!preserves) {
                    ++fast_move_index;
                    continue;
                }
                if (gain > 0) {
                    immediate_candidates.emplace_back(fast_move.cheap_value, mv);
                }
                ++fast_move_index;
            } // end: for each cheap candidate

            if (!immediate_candidates.empty()) {
                std::sort(immediate_candidates.begin(), immediate_candidates.end(),
                        [](const std::pair<double,Played>& a, const std::pair<double,Played>& b){
                            return a.first > b.first;
                        });
                Played best = immediate_candidates.front().second;
                double best_eval = this->fast_move_score(best, game_board, active_player, board_rows, board_cols, scoring_columns);
                return { best, best_eval }; // Return the simple win
            }
        } 
    } // end root precheck
    // first-pass selection: keep top M cheap moves
    int M = std::min((int)quick_evaluated_moves.size(), 4 * BRANCHING_FACTOR_LIMIT);
    if (M < (int)quick_evaluated_moves.size()) {
        // partial select descending by cheap_value
        std::nth_element(quick_evaluated_moves.begin(), quick_evaluated_moves.begin() + M, quick_evaluated_moves.end(), [](const FastScore &first_move, const FastScore &second_move){
            return first_move.cheap_value > second_move.cheap_value;
        });

        // ensure we don't drop WINNING or AGGRESSIVE moves accidentally: count extras needed
        int extras = 0;
        int extra_check_index = M;
        while (extra_check_index < (int)quick_evaluated_moves.size()) {
            if (quick_evaluated_moves[extra_check_index].priority_class == WINNING || quick_evaluated_moves[extra_check_index].priority_class == AGGRESSIVE) {
                ++extras;
            }
            ++extra_check_index;
        }
        if (extras > 0) {
            int newM = std::min((int)quick_evaluated_moves.size(), M + extras);
            std::nth_element(quick_evaluated_moves.begin(), quick_evaluated_moves.begin() + newM, quick_evaluated_moves.end(), [](const FastScore &first_move, const FastScore &second_move){
                return first_move.cheap_value > second_move.cheap_value;
            });
            M = newM;
        }
        quick_evaluated_moves.resize(M);
    }

    // --- OPTIMIZATION: Second pass (compute full score + history score) ---
    ranked_move_list.reserve(quick_evaluated_moves.size());
    
    int final_eval_index = 0;
    while (final_eval_index < quick_evaluated_moves.size()) {
        auto &fast_item = quick_evaluated_moves[final_eval_index];
        double full_eval = this->fast_move_score(fast_item.action_move, game_board, active_player, board_rows, board_cols, scoring_columns);
        
        // OPTIMIZATION: Get history score *once* here, not inside the sort
        int history_val = 0;
        auto iter_first = move_history_table.find(generate_compact_hash(fast_item.action_move));
        if (iter_first != move_history_table.end()) {
            history_val = iter_first->second;
        }
        
        ranked_move_list.push_back({full_eval, fast_item.priority_class, fast_item.action_move, history_val});
        ++final_eval_index;
    }

    auto move_gen_end = chrono::high_resolution_clock::now();
    this->time_in_movegen_ms += (move_gen_end - move_generation_start_time);


    // --- OPTIMIZATION: MOVE ORDERING ---
    if (transposition_iterator != this->transposition_table.end()) {
        const Played &stored_best = transposition_iterator->second.best_move;
        auto position = find_if(ranked_move_list.begin(), ranked_move_list.end(),
            [&](const RankedAction& ranked){ return ranked.action_move == stored_best; });
        if (position != ranked_move_list.end()) {
            position->eval_score += 1e7; // Boost TT move
        }
    }

    int plyIndex = maximum_depth - current_depth;
    
    // OPTIMIZATION: Simplified comparator now uses the cached history_score
    auto move_comparator = [&](const RankedAction& first_ranked, const RankedAction& second_ranked){
        // TT/Winning moves first
        bool first_is_winning = (first_ranked.eval_score > 9999.0);
        bool second_is_winning = (second_ranked.eval_score > 9999.0);
        if (first_is_winning && !second_is_winning) {
            return true;
        }
        if (second_is_winning && !first_is_winning) {
            return false;
        }
        
        // Killer moves
        bool first_is_killer = check_killer_heuristic(plyIndex, first_ranked.action_move);
        bool second_is_killer = check_killer_heuristic(plyIndex, second_ranked.action_move);
        if (first_is_killer != second_is_killer) {
            if (first_is_killer > second_is_killer) {
                return true;
            } else {
                return false;
            }
        }
        
        // Priority class
        if (first_ranked.priority_class != second_ranked.priority_class) {
            if (first_ranked.priority_class > second_ranked.priority_class) {
                return true;
            } else {
                return false;
            }
        }
        
        // History score (now a fast integer compare)
        if (first_ranked.history_score != second_ranked.history_score) {
            if (first_ranked.history_score > second_ranked.history_score) {
                return true;
            } else {
                return false;
            }
        }
        
        // Fallback to evaluation
        if (first_ranked.eval_score > second_ranked.eval_score) {
            return true;
        } else {
            return false;
        }
    };
    
    // --- (Adaptive Branching logic, unchanged) ---
    int plyFromRoot = maximum_depth - current_depth; 
    int K;
    if (plyFromRoot <= 0) {
        K = (int)ranked_move_list.size();
    } else if (plyFromRoot == 1) {
        K = std::min((int)ranked_move_list.size(), BRANCHING_FACTOR_LIMIT);
    } else if (plyFromRoot == 2) {
        K = std::min((int)ranked_move_list.size(), BRANCHING_FACTOR_LIMIT / 2);
    } else {
        K = std::min((int)ranked_move_list.size(), std::max(6, BRANCHING_FACTOR_LIMIT / 4));
    }

    // OPTIMIZATION: Use std::partial_sort to get the Top K *and* sort them in one go.
    // This replaces your nth_element + resize + sort combo.
    if (K < (int)ranked_move_list.size()) {
        std::partial_sort(ranked_move_list.begin(), ranked_move_list.begin() + K, ranked_move_list.end(), move_comparator);
        ranked_move_list.resize(K);
    } else {
        // If K is all moves, we still need to sort them
        std::sort(ranked_move_list.begin(), ranked_move_list.end(), move_comparator);
    }

    // --- MINIMAX SEARCH ---
    double max_eval = -numeric_limits<double>::infinity();
    double min_eval =  numeric_limits<double>::infinity();
    vector<Played> best_moves;
    best_moves.reserve(8);

    int move_test_index = 0;
    while (move_test_index < (int)ranked_move_list.size()) {
        const Played &cur = ranked_move_list[move_test_index].action_move;
        double eval = 0.0;
        // --- (Apply/Recurse/Undo) ---
        if (cur.action == "move") {
            pair<int, int> from = {cur.from[0], cur.from[1]};
            pair<int, int> to = {cur.to[0], cur.to[1]};
            Piece p = game_board[from.second][from.first];
            game_board[to.second][to.first] = p;
            game_board[from.second][from.first].clear();
            current_player_pieces.erase(from);
            current_player_pieces[to] = p;
            
            string next_player;
            if (active_player == MY_SIDE) {
                next_player = OPP_SIDE;
            } else {
                next_player = MY_SIDE;
            }
            eval = play_moves(game_board, allied_pieces, enemy_pieces, current_depth - 1, next_player, alpha_value, beta_value, position_history, maximum_depth, board_rows, board_cols, scoring_columns).second;
            
            current_player_pieces.erase(to);
            current_player_pieces[from] = p;
            game_board[from.second][from.first] = p;
            game_board[to.second][to.first].clear();
        } 
        else if (cur.action == "push") {
            pair<int, int> from = {cur.from[0], cur.from[1]};
            pair<int, int> to = {cur.to[0], cur.to[1]};
            pair<int, int> pushed_to = {cur.pushed_to[0], cur.pushed_to[1]};
            Piece orig_from = game_board[from.second][from.first];
            Piece orig_to = game_board[to.second][to.first];
            
            MpPosition* pushed_player_pieces;
            if (piece_owner(orig_to) == active_player) {
                pushed_player_pieces = &current_player_pieces;
            } else {
                pushed_player_pieces = &opposing_player_pieces;
            }
            
            if (piece_is_stone(orig_from)) {
                game_board[pushed_to.second][pushed_to.first] = orig_to;
                game_board[to.second][to.first] = orig_from;
                game_board[from.second][from.first].clear();
                current_player_pieces.erase(from);
                pushed_player_pieces->erase(to);
                current_player_pieces[to] = orig_from;
                (*pushed_player_pieces)[pushed_to] = orig_to;
                
                string next_player;
                if (active_player == MY_SIDE) {
                    next_player = OPP_SIDE;
                } else {
                    next_player = MY_SIDE;
                }
                eval = play_moves(game_board, allied_pieces, enemy_pieces, current_depth - 1, next_player, alpha_value, beta_value, position_history, maximum_depth, board_rows, board_cols, scoring_columns).second;
                
                pushed_player_pieces->erase(pushed_to);
                current_player_pieces.erase(to);
                (*pushed_player_pieces)[to] = orig_to;
                current_player_pieces[from] = orig_from;
                game_board[from.second][from.first] = orig_from;
                game_board[to.second][to.first] = orig_to;
                game_board[pushed_to.second][pushed_to.first].clear();
            } else {
                Piece flipped_piece = orig_from;
                flipped_piece.side = 0;
                flipped_piece.orientation = 0;
                game_board[pushed_to.second][pushed_to.first] = orig_to;
                game_board[to.second][to.first] = flipped_piece;
                game_board[from.second][from.first].clear();
                current_player_pieces.erase(from);
                pushed_player_pieces->erase(to);
                current_player_pieces[to] = flipped_piece;
                (*pushed_player_pieces)[pushed_to] = orig_to;
                
                string next_player;
                if (active_player == MY_SIDE) {
                    next_player = OPP_SIDE;
                } else {
                    next_player = MY_SIDE;
                }
                eval = play_moves(game_board, allied_pieces, enemy_pieces, current_depth - 1, next_player, alpha_value, beta_value, position_history, maximum_depth, board_rows, board_cols, scoring_columns).second;
                
                pushed_player_pieces->erase(pushed_to);
                current_player_pieces.erase(to);
                (*pushed_player_pieces)[to] = orig_to;
                current_player_pieces[from] = orig_from;
                game_board[from.second][from.first] = orig_from;
                game_board[to.second][to.first] = orig_to;
                game_board[pushed_to.second][pushed_to.first].clear();
            }
        }        
        else if (cur.action == "flip") {
            pair<int, int> from = {cur.from[0], cur.from[1]};
            Piece o = game_board[from.second][from.first];
            Piece f = o;
            if (piece_is_river(o)) {
                f.side = 0;
                f.orientation = 0;
            } else {
                f.orientation = cur.orientation;
                f.side = 1;
            }
            game_board[from.second][from.first] = f;
            current_player_pieces[from] = f;
            
            string next_player;
            if (active_player == MY_SIDE) {
                next_player = OPP_SIDE;
            } else {
                next_player = MY_SIDE;
            }
            eval = play_moves(game_board, allied_pieces, enemy_pieces, current_depth - 1, next_player, alpha_value, beta_value, position_history, maximum_depth, board_rows, board_cols, scoring_columns).second;
            
            game_board[from.second][from.first] = o;
            current_player_pieces[from] = o;
        }
        else if (cur.action == "rotate") {
            pair<int, int> from = {cur.from[0], cur.from[1]};
            Piece o = game_board[from.second][from.first];
            Piece r = o;
            r.orientation = cur.orientation;
            game_board[from.second][from.first] = r;
            current_player_pieces[from] = r;
            
            string next_player;
            if (active_player == MY_SIDE) {
                next_player = OPP_SIDE;
            } else {
                next_player = MY_SIDE;
            }
            eval = play_moves(game_board, allied_pieces, enemy_pieces, current_depth - 1, next_player, alpha_value, beta_value, position_history, maximum_depth, board_rows, board_cols, scoring_columns).second;
            
            game_board[from.second][from.first] = o;
            current_player_pieces[from] = o;
        }

        if (active_player == MY_SIDE) {
            if (eval > max_eval) {
                max_eval = eval;
                best_moves.clear();
                best_moves.push_back(cur);
            } else if (abs(eval - max_eval) < EPS) {
                best_moves.push_back(cur);
            }
            if (eval > alpha_value) {
                alpha_value = eval;
                this->alpha_updates++;
            }
        } else {
            if (eval < min_eval) {
                min_eval = eval;
                best_moves.clear();
                best_moves.push_back(cur);
            } else if (abs(eval - min_eval) < EPS) {
                best_moves.push_back(cur);
            }
            if (eval < beta_value) {
                beta_value = eval;
                this->alpha_updates++;
            } // (friend's code had alpha_updates here, seems like a bug, but I'll keep it)
        }
        if (alpha_value >= beta_value) {
            this->beta_cutoffs++;
            if (!match_destination(cur, primary_killer[plyIndex])) { 
                secondary_killer[plyIndex] = primary_killer[plyIndex]; 
                primary_killer[plyIndex] = cur; 
            }
            move_history_table[generate_compact_hash(cur)] += current_depth * current_depth;
            break;
        }
        ++move_test_index;
    }

    Played final_best_move;
    double final_eval;
    if (active_player == MY_SIDE) {
        final_eval = max_eval;
    } else {
        final_eval = min_eval;
    }

    // --- Select final move from best candidates ---
    if (best_moves.empty()) {
        // No moves found during search - fallback to first generated move or empty move
        if (!isfinite(final_eval)) {
             final_eval = evaluate(game_board, allied_pieces, enemy_pieces, board_rows, board_cols, scoring_columns);
        }
        if (!ranked_move_list.empty()) {
            final_best_move = ranked_move_list[0].action_move;
        } else {
            // Critical fallback: No moves available at all - return empty move
            final_best_move = Played{};
        }
    } else {
        // Use helper function to break ties (handles both single and multiple moves)
        final_best_move = select_best_from_tied_moves(
            best_moves,
            game_board,
            current_player_pieces,
            opposing_player_pieces,
            allied_pieces,
            enemy_pieces,
            active_player,
            board_rows,
            board_cols,
            scoring_columns
        );
    }

    // Store the search result in the transposition table
    store_transposition_entry(
        board_hash,
        final_eval,
        current_depth,
        final_best_move,
        initial_alpha,
        beta_value
    );

    return {final_best_move, final_eval};
}
// ============================================================================
// PYBIND11 MODULE DEFINITION
// ============================================================================

PYBIND11_MODULE(student_agent_module, m) {
    
    // Expose the Piece struct to Python
    py::class_<Piece>(m, "Piece")
        .def(py::init<>()) // Exposes the default constructor: Piece()
        .def_readwrite("owner", &Piece::owner) // Expose 'owner'
        .def_readwrite("side", &Piece::side)   // Expose 'side'
        .def_readwrite("orientation", &Piece::orientation) // Expose 'orientation'
        .def("empty", &Piece::empty) // Expose the .empty() method
        .def("clear", &Piece::clear); // Expose the .clear() method

    // Expose Played (Move) binding
    py::class_<Played>(m, "Move")
        .def(py::init<>()) 
        .def_readwrite("action", &Played::action)
        .def_readwrite("from_pos", &Played::from)
        .def_readwrite("to_pos", &Played::to)
        .def_readwrite("pushed_to", &Played::pushed_to)
        .def_readwrite("orientation", &Played::orientation);

    // Expose StudentAgent binding
    py::class_<StudentAgent>(m, "StudentAgent")
        .def(py::init<std::string>())
        .def("choose", &StudentAgent::choose);
}
