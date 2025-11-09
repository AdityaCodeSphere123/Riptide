#ifndef STUDENT_AGENT_HPP
#define STUDENT_AGENT_HPP

#include <string>
#include <vector>
#include <map>
#include <unordered_map>
#include <set>
#include <utility>
#include <cstdint>
#include "agent.hpp"

using std::string;
using std::vector;
using std::map;
using std::unordered_map;
using std::pair;
using std::set;

// Type definitions
using Piece = map<string, string>;
using Board = vector<vector<Piece>>;
using PieceMap = map<pair<int, int>, Piece>;

// Move structure
struct Move {
    string action;
    vector<int> from;
    vector<int> to;
    vector<int> pushed_to;
    string orientation;
    
    Move() {}
    Move(const string& a, const vector<int>& f, const vector<int>& t, 
         const vector<int>& p, const string& o)
        : action(a), from(f), to(t), pushed_to(p), orientation(o) {}
};

// Transposition table entry
struct TTEntry {
    Move best_move;
    double score;
    int depth;
    int flag; // 0: exact, 1: lower bound, 2: upper bound
};

class StudentAgent : public Agent {
public:
    StudentAgent(string side);
    
    Move choose(const Board& board, int rows, int cols,
                const vector<int>& last_move,
                float current_player_time, float opponent_time);
    
private:
    // Constants (from analyzing both Python implementations)
    static constexpr double SCORE_WEIGHT = 100000.0;
    static constexpr double DISTANCE_WEIGHT = 60.0;
    static constexpr double MOBILITY_WEIGHT = 8.0;
    static constexpr double RIVER_WEIGHT = 6.0;
    static constexpr double POSITION_WEIGHT = 1.5;
    static constexpr int MAX_BEAM_WIDTH = 20;
    static constexpr int ENDGAME_MOVES = 400;
    
    // Game state
    string MY_SIDE;
    string OPP_SIDE;
    int move_count;
    double total_time_used;
    
    // Zobrist hashing and transposition
    vector<vector<vector<uint64_t>>> zobrist_table;
    unordered_map<uint64_t, TTEntry> transposition_table;
    set<uint64_t> game_history;
    
    void initialize_zobrist();
    uint64_t compute_zobrist_hash(const Board& board, int rows, int cols);
    
    // Pre-computed tables
    vector<vector<double>> position_gradients;
    vector<vector<int>> circle_distances;
    vector<vector<int>> square_distances;
    void initialize_evaluation_tables();
    
    // BFS river-aware distances (from Friend 2)
    vector<vector<int>> compute_bfs_distances(const Board& board, 
                                              const string& player,
                                              int rows, int cols);
    
    // Move generation with river flow
    vector<Move> generate_all_moves(const Board& board, 
                                   const string& player, 
                                   int rows, int cols);
    vector<pair<int,int>> compute_river_flow(const Board& board,
                                            int rx, int ry,
                                            int sx, int sy,
                                            const string& player,
                                            int rows, int cols,
                                            bool is_push = false);
    
    // Advanced evaluation (combining both approaches)
    double evaluate_position(const Board& board, 
                            const PieceMap& my_pieces,
                            const PieceMap& opp_pieces,
                            int rows, int cols);
    
    double evaluate_scoring(const Board& board,
                           const string& player,
                           int rows, int cols);
    
    double evaluate_distances(const Board& board,
                            const vector<vector<int>>& dist_grid,
                            const string& player,
                            int rows, int cols);
    
    double evaluate_mobility(const Board& board,
                           const string& player,
                           int rows, int cols);
    
    double evaluate_river_potential(const Board& board,
                                  const string& player,
                                  int rows, int cols);
    
    // Search algorithms
    pair<Move, double> minimax_ab(Board& board,
                                  int depth,
                                  bool is_max,
                                  double alpha,
                                  double beta,
                                  int rows, int cols,
                                  double time_limit);
    
    pair<Move, double> beam_search(Board& board,
                                   int depth,
                                   bool is_max,
                                   double alpha,
                                   double beta,
                                   int beam_width,
                                   int rows, int cols);
    
    // Move ordering and pruning
    vector<pair<double, Move>> order_moves(const Board& board,
                                          const vector<Move>& moves,
                                          const string& player,
                                          int rows, int cols);
    
    // Tactical analysis
    Move find_winning_move(const Board& board, 
                          const string& player,
                          int rows, int cols);
    Move block_threat(const Board& board,
                     const string& player,
                     int rows, int cols);
    
    // Move execution
    bool apply_move(Board& board, const Move& move, 
                   const string& player, int rows, int cols);
    void undo_move(Board& board, const Move& move,
                  const string& player,
                  const Piece& orig_from,
                  const Piece& orig_to = Piece(),
                  const Piece& orig_pushed = Piece());
    
    // Utility functions
    bool in_bounds(int x, int y, int rows, int cols);
    bool is_score_area(int x, int y, const string& player, int rows, int cols);
    bool is_opponent_score(int x, int y, const string& player, int rows, int cols);
    int get_score_start(int cols);
    int get_score_row(const string& player, int rows);
    int count_scoring_stones(const Board& board, const string& player, int rows, int cols);
    
    // Helper to build piece maps
    void build_piece_maps(const Board& board, 
                         PieceMap& my_pieces,
                         PieceMap& opp_pieces,
                         int rows, int cols);
};

#endif // STUDENT_AGENT_HPP