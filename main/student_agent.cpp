// student_agent.cpp - engine <-> search glue and Python bindings.
#include "student_agent.hpp"

#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <stdexcept>

namespace py = pybind11;

#ifndef TIME_FRAC
#define TIME_FRAC 0.045  // share of the remaining clock spent on one move
#endif

namespace {

const std::string& field(const Piece& p, const char* key) {
    static const std::string empty;
    auto it = p.find(key);
    return it == p.end() ? empty : it->second;
}

// Seconds to spend on this move given the time left on our clock.
// A reserve of up to 2s is never touched by the search, so even games that run for
// hundreds of turns (the engine allows 1000) cannot be lost on time: once only the
// reserve is left the bot plays near-instant moves.
double think_budget(double time_left, double reserve) {
    double cap = 5.0;
    if (const char* env = std::getenv("STONES_MAX_THINK")) {
        double v = std::atof(env);
        if (v > 0) cap = v;
    }
    if (time_left <= 0) time_left = 60.0;
    double usable = time_left - reserve;
    // Inside the reserve, spread what is left over the rest of a maximal-length game.
    double b = usable > 0 ? usable * TIME_FRAC : time_left / 500.0;
    return std::max(0.0003, std::min(b, cap));
}

}  // namespace

StudentAgent::StudentAgent(std::string player_side) : MY_SIDE(std::move(player_side)) {
    OPP_SIDE = (MY_SIDE == "circle") ? "square" : "circle";
    me_ = (MY_SIDE == "circle") ? rs::CIRCLE : rs::SQUARE;
}

void StudentAgent::load(rs::Game& g, const Board& board, int rows, int cols,
                        const std::vector<int>& score_cols, int to_move) const {
    g.setup(rows, cols, score_cols);
    for (int y = 0; y < rows && y < (int)board.size(); ++y) {
        for (int x = 0; x < cols && x < (int)board[y].size(); ++x) {
            const Piece& p = board[y][x];
            if (p.empty()) continue;
            int owner = field(p, "owner") == "circle" ? rs::CIRCLE : rs::SQUARE;
            int kind = rs::STONE;
            if (field(p, "side") == "river")
                kind = field(p, "orientation") == "vertical" ? rs::RIVER_V : rs::RIVER_H;
            g.set_cell(g.idx(x, y), rs::make_piece(owner, kind));
        }
    }
    g.set_side(to_move);
}

Move StudentAgent::to_engine_move(const rs::Game& g, const rs::Mv& m) const {
    Move out;
    if (!m.valid()) return out;
    auto xy = [&](int i) { return std::vector<int>{g.x_of(i), g.y_of(i)}; };
    out.from = xy(m.from);
    switch (m.action) {
        case rs::MOVE:
            out.action = "move";
            out.to = xy(m.to);
            break;
        case rs::PUSH:
            out.action = "push";
            out.to = xy(m.to);
            out.pushed_to = xy(m.pushed);
            break;
        case rs::FLIP:
            out.action = "flip";
            if (rs::is_stone(g.cell[m.from]))
                out.orientation = m.orient == rs::RIVER_V ? "vertical" : "horizontal";
            break;
        case rs::ROTATE:
            out.action = "rotate";
            out.orientation = rs::is_horizontal(g.cell[m.from]) ? "vertical" : "horizontal";
            break;
    }
    return out;
}

Move StudentAgent::choose(const Board& board, int rows, int cols,
                          const std::vector<int>& score_cols,
                          float current_player_time, float /*opponent_time*/) {
    auto g = std::make_unique<rs::Game>();
    load(*g, board, rows, cols, score_cols, me_);
    history_.insert(g->hash);

    if (reserve_ < 0)  // fixed for the whole game: 15% of the starting clock, at most 2s
        reserve_ = std::min(2.0, 0.15 * (current_player_time > 0 ? current_player_time : 60.0));
    double budget = think_budget(current_player_time, reserve_);
    rs::SearchResult r = searcher_.think(*g, budget, history_);

    char buf[160];
    std::snprintf(buf, sizeof buf, "depth %d  score %+d  nodes %llu  time %.2fs",
                  r.depth, r.score, (unsigned long long)r.nodes, r.seconds);
    last_info_ = buf;

    Move out = to_engine_move(*g, r.best);
    if (r.best.valid()) {
        rs::Undo u;
        g->make(r.best, u);
        history_.insert(g->hash);
    }
    return out;
}

std::vector<Move> StudentAgent::legal_moves(const Board& board, int rows, int cols,
                                            const std::vector<int>& score_cols,
                                            const std::string& player) {
    auto g = std::make_unique<rs::Game>();
    load(*g, board, rows, cols, score_cols, player == "circle" ? rs::CIRCLE : rs::SQUARE);
    std::vector<rs::Mv> mv(rs::MAX_MOVES);
    int n = g->gen_moves(mv.data());
    std::vector<Move> out;
    out.reserve(n);
    for (int i = 0; i < n; ++i) out.push_back(to_engine_move(*g, mv[i]));
    return out;
}

std::vector<std::string> StudentAgent::boards_after_moves(const Board& board, int rows, int cols,
                                                         const std::vector<int>& score_cols,
                                                         const std::string& player) {
    auto g = std::make_unique<rs::Game>();
    load(*g, board, rows, cols, score_cols, player == "circle" ? rs::CIRCLE : rs::SQUARE);
    std::vector<rs::Mv> mv(rs::MAX_MOVES);
    int n = g->gen_moves(mv.data());
    auto snapshot = [&]() {
        std::string s(g->N, '0');
        for (int i = 0; i < g->N; ++i) s[i] = char('0' + g->cell[i]);
        return s;
    };
    const std::string before = snapshot();
    const uint64_t h0 = g->hash;
    const int s0 = g->scored[0], s1 = g->scored[1];
    std::vector<std::string> out;
    for (int i = 0; i < n; ++i) {
        rs::Undo u;
        g->make(mv[i], u);
        out.push_back(snapshot());
        g->unmake(u);
        if (snapshot() != before || g->hash != h0 || g->scored[0] != s0 || g->scored[1] != s1)
            throw std::runtime_error("unmake did not restore the position");
    }
    return out;
}

// ==================== PYTHON BINDINGS ====================

PYBIND11_MODULE(student_agent_module, m) {
    py::class_<Move>(m, "Move")
        .def(py::init<>())
        .def_readwrite("action", &Move::action)
        .def_readwrite("from_pos", &Move::from)
        .def_readwrite("to_pos", &Move::to)
        .def_readwrite("pushed_to", &Move::pushed_to)
        .def_readwrite("orientation", &Move::orientation);

    py::class_<StudentAgent>(m, "StudentAgent")
        .def(py::init<std::string>())
        .def("choose", &StudentAgent::choose)
        .def("legal_moves", &StudentAgent::legal_moves)
        .def("boards_after_moves", &StudentAgent::boards_after_moves)
        .def("last_info", &StudentAgent::last_info);
}
