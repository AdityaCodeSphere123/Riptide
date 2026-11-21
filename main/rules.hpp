// rules.hpp - compact board representation and exact game rules for Rivers & Stones.
//
// The rules here mirror the authoritative logic in gameEngine.py
// (compute_valid_targets / get_river_flow_destinations / validate_and_apply_move)
// so every move we generate is accepted by the engine.
#pragma once

#include <cstdint>
#include <vector>

namespace rs {

constexpr int MAX_CELLS = 400;  // supports boards up to 20x20
constexpr int MAX_MOVES = 1024;
constexpr int WIN_COUNT = 4;

constexpr int CIRCLE = 0;
constexpr int SQUARE = 1;

// Cell encoding (one byte per cell):
//   0 = empty
//   1 = circle stone, 2 = circle river horizontal, 3 = circle river vertical
//   4 = square stone, 5 = square river horizontal, 6 = square river vertical
enum Kind : int { STONE = 0, RIVER_H = 1, RIVER_V = 2 };

inline uint8_t make_piece(int owner, int kind) { return uint8_t(owner * 3 + kind + 1); }
inline int owner_of(uint8_t c) { return c <= 3 ? CIRCLE : SQUARE; }  // c must be non-empty
inline int kind_of(uint8_t c) { return (c - 1) % 3; }
inline bool is_stone(uint8_t c) { return c == 1 || c == 4; }
inline bool is_river(uint8_t c) { return c != 0 && !is_stone(c); }
inline bool is_horizontal(uint8_t c) { return c == 2 || c == 5; }

enum Action : uint8_t { MOVE = 0, PUSH = 1, FLIP = 2, ROTATE = 3, NONE = 255 };

// A move. Cells are flat indices (y * cols + x); -1 when unused.
// For FLIP of a stone, `orient` is RIVER_H or RIVER_V; otherwise 0.
struct Mv {
    uint8_t action = NONE;
    uint8_t orient = 0;
    int16_t from = -1;
    int16_t to = -1;
    int16_t pushed = -1;

    bool valid() const { return action != NONE; }
    bool operator==(const Mv& o) const {
        return action == o.action && orient == o.orient && from == o.from &&
               to == o.to && pushed == o.pushed;
    }
    bool operator!=(const Mv& o) const { return !(*this == o); }
};

struct Undo {
    Mv m;
    uint8_t from_c, to_c, pushed_c;
};

class Game {
public:
    int R = 0, C = 0, N = 0;
    uint8_t cell[MAX_CELLS] = {};
    bool own_goal[2][MAX_CELLS] = {};  // own_goal[p][i]: i is a scoring cell for player p
    int dist[2][MAX_CELLS] = {};       // steps from i to p's nearest scoring cell (empty board)
    int scored[2] = {0, 0};            // stones of p sitting on p's scoring cells
    int side = CIRCLE;                 // player to move
    uint64_t hash = 0;

    void setup(int rows, int cols, const std::vector<int>& score_cols);
    void clear_board();
    void set_cell(int i, uint8_t c);  // used while loading a position
    void set_side(int s);

    int x_of(int i) const { return i % C; }
    int y_of(int i) const { return i / C; }
    int idx(int x, int y) const { return y * C + x; }
    bool inb(int x, int y) const { return x >= 0 && x < C && y >= 0 && y < R; }
    // Cells player p may never enter (the opponent's scoring cells).
    bool forbidden(int p, int i) const { return own_goal[p ^ 1][i]; }

    // -1 if nobody has won; otherwise the winner (circle checked first, like the engine).
    int winner() const {
        if (scored[CIRCLE] >= WIN_COUNT) return CIRCLE;
        if (scored[SQUARE] >= WIN_COUNT) return SQUARE;
        return -1;
    }

    // Generates all legal moves for the side to move. Returns the count.
    int gen_moves(Mv* out) const;
    int gen_moves_for(int p, Mv* out) const;

    // Can the (non-scored) stone at i reach an empty scoring cell of its owner in one move,
    // by a step or through the river network?
    bool can_score_next(int i) const;

    // Change in the mover's scored-stone count caused by this move.
    int scored_delta(const Mv& m) const;
    bool is_scoring_move(const Mv& m) const { return scored_delta(m) > 0; }

    void make(const Mv& m, Undo& u);
    void unmake(const Undo& u);

private:
    void put(int i, uint8_t c);
    void remove(int i);
    // River flow destinations exactly as gameEngine.get_river_flow_destinations.
    int flow(int r, int s, int player, bool river_push, int16_t* out) const;
};

// Zobrist keys shared by every Game.
struct Zobrist {
    uint64_t piece[MAX_CELLS][7];
    uint64_t side;
    Zobrist();
};
extern const Zobrist ZOB;

}  // namespace rs
