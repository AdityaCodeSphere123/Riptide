// student_agent.cpp
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include <algorithm>
#include <queue>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include <map>
#include <iostream>
#include <iomanip> // <<< LOG: Added for std::setw, etc.
#include <array>
#include <random> // For Zobrist initialization
#include "student_agent.hpp"

using std::pair;
using std::string;
using std::vector;
using std::set;
using std::queue;

namespace py = pybind11;

static inline bool in_bounds(int x, int y, int cols, int rows) {
    return x >= 0 && x < cols && y >= 0 && y < rows;
}
static inline int score_col_start(int cols) {
    const int w = 4;
    return std::max(0, (cols - w) / 2);
}
static inline bool in_score_cols(int x, int cols) {
    int s = score_col_start(cols);
    return (x >= s && x < s + 4);
}
static inline bool is_my_score_cell(int x, int y, const string& me, int rows, int cols) {
    if (!in_score_cols(x, cols)) return false;
    return (me == "circle") ? (y == 2) : (y == rows - 3);
}
static inline bool is_opponent_score_cell(int x, int y, const string& me, int rows, int cols) {
    if (!in_score_cols(x, cols)) return false;
    return (me == "circle") ? (y == rows - 3) : (y == 2);
}
static const vector<pair<int,int>> DIRS {{1,0},{-1,0},{0,1},{0,-1}};

static void scan_line_landings(const Board& board, int rx, int ry, int cols, int rows,
                               const string& mover_owner_block_check,
                               vector<pair<int,int>>& landings) {
    const auto& river = board[ry][rx];
    if (river.empty() || river.at("side") != "river") return;
    const string orientation = river.at("orientation");
    vector<pair<int,int>> flow_dirs = (orientation == "horizontal")
                                      ? vector<pair<int,int>>{{1,0},{-1,0}}
                                      : vector<pair<int,int>>{{0,1},{0,-1}};
    for (auto fd : flow_dirs) {
        int cx = rx + fd.first;
        int cy = ry + fd.second;
        while (in_bounds(cx, cy, cols, rows)) {
            if (is_opponent_score_cell(cx, cy, mover_owner_block_check, rows, cols)) break;
            const auto& cell = board[cy][cx];
            if (cell.empty()) {
                landings.emplace_back(cx, cy);
                cx += fd.first; cy += fd.second;
            } else {
                break;
            }
        }
    }
}
static vector<pair<int,int>> river_network_landings(const Board& board,
                                                    int enter_x, int enter_y,
                                                    int cols, int rows,
                                                    const string& mover_owner_block_check) {
    vector<pair<int,int>> landings;
    set<pair<int,int>> seen;
    queue<pair<int,int>> q;
    q.push({enter_x, enter_y});
    seen.insert({enter_x, enter_y});
    while (!q.empty()) {
        auto [rx, ry] = q.front(); q.pop();
        if (!in_bounds(rx, ry, cols, rows)) continue;
        const auto& cell = board[ry][rx];
        if (cell.empty() || cell.at("side") != "river") continue;
        scan_line_landings(board, rx, ry, cols, rows, mover_owner_block_check, landings);
        const string orientation = cell.at("orientation");
        vector<pair<int,int>> flow_dirs = (orientation == "horizontal")
                                          ? vector<pair<int,int>>{{1,0},{-1,0}}
                                          : vector<pair<int,int>>{{0,1},{0,-1}};
        for (auto fd : flow_dirs) {
            int cx = rx + fd.first;
            int cy = ry + fd.second;
            if (!in_bounds(cx, cy, cols, rows)) continue;
            const auto& next = board[cy][cx];
            if (is_opponent_score_cell(cx, cy, mover_owner_block_check, rows, cols))
                continue;
            if (!next.empty() && next.at("side") == "river") {
                if (!seen.count({cx, cy})) {
                    seen.insert({cx, cy});
                    q.push({cx, cy});
                }
            }
        }
    }
    std::sort(landings.begin(), landings.end());
    landings.erase(std::unique(landings.begin(), landings.end()), landings.end());
    return landings;
}
// If all 4 of my scoring cells are occupied by my pieces (stone or river),
// flip one of my HORIZONTAL rivers there into a stone.
static Move flip_horiz_river_when_full_row(const Board& board,
                                           const std::string& MY_SIDE,
                                           int rows, int cols) {
    const int s = score_col_start(cols);
    const int y = (MY_SIDE == "circle") ? 2 : (rows - 3);

    // 1) Require all four scoring cells to be occupied by ME
    for (int x = s; x < s + 4; ++x) {
        const auto& c = board[y][x];
        if (c.empty()) return Move{};
        if (c.at("owner") != MY_SIDE) return Move{};
    }

    // 2) Flip one horizontal river → stone (one per turn)
    for (int x = s; x < s + 4; ++x) {
        const auto& c = board[y][x];
        if (c.at("side") == "river") {
            return Move{"flip", {x,y}, {x,y}, {}, ""}; // orientation unused when river→stone
        }
    }
    return Move{};
}

static Move find_one_move_score(const Board& board,
                                const PieceMap& my_pieces,
                                int rows, int cols,
                                const string& MY_SIDE) {
    for (const auto& pr : my_pieces) {
        int x = pr.first.first, y = pr.first.second;
        if (is_my_score_cell(x, y, MY_SIDE, rows, cols)) continue;
        const auto& piece = pr.second;
        if (piece.at("side") != "stone") continue;
        for (auto d : DIRS) {
            int nx = x + d.first, ny = y + d.second;
            if (!in_bounds(nx, ny, cols, rows)) continue;
            if (!board[ny][nx].empty()) continue;
            if (is_my_score_cell(nx, ny, MY_SIDE, rows, cols)) {
                return Move{"move", {x,y}, {nx,ny}, {}, ""};
            }
        }
    }
    for (const auto& pr : my_pieces) {
        int x = pr.first.first, y = pr.first.second;
        if (is_my_score_cell(x, y, MY_SIDE, rows, cols)) continue;
        const auto& piece = pr.second;
        if (piece.at("side") != "stone") continue;
        for (auto d : DIRS) {
            int rx = x + d.first, ry = y + d.second;
            if (!in_bounds(rx, ry, cols, rows)) continue;
            if (board[ry][rx].empty() || board[ry][rx].at("side") != "river") continue;
            auto landings = river_network_landings(board, rx, ry, cols, rows, MY_SIDE);
            for (auto [lx, ly] : landings) {
                if (is_my_score_cell(lx, ly, MY_SIDE, rows, cols)) {
                    return Move{"move", {x,y}, {lx,ly}, {}, ""};
                }
            }
        }
    }
    return Move{};
}

struct Threat {
    int sx=-1, sy=-1;
    bool via_simple=false;
    int enter_rx=-1, enter_ry=-1;
    vector<pair<int,int>> river_nodes_on_path;
};
static bool opponent_can_simple_score(const Board& board,
                                      int x, int y, int rows, int cols,
                                      const string& OPP_SIDE) {
    for (auto d : DIRS) {
        int nx = x + d.first, ny = y + d.second;
        if (!in_bounds(nx, ny, cols, rows)) continue;
        if (!board[ny][nx].empty()) continue;
        if (is_my_score_cell(nx, ny, OPP_SIDE, rows, cols)) return true;
    }
    return false;
}
static bool opponent_can_river_score(const Board& board,
                                     int x, int y, int rows, int cols,
                                     const string& OPP_SIDE,
                                     Threat& out) {
    for (auto d : DIRS) {
        int rx = x + d.first, ry = y + d.second;
        if (!in_bounds(rx, ry, cols, rows)) continue;
        if (board[ry][rx].empty() || board[ry][rx].at("side") != "river") continue;
        auto landings = river_network_landings(board, rx, ry, cols, rows, OPP_SIDE);
        for (auto [lx, ly] : landings) {
            if (is_my_score_cell(lx, ly, OPP_SIDE, rows, cols)) {
                set<pair<int,int>> seen;
                queue<pair<int,int>> q;
                q.push({rx,ry});
                seen.insert({rx,ry});
                vector<pair<int,int>> used;
                while (!q.empty()) {
                    auto [cx, cy] = q.front(); q.pop();
                    const auto& cell = board[cy][cx];
                    if (cell.empty() || cell.at("side") != "river") continue;
                    used.push_back({cx,cy});
                    const string orientation = cell.at("orientation");
                    auto fdirs = (orientation == "horizontal")
                                 ? vector<pair<int,int>>{{1,0},{-1,0}}
                                 : vector<pair<int,int>>{{0,1},{0,-1}};
                    for (auto fd : fdirs) {
                        int nx = cx + fd.first, ny = cy + fd.second;
                        if (!in_bounds(nx, ny, cols, rows)) continue;
                        if (is_opponent_score_cell(nx, ny, OPP_SIDE, rows, cols)) continue;
                        const auto& nxt = board[ny][nx];
                        if (!nxt.empty() && nxt.at("side") == "river" && !seen.count({nx,ny})) {
                            seen.insert({nx,ny});
                            q.push({nx,ny});
                        }
                    }
                }
                out.enter_rx = rx; out.enter_ry = ry;
                out.river_nodes_on_path = used;
                return true;
            }
        }
    }
    return false;
}
static bool find_one_move_threat(const Board& board,
                                 const PieceMap& opp_pieces,
                                 int rows, int cols,
                                 const string& OPP_SIDE,
                                 Threat& out) {
    for (const auto& pr : opp_pieces) {
        int x = pr.first.first, y = pr.first.second;
        const auto& piece = pr.second;
        if (piece.at("side") != "stone") continue;
        if (opponent_can_simple_score(board, x, y, rows, cols, OPP_SIDE)) {
            out.sx = x; out.sy = y; out.via_simple = true; return true;
        }
        if (opponent_can_river_score(board, x, y, rows, cols, OPP_SIDE, out)) {
            out.sx = x; out.sy = y; out.via_simple = false; return true;
        }
    }
    return false;
}
static Move build_blocking_move(const Board& board,
                                const PieceMap& my_pieces,
                                const Threat& th,
                                int rows, int cols,
                                const string& MY_SIDE,
                                const string& OPP_SIDE) {
    if (!is_my_score_cell(th.sx, th.sy, OPP_SIDE, rows, cols)) {
        for (auto d : DIRS) {
            int ax = th.sx - d.first;
            int ay = th.sy - d.second;
            int bx = th.sx + d.first;
            int by = th.sy + d.second;
            if (!in_bounds(ax, ay, cols, rows) || !in_bounds(bx, by, cols, rows)) continue;
            if (!board[ay][ax].empty() &&
                board[ay][ax].at("side") == "stone" &&
                board[ay][ax].at("owner") == MY_SIDE &&
                board[by][bx].empty() &&
                !is_my_score_cell(bx, by, OPP_SIDE, rows, cols)) {
                return Move{"push", {ax,ay}, {th.sx,th.sy}, {bx,by}, ""};
            }
        }
        for (auto d : DIRS) {
            int rx = th.sx - d.first;
            int ry = th.sy - d.second;
            if (!in_bounds(rx, ry, cols, rows)) continue;
            if (board[ry][rx].empty() || board[ry][rx].at("side") != "river" || board[ry][rx].at("owner") != MY_SIDE)
                continue;
            auto landings = river_network_landings(board, th.sx, th.sy, cols, rows, OPP_SIDE);
            for (auto [lx, ly] : landings) {
                if (!is_my_score_cell(lx, ly, OPP_SIDE, rows, cols)) {
                    return Move{"push", {rx,ry}, {th.sx,th.sy}, {lx,ly}, ""};
                }
            }
        }
    }
    for (auto [rx, ry] : th.river_nodes_on_path) {
        if (!in_bounds(rx, ry, cols, rows)) continue;
        if (!board[ry][rx].empty() &&
            board[ry][rx].at("side") == "river" &&
            board[ry][rx].at("owner") == MY_SIDE) {
            return Move{"rotate", {rx,ry}, {rx,ry}, {}, ""};
        }
    }
    return Move{};
}
static Move find_tactical_move(const StudentAgent& self,
                               const Board& board,
                               const PieceMap& my_pieces,
                               const PieceMap& opp_pieces,
                               int rows, int cols) {
    if (Move m = find_one_move_score(board, my_pieces, rows, cols, self.MY_SIDE); !m.action.empty())
        return m;
    Threat th;
    if (find_one_move_threat(board, opp_pieces, rows, cols, self.OPP_SIDE, th)) {
        if (Move b = build_blocking_move(board, my_pieces, th, rows, cols, self.MY_SIDE, self.OPP_SIDE); !b.action.empty())
            return b;
    }
    return Move{};
}
static bool collect_reachable_from_rivers(
        const Board& board,
        queue<pair<int,int>> sources,  // initial river cells
        int rows, int cols,
        const string& MY_SIDE) {       // <-- renamed for clarity

    set<pair<int,int>> seen;

    while (!sources.empty()) {
        auto [sx, sy] = sources.front(); 
        sources.pop();

        if (!in_bounds(sx, sy, cols, rows)) continue;

        const auto& cell = board[sy][sx];
        if (cell.empty()) continue;

        // 1. If we find one of my stones, return true immediately
        if (is_my_score_cell(sx, sy, MY_SIDE, rows, cols)) {
            return true;
        }

        // 2. Continue flood-fill only through rivers
        if (cell.at("side") != "river") continue;
        if (seen.count({sx,sy})) continue;
        seen.insert({sx,sy});

        // Explore in flow directions
        const string orientation = cell.at("orientation");
        vector<pair<int,int>> flow_dirs = (orientation == "horizontal")
                                          ? vector<pair<int,int>>{{1,0},{-1,0}}
                                          : vector<pair<int,int>>{{0,1},{0,-1}};
        for (auto [dx,dy] : flow_dirs) {
            int nx = sx + dx, ny = sy + dy;
            if (!in_bounds(nx, ny, cols, rows)) continue;

            const auto& ncell = board[ny][nx];
            if (!ncell.empty() && !seen.count({nx,ny})) {
                sources.push({nx,ny});
            }
        }
    }

    return false;
}

// ----- scoring-area FSM step (O(1)), only when there is a real demand -----
static bool my_adjacent_outside_wants(const Board& board,
                                      int rows, int cols,
                                      const string& MY_SIDE, const string& OPP_SIDE,
                                      int x_goal, int y_goal, PieceMap& my_pieces) {
    for (auto [dx,dy] : DIRS) {
        int ax = x_goal + dx, ay = y_goal + dy;
        if (!in_bounds(ax, ay, cols, rows)) continue;
        if (is_my_score_cell(ax, ay, MY_SIDE, rows, cols)) continue;
        const auto& c = board[ay][ax];
        if (!c.empty() && c.at("owner") == MY_SIDE)
            return true;
    }
    return false;
}

static Move scoring_fsm_step(const Board& board,
                             const string& MY_SIDE, const string& OPP_SIDE,
                             int rows, int cols, PieceMap& my_pieces) {
    const int s = score_col_start(cols);
    const int y = (MY_SIDE == "circle") ? 2 : (rows - 3);

    for (int x = s; x < s + 4; ++x) {
        const auto& c = board[y][x];
        if (!c.empty() && c.at("owner") != MY_SIDE) return Move{}; // opponent in our scoring row -> skip DB entirely
    }

    bool occ[4] = {false,false,false,false};
    for (int i = 0; i < 4; ++i) {
        const auto& cell = board[y][s+i];
        if (!cell.empty() && cell.at("owner") == MY_SIDE && cell.at("side") == "stone")
            occ[i] = true;
    }

    for (int pos = 0; pos < 4; ++pos) {
        int xg = s + pos;
        const auto& goal = board[y][xg];

        if (!my_adjacent_outside_wants(board, rows, cols, MY_SIDE, OPP_SIDE, xg, y,my_pieces))
            continue;

        if (!occ[pos]) return Move{}; // demanded slot already empty -> one-move scorer will handle

        vector<int> empties;
        for (int i = 0; i < 4; ++i) if (!occ[i]) empties.push_back(i);
        if (empties.empty()) return Move{}; // full row -> cannot free without leaving

        int best_e = -1, best_dist = 1e9;
        int best_from = -1, best_to = -1;

        for (int e : empties) {
            if (e == pos) continue;
            int from = (e < pos) ? (e + 1) : (e - 1);
            if (from < 0 || from >= 4) continue;
            if (!occ[from]) continue; // ensure we slide an actual stone into the empty
            int dist = std::abs(e - pos);
            if (dist < best_dist || (dist == best_dist && e < best_e)) {
                best_dist = dist;
                best_e = e;
                best_from = from;
                best_to = e;
            }
        }

        if (best_from != -1) {
            return Move{"move", {s + best_from, y}, {s + best_to, y}, {}, ""};
        }
    }

    return Move{};
}

// --- Zobrist Helper Implementations ---
int StudentAgent::get_piece_index(const Piece& piece) {
    const string& owner = piece.at("owner");
    const string& side = piece.at("side");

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

void StudentAgent::initialize_zobrist_table() {
    const int NUM_SQUARES = 13 * 12;
    const int NUM_PIECE_TYPES = 6;
    std::mt19937_64 rng(1337); // Use a fixed seed for deterministic hashing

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

Move StudentAgent::choose(const Board& board, int rows, int cols,
    const std::vector<int>&,
    float current_player_time, float) {


double time_left = (current_player_time > 0.0f) ? current_player_time : 60.0;
int depth = (time_left <= 4.0 ? 2 : (time_left <= 8.0 ? 3 : 4));

PieceMap my_pieces, opp_pieces;
for (int y = 0; y < rows; ++y) {
for (int x = 0; x < cols; ++x) {
if (!board[y][x].empty()) {
(board[y][x].at("owner") == this->MY_SIDE ? my_pieces : opp_pieces)[{x, y}] = board[y][x];
}
}
}
if (Move m = flip_horiz_river_when_full_row(board, this->MY_SIDE, rows, cols); !m.action.empty()) {
    return m;
}
// Add current board hash to history so the minimax search can detect draws
uint64_t current_hash = calculate_zobrist_hash(board, rows, cols);
game_history_hashes.insert(current_hash);

// 3. Call Minimax to find the best move
Board search_board = board;
int search_depth = depth;

// <<< LOG: Reset counters and print search start message >>>
this->nodes_visited = 0; 
this->internal_nodes_visited = 0; // <<< ADDED
this->beta_cutoffs = 0;           // <<< ADDED
this->alpha_updates = 0;          // <<< ADDED
this->time_in_evaluate_ms = std::chrono::duration<double, std::milli>::zero();
this->time_in_movegen_ms = std::chrono::duration<double, std::milli>::zero();
this->root_move_logs.clear(); // <<< ADDED: Clear root move logs
std::cerr << "Starting search (Depth=" << search_depth << ", TimeLeft=" << time_left << "s)..." << std::endl;

// <<< MODIFIED: Call new minimax and capture MinimaxResult >>>
MinimaxResult result = this->minimax(search_board, my_pieces, opp_pieces, depth, this->MY_SIDE, -1e9, 1e9, game_history_hashes, search_depth);
Move best_move = result.best_move;

// <<< MODIFIED LOGGING BLOCK >>>
std::cerr << "Search Complete. Total Nodes Visited: " << this->nodes_visited << std::endl;

// <<< NEW: Add logging for the Principal Variation (Best Branch) >>>
std::cerr << "  >> Best Eval: " << std::fixed << std::setprecision(4) << result.eval << std::endl;
std::cerr << "  >> Best Branch (Principal Variation):" << std::endl;
if (result.principal_variation.empty()) {
    std::cerr << "     (No PV found - likely depth 0 or immediate result)" << std::endl;
} else {
    std::string indent = "     ";
    std::string player = this->MY_SIDE;
    for (const auto& mv : result.principal_variation) {
        std::string from_str = "(" + std::to_string(mv.from[0]) + "," + std::to_string(mv.from[1]) + ")";
        std::string to_str = "(" + std::to_string(mv.to[0]) + "," + std::to_string(mv.to[1]) + ")";
        std::cerr << indent << "-> " << player.substr(0,3) << ": " << mv.action << " " << from_str << " to " << to_str << std::endl;
        indent += "  "; // Indent sub-moves
        player = (player == this->MY_SIDE) ? this->OPP_SIDE : this->MY_SIDE; // Alternate player
    }
}
// <<< END NEW LOGGING BLOCK >>>

double cutoff_rate = 0.0;
if (this->internal_nodes_visited > 0) {
cutoff_rate = static_cast<double>(this->beta_cutoffs) / static_cast<double>(this->internal_nodes_visited);
}
std::cerr << "  >> Internal Nodes:   " << this->internal_nodes_visited << std::endl;
std::cerr << "  >> Alpha Updates:    " << this->alpha_updates << std::endl;
std::cerr << "  >> Beta Cutoffs:     " << this->beta_cutoffs << std::endl;
std::cerr << "  >> Cutoff Rate:      " << std::fixed << std::setprecision(4) << cutoff_rate << std::endl;

std::cerr << "  >> Time in move generation: " << this->time_in_movegen_ms.count() << " ms" << std::endl;
std::cerr << "  >> Time in evaluate():      " << this->time_in_evaluate_ms.count() << " ms" << std::endl;

// <<< ADDED: Root Move Evaluation Logging >>>
std::cerr << "--- Root Move Evaluations (Sorted by Eval) ---" << std::endl;
std::sort(this->root_move_logs.begin(), this->root_move_logs.end(), [](const auto& a, const auto& b) {
    return a.eval > b.eval; // Descending order for 'max' player
});

//std::cerr << std::fixed << std::setprecision(2);
for (size_t i = 0; i < this->root_move_logs.size(); ++i) {
    const auto& log = this->root_move_logs[i];
    std::string from_str = "(" + std::to_string(log.mv.from[0]) + "," + std::to_string(log.mv.from[1]) + ")";
    std::string to_str = "(" + std::to_string(log.mv.to[0]) + "," + std::to_string(log.mv.to[1]) + ")";
    
}
std::cerr.unsetf(std::ios_base::floatfield); // Unset fixed precision
std::cerr.precision(6); // Reset precision to default
// <<< END MODIFIED LOGGING BLOCK >>>

// 4. Apply the chosen move to a temporary board to get the next state
Board next_board_state = board;
// ... (rest of move application logic is unchanged) ...

if (best_move.action == "move") {
std::pair<int, int> from = {best_move.from[0], best_move.from[1]};
std::pair<int, int> to   = {best_move.to[0], best_move.to[1]};

Piece piece_to_move = next_board_state[from.second][from.first];
next_board_state[to.second][to.first] = piece_to_move;
next_board_state[from.second][from.first].clear();

} else if (best_move.action == "push") {
std::pair<int, int> from = {best_move.from[0], best_move.from[1]};
std::pair<int, int> to   = {best_move.to[0],   best_move.to[1]};
std::pair<int, int> pushed_to = {best_move.pushed_to[0], best_move.pushed_to[1]};

Piece pushing_piece = next_board_state[from.second][from.first];
Piece pushed_piece  = next_board_state[to.second][to.first];

next_board_state[pushed_to.second][pushed_to.first] = pushed_piece;

// If a river pushes, it turns into a stone
if (pushing_piece.at("side") == "river") {
pushing_piece["side"] = "stone";
pushing_piece.erase("orientation");
}

next_board_state[to.second][to.first] = pushing_piece;
next_board_state[from.second][from.first].clear();

} else if (best_move.action == "flip") {
std::pair<int, int> from = {best_move.from[0], best_move.from[1]};
Piece& piece_to_flip = next_board_state[from.second][from.first];

if (piece_to_flip.at("side") == "river") {
piece_to_flip["side"] = "stone";
piece_to_flip.erase("orientation");
} else {
piece_to_flip["side"] = "river";
piece_to_flip["orientation"] = best_move.orientation;
}

} else if (best_move.action == "rotate") {
std::pair<int, int> from = {best_move.from[0], best_move.from[1]};
next_board_state[from.second][from.first]["orientation"] = best_move.orientation;
}

// 5. Store the hash of the resulting position for future turns
uint64_t next_hash = calculate_zobrist_hash(next_board_state, rows, cols);
game_history_hashes.insert(next_hash);

// 6. Return the best move for the game engine to execute
return best_move;
}

PYBIND11_MODULE(student_agent_module, m) {
// ... (unchanged)
py::class_<Move>(m, "Move")
.def(py::init<>())
.def_readwrite("action", &Move::action)
.def_readwrite("from_pos", &Move::from)
.def_readwrite("to_pos", &Move::to)
.def_readwrite("pushed_to", &Move::pushed_to)
.def_readwrite("orientation", &Move::orientation);

py::class_<StudentAgent>(m, "StudentAgent")
.def(py::init<std::string>())
.def("choose", &StudentAgent::choose);
}