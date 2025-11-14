#ifndef STUDENT_AGENT_HPP
#define STUDENT_AGENT_HPP

#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
namespace py = pybind11;

#include <algorithm>
#include <chrono>
#include <limits>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <vector>
#include <iostream>
#include <iomanip>
#include <array>
#include <set>
#include <queue>
#include <utility>
#include <map>
#include <functional>
#include <unordered_map>
#include <cmath>
#include <memory>
#include <climits>
#include <numeric>
#include <cstdint>
#include <deque>
using Board = std::vector<std::vector<std::map<std::string, std::string>>>;

// Use bit-packing for maximum efficiency (fits in single byte)
enum class OWNER : uint8_t { 
    NONE = 0b00,    // 0
    SQUARE = 0b01,  // 1
    CIRCLE = 0b10   // 2
};

enum class FACE : uint8_t { 
    STONE = 0b0,    // 0
    RIVER = 0b1     // 1
};

enum class ORIENTATION : uint8_t { 
    NONE = 0b00,       // 0
    HORIZONTAL = 0b01, // 1
    VERTICAL = 0b10    // 2
};

struct Piece {
    OWNER player {OWNER::NONE};
    FACE side {FACE::STONE};
    ORIENTATION orientation {ORIENTATION::NONE};

    constexpr bool isEmpty() const noexcept { 
        return player == OWNER::NONE; 
    }
    
    // Fast equality check
    constexpr bool operator==(const Piece& other) const noexcept {
        return player == other.player && 
               side == other.side && 
               orientation == other.orientation;
    }
    
    constexpr bool operator!=(const Piece& other) const noexcept {
        return !(*this == other);
    }
};

constexpr OWNER opponent(OWNER p) noexcept {
    return (p == OWNER::NONE) ? OWNER::NONE : 
           static_cast<OWNER>(static_cast<uint8_t>(p) ^ 0b11);
}

constexpr std::string_view opponent(std::string_view p) noexcept {
    return (p == "square") ? "circle" : "square";
}

constexpr OWNER playerFromStr(std::string_view s) noexcept {
    return (s == "square") ? OWNER::SQUARE : OWNER::CIRCLE;
}

constexpr int top_score_row() noexcept { return 2; }

constexpr int bottom_score_row(int rows) noexcept { return rows - 3; }

constexpr bool board_size(int x, int y, int rows, int cols) noexcept {
    // Single comparison using unsigned arithmetic trick
    return static_cast<unsigned>(x) < static_cast<unsigned>(cols) && 
           static_cast<unsigned>(y) < static_cast<unsigned>(rows);
}


using CellMap = std::vector<std::vector<Piece>>;

// Defense information structure - reordered attributes for cache efficiency
struct Defend {
    bool is_direct_attack = false;  // true if direct move to score, false if via river
    std::vector<std::pair<int, int>> river_route_nodes;
    int target_col = -1;
    int target_row = -1;
    int river_access_col = -1;
    int river_access_row = -1;
};

std::vector<std::pair<int, int>> get_opponent_scoring_coordinates(OWNER player, int rows, int cols, const std::vector<int>& score_cols);

inline int compute_manhattan_to_goal_zone(int pos_col, int pos_row, OWNER side, int grid_h, int grid_w, const std::vector<int>& goal_columns) {
    // Different approach: Compute vertical distance first, then horizontal
    // Determine goal row based on player type
    int destination_row;
    if (side == OWNER::CIRCLE) {
        destination_row = top_score_row();
    } else {
        destination_row = bottom_score_row(grid_h);
    }
    
    // Calculate vertical component
    int vertical_distance = std::abs(pos_row - destination_row);
    
    // Calculate horizontal component using column bounds
    int col_min = *std::min_element(goal_columns.begin(), goal_columns.end());
    int col_max = *std::max_element(goal_columns.begin(), goal_columns.end());
    
    // If within column range, no horizontal distance needed
    int horizontal_distance = 0;
    if (pos_col < col_min) {
        horizontal_distance = col_min - pos_col;
    } else if (pos_col > col_max) {
        horizontal_distance = pos_col - col_max;
    }
    
    // Return total Manhattan distance
    return vertical_distance + horizontal_distance;
}

bool is_opponent_scoring_cell(OWNER player, int x, int y, int rows, const std::vector<int>& score_cols);

inline bool is_player_scoring_slot(
    int x, int y,
    OWNER player,
    int rows, int cols,
    const std::vector<int>& scoring_columns
) {
    int scoring_row = (player == OWNER::SQUARE) ? bottom_score_row(rows) : top_score_row();
    if (y != scoring_row) {
        return false;
    }
    return std::find(scoring_columns.begin(), scoring_columns.end(), x) != scoring_columns.end();
}



std::vector<std::pair<int, int>> get_player_scoring_coordinates(OWNER player, int rows, int cols, const std::vector<int>& score_cols);

// Conversion function
CellMap convert_pyboard_to_fastboard(const Board& py_board, int rows, int cols);

// Forward declarations
class DefensiveAnalyzer;
class FlowPathAnalyzer;
class OffensiveAnalyzer;

class FlowPathAnalyzer {
public:
    int evaluate_river_pathway_strength(const CellMap& grid_state, OWNER evaluating_side, int board_rows, int board_cols, const std::vector<int>& goal_cols, double ally_coefficient, double enemy_coefficient) const;
    
private:
    int calculate_friendly_river_benefit(const CellMap& board_grid, int waterway_x, int waterway_y, int piece_x, int piece_y, OWNER our_player, int distance_limit, int grid_height, int grid_width, const std::vector<int>& scoring_columns) const;
    int calculate_enemy_river_danger(const CellMap& board_grid, int waterway_x, int waterway_y, int piece_x, int piece_y, OWNER opponent_player, int distance_limit, int grid_height, int grid_width, const std::vector<int>& scoring_columns) const;
    std::vector<std::vector<int>> find_river_exit_positions(const CellMap& grid_state,
    int entry_x, int entry_y,
    int origin_x, int origin_y,
    OWNER piece_owner,
    int board_rows, int board_cols,
    const std::vector<int>& target_columns) const;
};

class DefensiveAnalyzer {
public:
    int compute_scoring_zone_blockage_cost(const CellMap& grid_state, OWNER evaluating_side, int board_rows, int board_cols, const std::vector<int>& goal_cols) const;
    int assess_immediate_threat_level(const CellMap& grid_state, OWNER evaluating_side, int board_rows, int board_cols, const std::vector<int>& goal_cols) const;
    int measure_river_scoring_vulnerability(const CellMap& grid_state, OWNER evaluating_side, int board_rows, int board_cols, const std::vector<int>& goal_cols) const;
};

class OffensiveAnalyzer {
public:
    int calculate_piece_advancement_score(const CellMap& grid_state, OWNER evaluating_side, int board_rows, int board_cols, const std::vector<int>& goal_cols, double ally_coefficient, double enemy_coefficient) const;
    std::array<int, 9> build_distance_distribution(const CellMap& grid_state, OWNER evaluating_side, int board_rows, int board_cols, const std::vector<int>& goal_cols) const;
};

// ---- MAIN EVALUATOR ----
class PositionEvaluator {
public:
    PositionEvaluator(double ally_coefficient = 1.0, double enemy_coefficient = -1.0);
    
    void adjust_weighting_factors(double ally_coefficient, double enemy_coefficient);
    
    int compute_position_value(const CellMap& grid_state, OWNER evaluating_side, int board_rows, int board_cols, const std::vector<int>& goal_cols, std::string_view eval_mode = "Final_Evaluation") const;

private:
    double ally_score_multiplier;
    double enemy_score_multiplier;
    
    std::unique_ptr<DefensiveAnalyzer> blocking_evaluator;
    std::unique_ptr<FlowPathAnalyzer> waterway_evaluator;
    std::unordered_map<std::string, std::function<int(const CellMap&, OWNER, int, int, const std::vector<int>&)>> evaluation_strategies;
    std::unique_ptr<OffensiveAnalyzer> advancement_evaluator;
};

// ---- MOVE STRUCT ----
struct Move {
    std::string action;
    std::vector<int> from;
    std::vector<int> to;
    std::vector<int> pushed_to;
    std::optional<std::string> orientation;

    Move() : action("none") {}

    Move(std::string act, std::vector<int> f, std::vector<int> t, std::vector<int> pt = {}, std::string orient = "")
        : action(std::move(act)), from(std::move(f)), to(std::move(t)), pushed_to(std::move(pt)),
          orientation(orient.empty() ? std::nullopt : std::make_optional(std::move(orient))) {}
};

// ---- LOGIC CLASSES ----

class MoveGenerator {
public:
    static std::vector<Move> calculate_possible_actions(const CellMap& board, OWNER player, int rows, int cols, const std::vector<int>& score_cols);
    
    static std::vector<std::vector<int>> explore_river_network(
        const CellMap& board, 
        int start_rx, int start_ry, 
        int moving_sx, int moving_sy, 
        OWNER player, 
        int rows, int cols, 
        const std::vector<int>& score_cols,
        bool river_push = false
    );

private:
    static void get_actions_for_piece(const CellMap& board, int x, int y, OWNER player, int rows, int cols, const std::vector<int>& score_cols, std::vector<Move>& moves_list);
    
    static std::vector<std::vector<int>> calculate_river_push_paths(
        const CellMap& board, 
        int river_x, int river_y, 
        int stone_x, int stone_y, 
        OWNER stone_owner, 
        int rows, int cols, 
        const std::vector<int>& score_cols
    );
};

class BoardSimulator {
public:
    static CellMap get_next_board_state(const CellMap& board, const Move& move);
    static bool is_win_state(const CellMap& board, int rows, int cols, const std::vector<int>& score_cols);
};

class StudentAgent; // Forward declaration

class GameTreeExplorer {
public:
    explicit GameTreeExplorer(const StudentAgent& agent_ref);
    Move find_best_move(const CellMap& board, int rows, int cols, const std::vector<int>& score_cols, float current_player_time);

    int get_piece_index(const Piece& piece) const;
    uint64_t compute_state_hash(const CellMap& board, OWNER player, int rows, int cols) const;
    uint64_t compute_board_hash(const CellMap& board, int rows, int cols) const;
    bool opponent_can_revert_to(const CellMap& original_board, const Move& candidate_move, OWNER opponent, int rows, int cols, const std::vector<int>& score_cols) const;

    struct ScoredMove {
        Move move;
        double score;
        ScoredMove(Move m, double s) : move(std::move(m)), score(s) {}
    };

    const StudentAgent& agent;

    double alpha_beta_search(const CellMap& board_state, int depth, double alpha, double beta, OWNER current_player, int rows, int cols, const std::vector<int>& score_cols) const;

    enum class TTFlag : uint8_t { EXACT, LOWER_BOUND, UPPER_BOUND };
    
    struct TranspositionTbl {
        int search_depth;
        double evaluation_score;
        TTFlag bound_type;
    };

    mutable std::unordered_map<uint64_t, TranspositionTbl> transposition_table;
    
    std::array<std::array<std::array<uint64_t, 7>, 16>, 17> hash_table;
    uint64_t hash_turn_key;

    void init_hash();
};

class StudentAgent {
public:
    explicit StudentAgent(std::string player_side);

    void set_heuristic_weights(double weight_a, double weight_b);
    
    double evaluate_with_method(const Board& py_board, int rows, int cols, const std::vector<int>& score_cols, std::string_view method) const;

    Move choose(const Board& py_board, int rows, int cols, const std::vector<int>& score_cols, float current_player_time, float opponent_time);

private:
    friend class GameTreeExplorer;

    std::string side_str_;
    OWNER side_;
    OWNER opp_side_;

    std::random_device rd;
    std::mt19937 prng; 
    mutable PositionEvaluator heuristic_evaluator;


    mutable std::deque<uint64_t> recent_board_hashes_;   // board-only hashes (no side-to-move)
    mutable int stalemate_repeat_count_ = 0;             // consecutive repetition instances
    static constexpr int STALEMATE_THRESHOLD = 3;        // require 3 consecutive repeats to trigger breaker
    static constexpr size_t RECENT_HISTORY_LIMIT = 16;   // keep this many snapshots

    // Try to select a move that breaks the repeating-board cycle. Returns Move{} if none found.
    Move select_stalemate_breaker(const SearchManager& search_mgr,
                                const CellMap& board,
                                int rows, int cols,
                                const std::vector<int>& score_cols,
                                const std::vector<Move>& legal_moves) const;
};

#endif // STUDENT_AGENT_HPP