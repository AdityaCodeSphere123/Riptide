// minimax.cpp
#include <vector>
#include <map>
#include <string>
#include <queue>
#include <set>
#include <utility>
#include <algorithm>
#include <limits>
#include <cmath>
#include "agent.hpp"
#include "student_agent.hpp"

using namespace std;

// ==================== HELPER FUNCTIONS ====================

// Check if game is won by a player
static bool is_game_won(const PieceMap& pieces, const string& player, int rows, int cols) {
    int goal_row = (player == "circle") ? 2 : rows - 3;
    int count = 0;
    
    for (int x = 4; x <= 7; ++x) {
        auto it = pieces.find({x, goal_row});
        if (it != pieces.end() && it->second.at("side") == "stone") {
            count++;
        }
    }
    
    return count >= 4;
}

// Calculate minimum distance to goal for a stone
static int distance_to_goal(int x, int y, const string& player, int rows) {
    int goal_row = (player == "circle") ? 2 : rows - 3;
    int goal_col_start = 4;
    int goal_col_end = 7;
    
    int row_dist = abs(y - goal_row);
    int col_dist = 0;
    
    if (x < goal_col_start) {
        col_dist = goal_col_start - x;
    } else if (x > goal_col_end) {
        col_dist = x - goal_col_end;
    }
    
    return row_dist + col_dist;
}

// Count mobility (empty adjacent cells)
static int count_mobility(const Board& board, int x, int y, int rows, int cols) {
    static const vector<pair<int,int>> dirs = {{1,0}, {-1,0}, {0,1}, {0,-1}};
    int mobility = 0;
    
    for (auto [dx, dy] : dirs) {
        int nx = x + dx;
        int ny = y + dy;
        if (nx >= 0 && nx < cols && ny >= 0 && ny < rows && board[ny][nx].empty()) {
            mobility++;
        }
    }
    
    return mobility;
}

// ==================== EVALUATION FUNCTION ====================

/**
 * Comprehensive evaluation function for board position
 * Returns positive score for good positions for MY_SIDE
 * 
 * Key factors:
 * 1. Stones in scoring area (highest weight)
 * 2. Distance of attacking stones to goal
 * 3. Board control and mobility
 * 4. Piece positioning and coordination
 * 5. Defensive considerations
 */
double StudentAgent::evaluate_position(
    Board& board,
    PieceMap& my_pieces,
    PieceMap& opp_pieces) {
    
    if (board.empty() || board[0].empty()) return 0.0;
    
    int rows = board.size();
    int cols = board[0].size();
    
    // ===== CHECK WIN CONDITIONS =====
    if (is_game_won(my_pieces, MY_SIDE, rows, cols)) {
        return 100000.0;  // Immediate win
    }
    if (is_game_won(opp_pieces, OPP_SIDE, rows, cols)) {
        return -100000.0;  // Immediate loss
    }
    
    // ===== EVALUATION WEIGHTS =====
    const double WEIGHT_SCORED_STONE = 8000.0;      // Stone in scoring area
    const double WEIGHT_NEAR_GOAL_STONE = 1500.0;   // Stone 1 move from goal
    const double WEIGHT_DISTANCE = -120.0;           // Per unit distance to goal
    const double WEIGHT_CENTRAL_CONTROL = 15.0;      // Pieces in center columns
    const double WEIGHT_MOBILITY = 8.0;              // Empty adjacent cells
    const double WEIGHT_RIVER_VALUE = 20.0;          // Having rivers for mobility
    const double WEIGHT_ADVANCED_POSITION = 80.0;    // Stones in opponent half
    const double WEIGHT_DEFENSIVE = -60.0;           // Opponent's advanced stones
    const double WEIGHT_FORMATION = 25.0;            // Stones close together for support
    
    double score = 0.0;
    
    // ===== EVALUATE MY PIECES =====
    int my_scored = 0;
    int my_near_goal = 0;
    int my_rivers = 0;
    double my_distance_sum = 0.0;
    int my_attackers = 0;
    
    int my_goal_row = (MY_SIDE == "circle") ? 2 : rows - 3;
    int opp_half_threshold = (MY_SIDE == "circle") ? rows / 2 : rows / 2;
    
    for (const auto& [pos, piece] : my_pieces) {
        int x = pos.first;
        int y = pos.second;
        const string& side = piece.at("side");
        
        // Scored stones
        if (x >= 4 && x <= 7 && y == my_goal_row && side == "stone") {
            my_scored++;
            continue;  // Don't double count
        }
        
        if (side == "stone") {
            // Distance to goal
            int dist = distance_to_goal(x, y, MY_SIDE, rows);
            my_distance_sum += dist;
            my_attackers++;
            
            // Stones very close to scoring
            if (dist <= 1) {
                my_near_goal++;
            }
            
            // Advanced position bonus
            bool in_opp_half = (MY_SIDE == "circle") ? (y > opp_half_threshold) : (y < opp_half_threshold);
            if (in_opp_half) {
                score += WEIGHT_ADVANCED_POSITION;
            }
            
            // Mobility
            int mobility = count_mobility(board, x, y, rows, cols);
            score += WEIGHT_MOBILITY * mobility;
            
            // Formation bonus - stones supporting each other
            int nearby_friends = 0;
            for (int dx = -2; dx <= 2; ++dx) {
                for (int dy = -2; dy <= 2; ++dy) {
                    if (dx == 0 && dy == 0) continue;
                    int nx = x + dx;
                    int ny = y + dy;
                    if (nx >= 0 && nx < cols && ny >= 0 && ny < rows) {
                        if (!board[ny][nx].empty() && 
                            board[ny][nx].at("owner") == MY_SIDE &&
                            board[ny][nx].at("side") == "stone") {
                            nearby_friends++;
                        }
                    }
                }
            }
            score += WEIGHT_FORMATION * nearby_friends;
            
        } else {
            // Rivers provide mobility
            my_rivers++;
        }
        
        // Central control bonus
        if (x >= 4 && x <= 7) {
            score += WEIGHT_CENTRAL_CONTROL;
        }
    }
    
    // Apply piece-based scores
    score += WEIGHT_SCORED_STONE * my_scored;
    score += WEIGHT_NEAR_GOAL_STONE * my_near_goal;
    score += WEIGHT_RIVER_VALUE * my_rivers;
    
    if (my_attackers > 0) {
        score += WEIGHT_DISTANCE * (my_distance_sum / my_attackers);  // Average distance
    }
    
    // ===== EVALUATE OPPONENT PIECES =====
    int opp_scored = 0;
    int opp_near_goal = 0;
    int opp_rivers = 0;
    double opp_distance_sum = 0.0;
    int opp_attackers = 0;
    
    int opp_goal_row = (OPP_SIDE == "circle") ? 2 : rows - 3;
    
    for (const auto& [pos, piece] : opp_pieces) {
        int x = pos.first;
        int y = pos.second;
        const string& side = piece.at("side");
        
        // Opponent scored stones (bad for us)
        if (x >= 4 && x <= 7 && y == opp_goal_row && side == "stone") {
            opp_scored++;
            continue;
        }
        
        if (side == "stone") {
            // Opponent distance to their goal
            int dist = distance_to_goal(x, y, OPP_SIDE, rows);
            opp_distance_sum += dist;
            opp_attackers++;
            
            if (dist <= 1) {
                opp_near_goal++;
            }
            
            // Opponent in our half (defensive concern)
            bool in_my_half = (MY_SIDE == "circle") ? (y < rows / 2) : (y > rows / 2);
            if (in_my_half) {
                score += WEIGHT_DEFENSIVE;
            }
            
        } else {
            opp_rivers++;
        }
    }
    
    // Subtract opponent advantages
    score -= WEIGHT_SCORED_STONE * opp_scored;
    score -= WEIGHT_NEAR_GOAL_STONE * opp_near_goal;
    score -= WEIGHT_RIVER_VALUE * opp_rivers;
    
    if (opp_attackers > 0) {
        // Opponent closer to goal is bad for us
        score -= WEIGHT_DISTANCE * (opp_distance_sum / opp_attackers);
    }
    
    // ===== ENDGAME ADJUSTMENTS =====
    int total_scored = my_scored + opp_scored;
    if (total_scored >= 4) {
        // Late game - prioritize scoring over everything
        double endgame_multiplier = 2.5;
        score += (my_scored - opp_scored) * WEIGHT_SCORED_STONE * endgame_multiplier;
    }
    
    return score;
}

// ==================== MINIMAX WITH ALPHA-BETA PRUNING ====================

/**
 * Minimax search with alpha-beta pruning
 * 
 * @param board Current board state (will be modified during search)
 * @param my_pieces Map of MY_SIDE's pieces
 * @param opp_pieces Map of OPP_SIDE's pieces
 * @param depth Remaining search depth
 * @param current_player Player to move
 * @param alpha Best score for maximizer
 * @param beta Best score for minimizer
 * @param position_history Set of previously seen positions (for draw detection)
 * @param initial_depth Original search depth (for move ordering)
 * @return Pair of (best_move, evaluation_score)
 */
pair<Move, double> StudentAgent::minimax_search(
    Board& board,
    PieceMap& my_pieces,
    PieceMap& opp_pieces,
    int depth,
    string current_player,
    double alpha,
    double beta,
    const set<uint64_t>& position_history,
    int initial_depth) {
    
    int rows = board.size();
    int cols = board[0].size();
    
    // ===== TERMINAL CONDITIONS =====
    
    // Depth limit reached
    if (depth == 0) {
        double eval = evaluate_position(board, my_pieces, opp_pieces);
        return {Move{}, eval};
    }
    
    // Check for win conditions
    if (is_game_won(my_pieces, MY_SIDE, rows, cols)) {
        return {Move{}, 100000.0};
    }
    if (is_game_won(opp_pieces, OPP_SIDE, rows, cols)) {
        return {Move{}, -100000.0};
    }
    
    // Check for draw by repetition
    uint64_t current_hash = compute_board_hash(board, rows, cols);
    if (position_history.count(current_hash)) {
        return {Move{}, 0.0};  // Draw
    }
    
    // ===== GENERATE AND ORDER MOVES =====
    
    bool is_maximizing = (current_player == MY_SIDE);
    PieceMap& current_pieces = is_maximizing ? my_pieces : opp_pieces;
    
    vector<Move> moves = generate_moves(board, current_pieces, current_player, rows, cols);
    
    if (moves.empty()) {
        // No legal moves (shouldn't happen in this game)
        double eval = evaluate_position(board, my_pieces, opp_pieces);
        return {Move{}, eval};
    }
    
    // ===== MOVE ORDERING FOR BETTER PRUNING =====
    // Prioritize moves that likely improve position
    auto move_priority = [&](const Move& m) -> int {
        int priority = 0;
        
        // Prioritize moves to/near goal
        if (!m.to.empty()) {
            int goal_row = is_maximizing ? 
                ((MY_SIDE == "circle") ? 2 : rows - 3) :
                ((OPP_SIDE == "circle") ? 2 : rows - 3);
            
            if (m.to[1] == goal_row && m.to[0] >= 4 && m.to[0] <= 7) {
                priority += 1000;  // Moving to goal
            } else {
                int dist = abs(m.to[1] - goal_row) + 
                          ((m.to[0] < 4) ? (4 - m.to[0]) : 
                           (m.to[0] > 7) ? (m.to[0] - 7) : 0);
                priority += 100 - dist * 10;
            }
        }
        
        // Prioritize pushes (aggressive)
        if (m.action == "push") priority += 50;
        
        return priority;
    };
    
    sort(moves.begin(), moves.end(), [&](const Move& a, const Move& b) {
        return move_priority(a) > move_priority(b);
    });
    
    // Limit branching factor for deeper searches
    int max_moves = (depth >= initial_depth - 1) ? moves.size() : min((int)moves.size(), 40);
    moves.resize(max_moves);
    
    // ===== SEARCH =====
    
    Move best_move;
    double best_score = is_maximizing ? -numeric_limits<double>::infinity() 
                                      : numeric_limits<double>::infinity();
    
    set<uint64_t> new_history = position_history;
    new_history.insert(current_hash);
    
    for (const Move& move : moves) {
        // Save state
        Piece saved_from = board[move.from[1]][move.from[0]];
        Piece saved_to, saved_pushed;
        if (!move.to.empty() && move.to[1] < rows && move.to[0] < cols) {
            saved_to = board[move.to[1]][move.to[0]];
        }
        if (!move.pushed_to.empty() && move.pushed_to[1] < rows && move.pushed_to[0] < cols) {
            saved_pushed = board[move.pushed_to[1]][move.pushed_to[0]];
        }
        
        // Apply move
        apply_move(board, my_pieces, opp_pieces, move, current_player);
        
        // Recursive search
        string next_player = (current_player == MY_SIDE) ? OPP_SIDE : MY_SIDE;
        auto [_, eval] = minimax_search(
            board, my_pieces, opp_pieces,
            depth - 1, next_player,
            alpha, beta,
            new_history, initial_depth
        );
        
        // Undo move
        undo_move(board, my_pieces, opp_pieces, move, current_player, 
                  saved_from, saved_to, saved_pushed);
        
        // Update best move and alpha/beta
        if (is_maximizing) {
            if (eval > best_score) {
                best_score = eval;
                best_move = move;
            }
            alpha = max(alpha, eval);
        } else {
            if (eval < best_score) {
                best_score = eval;
                best_move = move;
            }
            beta = min(beta, eval);
        }
        
        // Alpha-beta pruning
        if (beta <= alpha) {
            break;  // Prune remaining moves
        }
    }
    
    return {best_move, best_score};
}