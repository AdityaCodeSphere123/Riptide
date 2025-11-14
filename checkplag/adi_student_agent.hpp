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

// ---- PYBIND BOARD TYPE [AUTOGRADER COMPATIBLE] ----
using Board = std::vector<std::vector<std::map<std::string, std::string>>>;

// ---- HIGH-PERFORMANCE BOARD REPRESENTATION ----

enum class Player : uint8_t { NONE = 0, SQUARE = 1, CIRCLE = 2 };
enum class Side : uint8_t { STONE = 0, RIVER = 1 };
enum class Orientation : uint8_t { NONE = 0, HORIZONTAL = 1, VERTICAL = 2 };

/**
 * @brief A lightweight, cache-friendly struct to represent a single piece.
 */
struct Piece {
    Player player {Player::NONE};
    Side side {Side::STONE};
    Orientation orientation {Orientation::NONE};

    inline bool isEmpty() const { return player == Player::NONE; }
};

using FastBoard = std::vector<std::vector<Piece>>;

// ---- UTILITY FUNCTIONS ----

inline Player playerFromStr(std::string_view s) {
    return (s == "square") ? Player::SQUARE : Player::CIRCLE;
}

inline Player opponent(Player p) {
    return (p == Player::SQUARE) ? Player::CIRCLE : Player::SQUARE;
}

constexpr std::string_view opponent(std::string_view p) {
    return (p == "square") ? "circle" : "square";
}

inline int top_score_row() { return 2; }

inline bool within_board_limits(int x, int y, int rows, int cols) {
    if (x < 0 || y < 0) return false;
    if (x >= cols || y >= rows) return false;
    return true;
}

inline int bottom_score_row(int rows) { return rows - 3; }

// Function prototypes for non-trivial utilities implemented in cpp
std::vector<std::pair<int, int>> rival_win_dungeon(Player player, int rows, int cols, const std::vector<int>& score_cols);

bool rival_score_area(int x, int y, Player player, int rows, int cols, const std::vector<int>& score_cols);

inline bool is_player_scoring_slot(
    int x, int y,
    Player player,
    int rows, int cols,
    const std::vector<int>& scoring_columns
) {
    int scoring_row = (player == Player::SQUARE) ? bottom_score_row(rows) : top_score_row();
    if (y != scoring_row) {
        return false;
    }
    return std::find(scoring_columns.begin(), scoring_columns.end(), x) != scoring_columns.end();
}

inline int distance_to_own_scoring_area(int x, int y, Player player, int rows, int cols, const std::vector<int>& score_cols) {
    int right_bound = *std::max_element(score_cols.begin(), score_cols.end());
    int left_bound  = *std::min_element(score_cols.begin(), score_cols.end());
    int target_x    = std::clamp(x, left_bound, right_bound);
    
    const int scoring_y = (player == Player::CIRCLE) ? top_score_row() : bottom_score_row(rows);
    return std::abs(x - target_x) + std::abs(y - scoring_y);
}

std::vector<std::pair<int, int>> mine_scoring_areas(Player player, int rows, int cols, const std::vector<int>& score_cols);

// Conversion function
FastBoard convert_pyboard_to_fastboard(const Board& py_board, int rows, int cols);

// ---- COMPONENT CLASSES ----

class AttackManager {
public:
    int evaluate_top_pieces_proximity(const FastBoard& board, Player player, int rows, int cols, const std::vector<int>& score_cols, double friendly_weight, double opponent_weight) const;
    std::array<int, 9> get_distance_histogram(const FastBoard& board, Player player, int rows, int cols, const std::vector<int>& score_cols) const;
    int evaluate_rivers_ready_to_score(const FastBoard& board, Player player, int rows, int cols, const std::vector<int>& score_cols) const;
    int evaluate_rivers_one_move_from_scoring(const FastBoard& board, Player player, int rows, int cols, const std::vector<int>& score_cols) const; // NEW METHOD
};

class DefenseManager {
public:
    int penalty_for_blocked_score_zone(const FastBoard& board, Player player, int rows, int cols, const std::vector<int>& score_cols) const;
    int evaluate_opponent_doorstep_threat(const FastBoard& board, Player player, int rows, int cols, const std::vector<int>& score_cols) const;
    int evaluate_river_network_scoring_threat(const FastBoard& board, Player player, int rows, int cols, const std::vector<int>& score_cols) const;
    int penalty_for_idle_pieces_near_scoring(const FastBoard& board, Player player, int rows, int cols, const std::vector<int>& score_cols) const;
    int penalty_for_stone_to_river_in_scoring_area(const FastBoard& board, Player player, int rows, int cols, const std::vector<int>& score_cols) const; // NEW METHOD
};
struct BeamStats {
    int total = 0;            // Total horizontal rivers in the "attacking" half
    int near_band_edges = 0;  // H-rivers near opponent's scoring band edges
    int run2plus = 0;         // H-rivers that are part of a chain >= 2
};
class RiverNetworkManager {
public:
    int evaluate_river_system_potential(const FastBoard& board, Player player, int rows, int cols, const std::vector<int>& score_cols, double friendly_weight, double opponent_weight) const;
    std::array<int, 3> count_vertical_feeder_obstacles(const FastBoard& board, Player player, int rows, int cols) const;
    BeamStats calculate_beam_statistics(const FastBoard& board, Player player, int rows, int cols) const;
private:
    std::vector<std::vector<int>> try_river_flow_path(const FastBoard& board,
    int start_x, int start_y,
    int prev_x, int prev_y,
    Player player,
    int rows, int cols,
    const std::vector<int>& scoring_cols) const;
};

// ---- MAIN EVALUATOR ----
class TacticalEvaluator {
public:
    TacticalEvaluator(double friendly_weight = 1.0, double opponent_weight = -1.0);
    
    void update_evaluation_weights(double friendly_weight, double opponent_weight);
    
    int evaluate_board_state(const FastBoard& board, Player player, int rows, int cols, const std::vector<int>& score_cols, std::string_view method = "Final_Evaluation") const;

private:
    double friendly_component_weight;
    double opponent_component_weight;
    
    std::unique_ptr<AttackManager> attack_manager;
    std::unordered_map<std::string, std::function<int(const FastBoard&, Player, int, int, const std::vector<int>&)>> heuristic_methods;
    std::unique_ptr<DefenseManager> defense_manager;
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
    static std::vector<Move> calculate_possible_actions(const FastBoard& board, Player player, int rows, int cols, const std::vector<int>& score_cols);
    
    static std::vector<std::vector<int>> explore_river_network(
        const FastBoard& board, 
        int start_rx, int start_ry, 
        int moving_sx, int moving_sy, 
        Player player, 
        int rows, int cols, 
        const std::vector<int>& score_cols,
        bool river_push = false
    );

private:
    static void get_actions_for_piece(const FastBoard& board, int x, int y, Player player, int rows, int cols, const std::vector<int>& score_cols, std::vector<Move>& moves_list);
    
    static std::vector<std::vector<int>> calculate_river_push_paths(
        const FastBoard& board, 
        int river_x, int river_y, 
        int stone_x, int stone_y, 
        Player stone_owner, 
        int rows, int cols, 
        const std::vector<int>& score_cols
    );
};

class BoardSimulator {
public:
    static FastBoard get_next_board_state(const FastBoard& board, const Move& move);
    static bool is_win_state(const FastBoard& board, int rows, int cols, const std::vector<int>& score_cols);
};

class StudentAgent; // Forward declaration

class SearchManager {
public:
    explicit SearchManager(const StudentAgent& agent_ref);
    Move find_best_move(const FastBoard& board, int rows, int cols, const std::vector<int>& score_cols, float current_player_time, const std::set<uint64_t>& position_history);

    int get_piece_index(const Piece& piece) const;
    uint64_t compute_hash(const FastBoard& board, Player player, int rows, int cols) const;

    struct ScoredMove {
        Move move;
        double score;
        ScoredMove(Move m, double s) : move(std::move(m)), score(s) {}
    };

    const StudentAgent& agent;

    double alpha_beta_search(const FastBoard& board_state, int depth, double alpha, double beta, Player current_player, int rows, int cols, const std::vector<int>& score_cols, const std::set<uint64_t>& position_history) const;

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
    Player side_;
    Player opp_side_;

    std::random_device rd;
    std::mt19937 prng; 
    mutable TacticalEvaluator heuristic_evaluator;
    std::set<uint64_t> position_history;
};

#endif // STUDENT_AGENT_HPP