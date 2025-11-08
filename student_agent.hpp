#ifndef STUDENT_AGENT_HPP
#define STUDENT_AGENT_HPP

#include <string>
#include <vector>
#include <map>
#include <set>
#include <utility>
#include <cstdint>
#include "agent.hpp"

using std::string;
using std::vector;
using std::map;
using std::pair;
using std::set;

// Type definitions for clarity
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

class StudentAgent : public Agent {
public:
    // Constructor
    StudentAgent(string side) : Agent(side), MY_SIDE(side) {
        OPP_SIDE = (side == "circle") ? "square" : "circle";
        initialize_zobrist_table();
        initialize_eval_tables();
    }
    
    // Main decision function
    Move choose(const Board& board, int rows, int cols,
                const vector<int>& last_move,
                float current_player_time, float opponent_time);
    
private:
    // Game state
    string MY_SIDE;
    string OPP_SIDE;
    set<uint64_t> game_history;
    
    // Zobrist hashing
    vector<vector<uint64_t>> zobrist_table;
    void initialize_zobrist_table();
    uint64_t compute_hash(const Board& board, int rows, int cols);
    int get_piece_index(const Piece& piece);
    
    // Evaluation tables
    vector<vector<double>> position_values;
    vector<vector<int>> distance_to_goal_circle;
    vector<vector<int>> distance_to_goal_square;
    void initialize_eval_tables();
    
    // Search functions
    pair<Move, double> minimax(Board& board, PieceMap& my_pieces, PieceMap& opp_pieces,
                               int depth, const string& current_player, 
                               double alpha, double beta, int rows, int cols);
    
    // Move generation
    vector<Move> generate_all_moves(Board& board, PieceMap& pieces, 
                                   const string& player, int rows, int cols);
    vector<Move> generate_moves(Board& board, int x, int y, 
                               const Piece& piece, const string& owner, 
                               int rows, int cols);
    vector<pair<int,int>> get_river_destinations(const Board& board, int x, int y, 
                                                 const string& owner, int rows, int cols);
    
    // Evaluation
    double evaluate(const Board& board, const PieceMap& my_pieces, 
                   const PieceMap& opp_pieces, int rows, int cols);
    double evaluate_piece_position(int x, int y, const string& owner, int rows, int cols);
    double evaluate_scoring_potential(const Board& board, const PieceMap& pieces, 
                                     const string& owner, int rows, int cols);
    
    // Quick tactical checks
    Move find_immediate_win(const Board& board, const PieceMap& my_pieces, 
                           int rows, int cols);
    Move block_immediate_threat(const Board& board, const PieceMap& my_pieces,
                               const PieceMap& opp_pieces, int rows, int cols);
    
    // Utility functions
    bool is_valid_position(int x, int y, int rows, int cols);
    bool is_my_score_area(int x, int y, const string& player, int rows, int cols);
    bool is_opponent_score_area(int x, int y, const string& player, int rows, int cols);
    bool can_reach_in_one_move(const Board& board, int x, int y, 
                               int target_x, int target_y, const Piece& piece);
    int count_scored_pieces(const Board& board, const PieceMap& pieces, 
                           const string& owner, int rows, int cols);
    
    // Move execution helpers
    void make_move(Board& board, PieceMap& player_pieces, PieceMap& opponent_pieces,
                  const Move& move, const string& player);
    void undo_move(Board& board, PieceMap& player_pieces, PieceMap& opponent_pieces,
                  const Move& move, const string& player, 
                  const Piece& original_from, const Piece& original_to);
};

#endif // STUDENT_AGENT_HPP