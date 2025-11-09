#ifndef STUDENT_AGENT_HPP
#define STUDENT_AGENT_HPP

#include <string>
#include <vector>
#include <map>
#include <set>
#include <utility>
#include <cstdint>
#include "agent.hpp"
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

namespace py = pybind11;
using std::string;
using std::vector;
using std::map;
using std::pair;
using std::set;

// Type definitions are in agent.hpp

class StudentAgent {
public:
    // Constructor
    StudentAgent(string side) : MY_SIDE(side) {
        OPP_SIDE = (side == "circle") ? "square" : "circle";
        initialize_zobrist_table();
        initialize_eval_tables();
    }
    
    // Main decision function (signature updated)
    py::dict choose(const Board& board, int rows, int cols,
                    const vector<int>& score_cols,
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
    
    // Search functions (signature updated)
    pair<Move, double> minimax(Board& board, PieceMap& my_pieces, PieceMap& opp_pieces,
                               int depth, const string& current_player, 
                               double alpha, double beta, int rows, int cols,
                               set<uint64_t>& position_history, int initial_depth);
    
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
    
    // Quick tactical checks
    Move find_immediate_win(const Board& board, const PieceMap& my_pieces, 
                           int rows, int cols);
    Move block_immediate_threat(const Board& board, const PieceMap& my_pieces,
                               const PieceMap& opp_pieces, int rows, int cols);
    
    // Utility functions
    bool is_valid_position(int x, int y, int rows, int cols);
    bool is_my_score_area(int x, int y, const string& player, int rows, int cols);
    bool is_opponent_score_area(int x, int y, const string& player, int rows, int cols);
    
    // Move execution helpers (IMPLEMENTED IN .CPP)
    void make_move(Board& board, PieceMap& player_pieces, PieceMap& opponent_pieces,
                  const Move& move, const string& player);
    void undo_move(Board& board, PieceMap& player_pieces, PieceMap& opponent_pieces,
                  const Move& move, const string& player, 
                  const Piece& original_from, const Piece& original_to, const Piece& original_pushed);
};

#endif // STUDENT_AGENT_HPP