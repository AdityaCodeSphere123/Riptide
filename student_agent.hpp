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

constexpr bool within_board_limits(int x, int y, int rows, int cols) noexcept {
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

bool is_opponent_scoring_cell(OWNER player, int x, int y, int rows, int cols, const std::vector<int>& score_cols);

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

inline int distance_to_own_scoring_area(int x, int y, OWNER player, int rows, int cols, const std::vector<int>& score_cols) {
    int right_bound = *std::max_element(score_cols.begin(), score_cols.end());
    int left_bound  = *std::min_element(score_cols.begin(), score_cols.end());
    int target_x    = std::clamp(x, left_bound, right_bound);
    
    const int scoring_y = (player == OWNER::CIRCLE) ? top_score_row() : bottom_score_row(rows);
    return std::abs(x - target_x) + std::abs(y - scoring_y);
}

std::vector<std::pair<int, int>> get_player_scoring_coordinates(OWNER player, int rows, int cols, const std::vector<int>& score_cols);

// Conversion function
CellMap convert_pyboard_to_fastboard(const Board& py_board, int rows, int cols);

// ---- COMPONENT CLASSES ----

class FrontWay {
public:
    int eval_front_piece(const CellMap& board, OWNER player, int rows, int cols, const std::vector<int>& score_cols, double friendly_weight, double opponent_weight) const;
    std::array<int, 9> get_distance_histogram(const CellMap& board, OWNER player, int rows, int cols, const std::vector<int>& score_cols) const;
    int evaluate_rivers_ready_to_score(const CellMap& board, OWNER player, int rows, int cols, const std::vector<int>& score_cols) const;
    int evaluate_rivers_one_move_from_scoring(const CellMap& board, OWNER player, int rows, int cols, const std::vector<int>& score_cols) const; // NEW METHOD
};

class BackWay {
public:
    int penalty_for_blocked_score_zone(const CellMap& board, OWNER player, int rows, int cols, const std::vector<int>& score_cols) const;
    int evaluate_opponent_doorstep_threat(const CellMap& board, OWNER player, int rows, int cols, const std::vector<int>& score_cols) const;
    int evaluate_river_network_scoring_threat(const CellMap& board, OWNER player, int rows, int cols, const std::vector<int>& score_cols) const;
    int penalty_for_idle_pieces_near_scoring(const CellMap& board, OWNER player, int rows, int cols, const std::vector<int>& score_cols) const;
    int penalty_for_stone_to_river_in_scoring_area(const CellMap& board, OWNER player, int rows, int cols, const std::vector<int>& score_cols) const; // NEW METHOD
};
struct BeamStats {
    int total = 0;            // Total horizontal rivers in the "attacking" half
    int near_band_edges = 0;  // H-rivers near opponent's scoring band edges
    int run2plus = 0;         // H-rivers that are part of a chain >= 2
};
class RiverNetworkManager {
public:
    int evaluate_river_system_potential(const CellMap& board, OWNER player, int rows, int cols, const std::vector<int>& score_cols, double friendly_weight, double opponent_weight) const;
    std::array<int, 3> count_vertical_feeder_obstacles(const CellMap& board, OWNER player, int rows, int cols) const;
    BeamStats calculate_beam_statistics(const CellMap& board, OWNER player, int rows, int cols) const;
private:
    std::vector<std::vector<int>> try_river_flow_path(const CellMap& board,
    int start_x, int start_y,
    int prev_x, int prev_y,
    OWNER player,
    int rows, int cols,
    const std::vector<int>& scoring_cols) const;
};

// ---- MAIN EVALUATOR ----
class TacticalEvaluator {
public:
    TacticalEvaluator(double friendly_weight = 1.0, double opponent_weight = -1.0);
    
    void update_evaluation_weights(double friendly_weight, double opponent_weight);
    
    int evaluate_board_state(const CellMap& board, OWNER player, int rows, int cols, const std::vector<int>& score_cols, std::string_view method = "Final_Evaluation") const;

private:
    double friendly_component_weight;
    double opponent_component_weight;
    
    std::unique_ptr<FrontWay> attack_manager;
    std::unordered_map<std::string, std::function<int(const CellMap&, OWNER, int, int, const std::vector<int>&)>> heuristic_methods;
    std::unique_ptr<BackWay> defense_manager;
    std::unique_ptr<RiverNetworkManager> river_manager;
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

class SearchManager {
public:
    explicit SearchManager(const StudentAgent& agent_ref);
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
    
    struct TTEntry {
        double score;
        int depth;
        TTFlag flag;
    };

    mutable std::unordered_map<uint64_t, TTEntry> transposition_table;
    
    std::array<std::array<std::array<uint64_t, 7>, 16>, 17> zobrist_table;
    uint64_t zobrist_turn_key;

    void init_zobrist();
};

class StudentAgent {
public:
    explicit StudentAgent(std::string player_side);

    void set_heuristic_weights(double weight_a, double weight_b);
    
    double evaluate_with_method(const Board& py_board, int rows, int cols, const std::vector<int>& score_cols, std::string_view method) const;

    Move choose(const Board& py_board, int rows, int cols, const std::vector<int>& score_cols, float current_player_time, float opponent_time);

private:
    friend class SearchManager;

    std::string side_str_;
    OWNER side_;
    OWNER opp_side_;

    std::random_device rd;
    std::mt19937 prng; 
    mutable TacticalEvaluator heuristic_evaluator;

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