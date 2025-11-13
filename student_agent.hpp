#ifndef STUDENT_AGENT_HPP
#define STUDENT_AGENT_HPP

#include <vector>
#include <map>
#include <string>
#include <set>
#include <utility> 
#include <cstdint> 
#include <random>  
#include <unordered_map> 
#include <chrono> // <-- Added for logging

// --- Type Definitions ---
struct Piece {
    // owner: 0 = none/empty, 1 = circle, 2 = square
    uint8_t owner = 0;
    // side: 0 = stone, 1 = river
    uint8_t side = 0;
    // orientation: 0 = none, 1 = horizontal, 2 = vertical
    uint8_t orientation = 0;
    // compat methods used by existing code
    bool empty() const { return owner == 0; }
    void clear() { owner = 0; side = 0; orientation = 0; }
};
using MpPosition = std::map<std::pair<int, int>, Piece>;
using GameBoard = std::vector<std::vector<Piece>>;

// --- Played struct ---
struct Played {
    std::string action;
    std::vector<int> from;
    std::vector<int> to;
    std::vector<int> pushed_to;
    std::uint8_t orientation;

    // Add a simple equality operator for TT and killer moves
    bool operator==(const Played& o) const {
        if (action != o.action || from != o.from || to != o.to) return false;
        if (action == "push") return pushed_to == o.pushed_to;
        if (action == "flip") return orientation == o.orientation;
        return true;
    }
};

// --- TT Types ---
enum NodeType { EXACT, LOWER_BOUND, UPPER_BOUND };

struct TranspositionTble {
    double score;
    int depth;
    Played best_move;
    NodeType type;
};

// --- Helper Function Declarations ---
bool in_bounds(int x, int y, int cols, int rows);
bool piece_is_river(const Piece &p);
bool piece_is_stone(const Piece &p);
const std::string piece_owner(const Piece &p);
const std::string piece_orientation(const Piece &p);
bool is_my_score_cell(int x, int y, const std::string& player, int rows, const std::vector<int>& score_cols);
bool is_opponent_score_cell(int x, int y, const std::string& player, int rows, const std::vector<int>& score_cols);
inline uint8_t owner_str_to_code(const std::string &s) {
    if (s == "circle") return 1;
    if (s == "square") return 2;
    return 0;
}
inline std::string owner_code_to_str(uint8_t c) {
    if (c == 1) return "circle";
    if (c == 2) return "square";
    return std::string();
}
inline uint8_t orientation_str_to_code(const std::string &s) {
    if (s == "horizontal") return 1;
    if (s == "vertical") return 2;
    return 0;
}
inline std::string orientation_code_to_str(uint8_t o) {
    if (o == 1) return "horizontal";
    if (o == 2) return "vertical";
    return std::string();
}

// convenience setters used in many places
inline void set_piece_owner(Piece &p, const std::string &owner) { p.owner = owner_str_to_code(owner); }
inline void set_piece_side(Piece &p, const std::string &side_str) { p.side = (side_str == "river") ? 1 : 0; }
inline void set_piece_orientation(Piece &p, const std::uint8_t &ori) { p.orientation = ori; }

// --- Agent Class Definition ---
class StudentAgent {
public:
    StudentAgent(std::string side);

    Played choose(const GameBoard& board, 
                int rows, 
                int cols, 
                const std::vector<int>& score_cols, 
                float current_player_time, 
                float opponent_time);

// Make members public for minimax.cpp to access
// private: 
    // --- Member Variables ---
    std::string MY_SIDE;
    std::string OPP_SIDE;
    
    std::vector<std::vector<uint64_t>> zobrist_table;
    std::set<uint64_t> game_history_hashes;
    std::mt19937_64 rng; 

    // Dynamic heuristic grids
    std::vector<std::vector<int>> distance_grid_circle;
    std::vector<std::vector<int>> distance_grid_square;
    std::vector<std::vector<double>> gradient_circle; // <-- NEW
    std::vector<std::vector<double>> gradient_square; // <-- NEW

    std::unordered_map<uint64_t, TranspositionTble> transposition_table;

    // --- NEW: Logging members from friend's code ---
    uint64_t nodes_visited;
    uint64_t internal_nodes_visited;
    uint64_t beta_cutoffs;
    uint64_t alpha_updates;
    std::chrono::duration<double, std::milli> time_in_evaluate_ms;
    std::chrono::duration<double, std::milli> time_in_movegen_ms;

    // --- Core AI Functions (Declarations only) ---
    std::pair<Played, double> play_moves(
        GameBoard& board,
        MpPosition& my_pieces,
        MpPosition& opp_pieces,
        int depth,
        std::string owner,
        double alpha,
        double beta,
        const std::set<uint64_t>& history,
        int search_depth,
        int rows, int cols, const std::vector<int>& score_cols
    );

    double evaluate(
        GameBoard& board,
        MpPosition& my_pieces,
        MpPosition& opp_pieces,
        int rows, int cols, const std::vector<int>& score_cols
    );

    double fast_move_score(
        const Played& m,
        const GameBoard& board,
        const std::string& owner,
        int rows, int cols, const std::vector<int>& score_cols
    );

    // --- Zobrist Hashing (Declarations only) ---
    void initialize_zobrist_table(int max_rows, int max_cols);
    uint64_t calculate_zobrist_hash(const GameBoard& board, int rows, int cols);
    int get_piece_index(const Piece& piece);

    // --- Heuristic Generation (Declarations only) ---
    void generate_distance_grids(int rows, int cols, const std::vector<int>& score_cols);
    std::vector<std::vector<int>> run_bfs(
        int rows, int cols, const std::vector<std::pair<int, int>>& start_nodes
    );
    void generate_gradient_grids(int rows, int cols, const std::vector<int>& score_cols); // <-- NEW

    // --- Transposition Table Management ---
    void store_transposition_entry(
        uint64_t position_hash,
        double position_score,
        int search_depth,
        const Played& optimal_move,
        double original_alpha,
        double current_beta
    );

    // --- Move Application and Evaluation Helpers ---
    double evaluate_move_on_board(
        const Played& candidate_move,
        GameBoard& game_board,
        MpPosition& current_player_pieces,
        MpPosition& opposing_player_pieces,
        MpPosition& allied_pieces,
        MpPosition& enemy_pieces,
        const std::string& active_player,
        int board_rows,
        int board_cols,
        const std::vector<int>& scoring_columns
    );

    Played select_best_from_tied_moves(
        const std::vector<Played>& tied_moves,
        GameBoard& game_board,
        MpPosition& current_player_pieces,
        MpPosition& opposing_player_pieces,
        MpPosition& allied_pieces,
        MpPosition& enemy_pieces,
        const std::string& active_player,
        int board_rows,
        int board_cols,
        const std::vector<int>& scoring_columns
    );
};

#endif // STUDENT_AGENT_HPP