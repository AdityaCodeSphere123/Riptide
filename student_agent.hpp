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
using Piece = std::map<std::string, std::string>;
using PieceMap = std::map<std::pair<int, int>, Piece>;
using Board = std::vector<std::vector<Piece>>;

// --- Move struct ---
struct Move {
    std::string action;
    std::vector<int> from;
    std::vector<int> to;
    std::vector<int> pushed_to;
    std::string orientation;

    // Add a simple equality operator for TT and killer moves
    bool operator==(const Move& o) const {
        if (action != o.action || from != o.from || to != o.to) return false;
        if (action == "push") return pushed_to == o.pushed_to;
        if (action == "flip") return orientation == o.orientation;
        return true;
    }
};

// --- TT Types ---
enum NodeType { EXACT, LOWER_BOUND, UPPER_BOUND };

struct TTEntry {
    double score;
    int depth;
    Move best_move;
    NodeType type;
};

// --- NEW: Logging struct from friend's code ---
struct RootMoveLog {
    Move mv;
    double eval;
};

// --- Helper Function Declarations ---
bool in_bounds(int x, int y, int cols, int rows);
bool piece_is_river(const Piece &p);
bool piece_is_stone(const Piece &p);
const std::string piece_owner(const Piece &p);
const std::string piece_orientation(const Piece &p);
bool is_my_score_cell(int x, int y, const std::string& player, int rows, const std::vector<int>& score_cols);
bool is_opponent_score_cell(int x, int y, const std::string& player, int rows, const std::vector<int>& score_cols);


// --- Agent Class Definition ---
class StudentAgent {
public:
    StudentAgent(std::string side);

    Move choose(const Board& board, 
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

    std::unordered_map<uint64_t, TTEntry> transposition_table;

    // --- NEW: Logging members from friend's code ---
    uint64_t nodes_visited;
    uint64_t internal_nodes_visited;
    uint64_t beta_cutoffs;
    uint64_t alpha_updates;
    std::chrono::duration<double, std::milli> time_in_evaluate_ms;
    std::chrono::duration<double, std::milli> time_in_movegen_ms;
    std::vector<RootMoveLog> root_move_logs;

    // --- Core AI Functions (Declarations only) ---
    std::pair<Move, double> minimax(
        Board& board,
        PieceMap& my_pieces,
        PieceMap& opp_pieces,
        int depth,
        std::string owner,
        double alpha,
        double beta,
        const std::set<uint64_t>& history,
        int search_depth,
        int rows, int cols, const std::vector<int>& score_cols
    );

    double evaluate(
        Board& board,
        PieceMap& my_pieces,
        PieceMap& opp_pieces,
        int rows, int cols, const std::vector<int>& score_cols
    );

    double fast_move_score(
        const Move& m,
        const Board& board,
        const std::string& owner,
        int rows, int cols, const std::vector<int>& score_cols
    );

    // --- Zobrist Hashing (Declarations only) ---
    void initialize_zobrist_table(int max_rows, int max_cols);
    uint64_t calculate_zobrist_hash(const Board& board, int rows, int cols);
    int get_piece_index(const Piece& piece);

    // --- Heuristic Generation (Declarations only) ---
    void generate_distance_grids(int rows, int cols, const std::vector<int>& score_cols);
    std::vector<std::vector<int>> run_bfs(
        int rows, int cols, const std::vector<std::pair<int, int>>& start_nodes
    );
    void generate_gradient_grids(int rows, int cols, const std::vector<int>& score_cols); // <-- NEW
};

#endif // STUDENT_AGENT_HPP