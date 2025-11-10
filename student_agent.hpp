#ifndef STUDENT_AGENT_HPP
#define STUDENT_AGENT_HPP

#include <vector>
#include <map>
#include <string>
#include <set>
#include <utility> // For std::pair
#include <cstdint> // For uint64_t
#include <random>  // For Zobrist

// --- Type Definitions ---
// Defines a single piece [from friend's code]
using Piece = std::map<std::string, std::string>;
// Maps a coordinate (pair<int, int>) to the Piece at that location
using PieceMap = std::map<std::pair<int, int>, Piece>;
// The game board is a 2D vector of Pieces
using Board = std::vector<std::vector<Piece>>;

// --- Move struct (from starter code) ---
struct Move {
    std::string action;
    std::vector<int> from;
    std::vector<int> to;
    std::vector<int> pushed_to;
    std::string orientation;
};

// --- Agent Class Definition ---
class StudentAgent {
public:
    /**
     * @brief Constructor for the StudentAgent.
     * @param side "circle" or "square", indicating the player's side.
     */
    StudentAgent(std::string side);

    /**
     * @brief The main function called by the game engine to get the agent's move.
     * (Signature from starter_agent.cpp)
     */
    Move choose(const Board& board, 
                int rows, 
                int cols, 
                const std::vector<int>& score_cols, 
                float current_player_time, 
                float opponent_time);

private:
    // --- Member Variables ---
    std::string MY_SIDE;
    std::string OPP_SIDE;
    
    // Zobrist hashing
    std::vector<std::vector<uint64_t>> zobrist_table;
    std::set<uint64_t> game_history_hashes;
    std::mt19937_64 rng; // Zobrist RNG

    // Dynamic Heuristic Grids
    // These replace the friend's hard-coded 13x12 tables
    std::vector<std::vector<int>> distance_grid_circle;
    std::vector<std::vector<int>> distance_grid_square;

    // --- Core AI Functions (from friend's code) ---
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

    // --- Zobrist Hashing ---
    void initialize_zobrist_table(int max_rows, int max_cols);
    uint64_t calculate_zobrist_hash(const Board& board, int rows, int cols);
    int get_piece_index(const Piece& piece);

    // --- Dynamic Heuristic Generation ---
    void generate_distance_grids(int rows, int cols, const std::vector<int>& score_cols);
    std::vector<std::vector<int>> run_bfs(
        int rows, int cols, const std::vector<std::pair<int, int>>& start_nodes
    );
};

#endif // STUDENT_AGENT_HPP