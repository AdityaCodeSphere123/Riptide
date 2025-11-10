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
};

// --- TT Types ---
enum NodeType { EXACT, LOWER_BOUND, UPPER_BOUND };

struct TTEntry {
    double score;
    int depth;
    Move best_move;
    NodeType type;
};

// --- NEW: Helper Function Declarations ---
// (These are now visible to student_agent.cpp)

bool in_bounds(int x, int y, int cols, int rows);
bool piece_is_river(const Piece &p);
bool piece_is_stone(const Piece &p);
// ... (other helpers are already class members or only used in minimax.cpp)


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

// Make members public for minimax.cpp to access them
// private: 
    // --- Member Variables ---
    std::string MY_SIDE;
    std::string OPP_SIDE;
    
    std::vector<std::vector<uint64_t>> zobrist_table;
    std::set<uint64_t> game_history_hashes;
    std::mt19937_64 rng;

    std::vector<std::vector<int>> distance_grid_circle;
    std::vector<std::vector<int>> distance_grid_square;

    std::unordered_map<uint64_t, TTEntry> transposition_table;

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
};

#endif // STUDENT_AGENT_HPP