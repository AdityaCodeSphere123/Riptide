// search.cpp - evaluation and iterative-deepening alpha-beta search.
#include "search.hpp"

#include <algorithm>
#include <cstring>

namespace rs {

namespace {

// ===== Evaluation weights =====
constexpr int SCORED_STONE = 1000;  // a stone already on the scoring row (it can never be pushed off)
constexpr int TEMPO = 12;           // bonus for being the side to move
#ifndef THREAT1
#define THREAT1 180  // side not to move can score next turn (one threat)
#endif
#ifndef THREAT2
#define THREAT2 450  // ... with two or more different stones
#endif
constexpr int CONTEMPT = 40;        // how much the bot dislikes repeating positions
// Value of one of the four "lead" pieces at a given distance from an open scoring cell.
#ifndef PROG_SET
#define PROG_SET 0
#endif
#if PROG_SET == 1
constexpr int PROG[] = {0, 400, 230, 140, 90, 60, 42, 30, 22, 16, 12, 9, 7, 5, 4, 3, 2, 2, 1, 1, 1};
#else
constexpr int PROG[] = {0, 320, 200, 135, 95, 68, 50, 37, 28, 21, 16, 12, 9, 7, 5, 4, 3, 2, 2, 1, 1};
#endif
#ifndef BLOCK_DIST
#define BLOCK_DIST 1
#endif
#ifndef BLOCK_CAP
#define BLOCK_CAP 3  // at most this many extra steps for a blocked path
#endif
#ifndef LMR_FIRST
#define LMR_FIRST 3   // late-move reductions start at this move index
#endif
#ifndef LMR_DEEP
#define LMR_DEEP 10   // ... and reduce by 2 plies from this index
#endif
#ifndef OPP_WEIGHT
#define OPP_WEIGHT 100  // percent weight on the opponent's position (>100 = more defensive)
#endif
constexpr int PROG_MAX = int(sizeof(PROG) / sizeof(PROG[0])) - 1;
constexpr int RESERVE_DIV = 8;  // pieces beyond the four leads count PROG[d] / RESERVE_DIV

constexpr int DX[4] = {1, -1, 0, 0};
constexpr int DY[4] = {0, 0, 1, -1};

inline int prog(int d) { return PROG[d > PROG_MAX ? PROG_MAX : d]; }

}  // namespace

Searcher::Searcher() {
    tt_.resize(1u << 19);
    tt_mask_ = tt_.size() - 1;
    history_.assign(MAX_CELLS * MAX_CELLS, 0);
}

// ===================== EVALUATION =====================
//
// For each player we look at the four pieces that are best placed to fill the four
// scoring cells (stones already scored count as done). Each lead piece is worth more
// the closer it is; rivers need one extra move (a flip) before they can score.
// A stone that can reach an open scoring cell in one move (by a step or through the river
// network) counts as distance 1; a stone beside the row with no open cell counts as 2.
int Searcher::side_value(const Game& g, int p, bool to_move) const {
    int need = WIN_COUNT - g.scored[p];
    if (need <= 0) return WIN;
    int threats = 0;
    int best[WIN_COUNT];
    int nb = 0;
    int reserve = 0;
    const bool* goal = g.own_goal[p];
#if BLOCK_DIST
    // Distance from each empty cell to an open scoring cell, walking only through empty
    // cells. Pieces in the way (ours or theirs) make the real path longer.
    int bd[MAX_CELLS];
    int q[MAX_CELLS];
    int qh = 0, qt = 0;
    for (int i = 0; i < g.N; ++i) {
        bd[i] = 99;
        if (goal[i] && g.cell[i] == 0) {
            bd[i] = 0;
            q[qt++] = i;
        }
    }
    while (qh < qt) {
        int i = q[qh++], x = g.x_of(i), y = g.y_of(i);
        for (int k = 0; k < 4; ++k) {
            int nx = x + DX[k], ny = y + DY[k];
            if (!g.inb(nx, ny)) continue;
            int j = g.idx(nx, ny);
            if (bd[j] != 99 || g.cell[j] != 0 || g.forbidden(p, j)) continue;
            bd[j] = bd[i] + 1;
            q[qt++] = j;
        }
    }
#endif
    for (int i = 0; i < g.N; ++i) {
        uint8_t c = g.cell[i];
        if (!c || owner_of(c) != p) continue;
        bool stone = is_stone(c);
        if (stone && goal[i]) continue;  // already scored
        int d = g.dist[p][i] + (stone ? 0 : 1);
#if BLOCK_DIST
        {
            int x = g.x_of(i), y = g.y_of(i), m = 99;
            for (int k = 0; k < 4; ++k) {
                int nx = x + DX[k], ny = y + DY[k];
                if (g.inb(nx, ny)) m = std::min(m, bd[g.idx(nx, ny)]);
            }
            d = std::max(d, std::min(m + 1 + (stone ? 0 : 1), d + BLOCK_CAP));
        }
#endif
        if (stone) {
            // Exact one-move check when the stone is next to the row or next to a river
            // (rivers can carry it across the board in a single move).
            bool near_river = false;
            int x = g.x_of(i), y = g.y_of(i);
            for (int k = 0; k < 4 && !near_river; ++k) {
                int nx = x + DX[k], ny = y + DY[k];
                near_river = g.inb(nx, ny) && is_river(g.cell[g.idx(nx, ny)]);
            }
            if (d == 1 || near_river) {
                if (g.can_score_next(i)) {
                    d = 1;
                    ++threats;
                } else if (d == 1) {
                    d = 2;  // scoring cells next to it are full: the row must be shuffled first
                }
            }
        }
        // keep the `need` smallest distances in best[]
        if (nb < need) {
            best[nb++] = d;
        } else {
            int worst = 0;
            for (int k = 1; k < nb; ++k)
                if (best[k] > best[worst]) worst = k;
            if (d < best[worst]) {
                reserve += prog(best[worst]);
                best[worst] = d;
            } else {
                reserve += prog(d);
            }
        }
    }
    int v = SCORED_STONE * g.scored[p] + reserve / RESERVE_DIV;
    for (int k = 0; k < nb; ++k) v += prog(best[k]);
    // Threats of the side that is NOT to move survive to its next turn; one can be parried,
    // several usually cannot. (The side to move cashes its threats in the quiescence search.)
    if (!to_move && threats > 0) v += threats >= 2 ? THREAT2 : THREAT1;
    return v;
}

int Searcher::evaluate(const Game& g) const {
    // Weighting is anchored to the bot's own side so it stays consistent at every ply.
    int bot = root_side_;
    int v = side_value(g, bot, g.side == bot) - side_value(g, bot ^ 1, g.side != bot) * OPP_WEIGHT / 100;
    return (g.side == bot ? v : -v) + TEMPO;
}

// ===================== SEARCH HELPERS =====================

bool Searcher::time_up() {
    double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - start_).count();
    return el >= hard_limit_;
}

bool Searcher::repetition(const Game& g, int ply) const {
    for (int k = ply - 2; k >= 0; k -= 2)
        if (path_[k] == g.hash) return true;
    return game_history_ && game_history_->count(g.hash);
}

int Searcher::draw_score(const Game& g) const {
    return g.side == root_side_ ? -CONTEMPT : CONTEMPT;
}

void Searcher::store(uint64_t key, const Mv& mv, int score, int depth, int bound, int ply) {
    // mate scores are stored relative to the node, not the root
    if (score > WIN - 1000) score += ply;
    else if (score < -WIN + 1000) score -= ply;
    TTEntry& e = tt_[key & tt_mask_];
    if (e.key != key || depth >= e.depth || bound == 1) {
        e.key = key;
        e.mv = mv;
        e.score = score;
        e.depth = int8_t(depth);
        e.bound = uint8_t(bound);
    }
}

int Searcher::order_score(const Game& g, const Mv& m, const Mv& tt_move, int ply) const {
    if (m == tt_move) return 1 << 30;
    int ds = g.scored_delta(m);
    if (ds > 0) return (1 << 29) + ds;
    if (ply < MAX_PLY) {
        if (m == killers_[ply][0]) return 1 << 28;
        if (m == killers_[ply][1]) return (1 << 28) - 1;
    }
    int p = g.side;
    int q = p ^ 1;
    uint8_t c = g.cell[m.from];
    int s = 0;
    if (m.action == MOVE) {
        if (is_stone(c)) s = g.dist[p][m.from] - g.dist[p][m.to];
        else s = (g.dist[p][m.from] - g.dist[p][m.to]) / 2;
    } else if (m.action == PUSH) {
        s = g.dist[p][m.from] - g.dist[p][m.to];
        uint8_t t = g.cell[m.to];
        if (owner_of(t) == q) s += 2 * (g.dist[q][m.pushed] - g.dist[q][m.to]);
        else s += g.dist[p][m.to] - g.dist[p][m.pushed];
    }
    if (ds < 0) s -= 20;  // leaving the scoring row is rarely right
    int to = m.to >= 0 ? m.to : m.from;
    return history_[m.from * MAX_CELLS + to] + 256 * s;
}

// ===================== QUIESCENCE =====================
// Only scoring moves are searched: they are permanent and decisive, so we resolve them
// before trusting the static evaluation.
int Searcher::qsearch(Game& g, int alpha, int beta, int ply, int qdepth) {
    if ((++nodes_ & 1023) == 0 && time_up()) stop_ = true;
    if (stop_) return 0;
    int w = g.winner();
    if (w >= 0) return w == g.side ? WIN - ply : -(WIN - ply);
    int stand = evaluate(g);
    if (qdepth >= 4 || ply >= MAX_PLY - 1) return stand;
    if (stand >= beta) return stand;
    if (stand > alpha) alpha = stand;

    Mv moves[MAX_MOVES];
    int n = g.gen_moves(moves);
    int best = stand;
    for (int i = 0; i < n; ++i) {
        if (!g.is_scoring_move(moves[i])) continue;
        Undo u;
        g.make(moves[i], u);
        int sc = -qsearch(g, -beta, -alpha, ply + 1, qdepth + 1);
        g.unmake(u);
        if (stop_) return 0;
        if (sc > best) {
            best = sc;
            if (sc > alpha) {
                alpha = sc;
                if (alpha >= beta) break;
            }
        }
    }
    return best;
}

// ===================== MAIN SEARCH (negamax + PVS + TT) =====================
int Searcher::search(Game& g, int depth, int alpha, int beta, int ply) {
    if ((++nodes_ & 1023) == 0 && time_up()) stop_ = true;
    if (stop_) return 0;

    int w = g.winner();
    if (w >= 0) return w == g.side ? WIN - ply : -(WIN - ply);
    if (repetition(g, ply)) return draw_score(g);
    if (depth <= 0 || ply >= MAX_PLY - 1) return qsearch(g, alpha, beta, ply, 0);
    path_[ply] = g.hash;

    // Mate-distance pruning
    alpha = std::max(alpha, -(WIN - ply));
    beta = std::min(beta, WIN - ply - 1);
    if (alpha >= beta) return alpha;

    bool pv_node = beta - alpha > 1;
    Mv tt_move;
    const TTEntry& e = tt_[g.hash & tt_mask_];
    if (e.key == g.hash) {
        tt_move = e.mv;
        if (!pv_node && e.depth >= depth) {
            int s = e.score;
            if (s > WIN - 1000) s -= ply;
            else if (s < -WIN + 1000) s += ply;
            if (e.bound == 1) return s;
            if (e.bound == 2 && s >= beta) return s;
            if (e.bound == 3 && s <= alpha) return s;
        }
    }

    Mv moves[MAX_MOVES];
    int scores[MAX_MOVES];
    int n = g.gen_moves(moves);
    if (n == 0) return -evaluate(g);  // cannot happen in practice (flips are always legal)
    for (int i = 0; i < n; ++i) scores[i] = order_score(g, moves[i], tt_move, ply);

    int orig_alpha = alpha;
    int best = -INF;
    Mv best_move;
    for (int i = 0; i < n; ++i) {
        // selection sort: bring the best remaining move to position i
        int bi = i;
        for (int j = i + 1; j < n; ++j)
            if (scores[j] > scores[bi]) bi = j;
        std::swap(moves[i], moves[bi]);
        std::swap(scores[i], scores[bi]);
        const Mv& m = moves[i];

        bool quiet = scores[i] < (1 << 28);
        Undo u;
        g.make(m, u);
        int sc;
        if (i == 0) {
            sc = -search(g, depth - 1, -beta, -alpha, ply + 1);
        } else {
            int r = 0;
            if (depth >= 3 && i >= LMR_FIRST && quiet) r = (i >= LMR_DEEP && depth >= 5) ? 2 : 1;
            sc = -search(g, depth - 1 - r, -alpha - 1, -alpha, ply + 1);
            if (sc > alpha && r) sc = -search(g, depth - 1, -alpha - 1, -alpha, ply + 1);
            if (sc > alpha && sc < beta) sc = -search(g, depth - 1, -beta, -alpha, ply + 1);
        }
        g.unmake(u);
        if (stop_) return 0;

        if (sc > best) {
            best = sc;
            best_move = m;
            if (sc > alpha) {
                alpha = sc;
                if (alpha >= beta) {
                    if (quiet) {
                        if (killers_[ply][0] != m) {
                            killers_[ply][1] = killers_[ply][0];
                            killers_[ply][0] = m;
                        }
                        int to = m.to >= 0 ? m.to : m.from;
                        int& h = history_[m.from * MAX_CELLS + to];
                        h = std::min(h + depth * depth, 1 << 20);
                    }
                    break;
                }
            }
        }
    }

    int bound = best >= beta ? 2 : (best > orig_alpha ? 1 : 3);
    store(g.hash, best_move, best, depth, bound, ply);
    return best;
}

// ===================== ROOT: ITERATIVE DEEPENING =====================
SearchResult Searcher::think(Game& g, double budget, const std::unordered_set<uint64_t>& history) {
    start_ = std::chrono::steady_clock::now();
    hard_limit_ = budget;
    stop_ = false;
    nodes_ = 0;
    game_history_ = &history;
    root_side_ = g.side;
    for (auto& k : killers_) k[0] = k[1] = Mv();
    for (int& h : history_) h /= 4;  // age history between moves

    SearchResult res;
    Mv moves[MAX_MOVES];
    int n = g.gen_moves(moves);
    if (n == 0) return res;
    res.best = moves[0];
    if (n == 1) return res;

    // Initial root ordering; an immediate win is played at once.
    std::vector<std::pair<int, Mv>> root(n);
    for (int i = 0; i < n; ++i) {
        root[i] = {order_score(g, moves[i], Mv(), 0), moves[i]};
        if (g.scored_delta(moves[i]) > 0 && g.scored[g.side] + g.scored_delta(moves[i]) >= WIN_COUNT) {
            res.best = moves[i];
            res.score = WIN;
            return res;
        }
    }
    std::stable_sort(root.begin(), root.end(),
                     [](const auto& a, const auto& b) { return a.first > b.first; });
    res.best = root[0].second;  // fallback if not even depth 1 completes

    path_[0] = g.hash;
    for (int depth = 1; depth < MAX_PLY - 4; ++depth) {
        int alpha = -INF, beta = INF;
        int best = -INF;
        Mv iter_best;
        bool first_done = false;
        std::vector<int> iter_scores(n, -INF);
        for (int i = 0; i < n; ++i) {
            const Mv& m = root[i].second;
            Undo u;
            g.make(m, u);
            int sc;
            if (i == 0) {
                sc = -search(g, depth - 1, -beta, -alpha, 1);
            } else {
                sc = -search(g, depth - 1, -alpha - 1, -alpha, 1);
                if (sc > alpha && !stop_) sc = -search(g, depth - 1, -beta, -alpha, 1);
            }
            g.unmake(u);
            if (stop_) break;
            iter_scores[i] = sc;
            if (i == 0) first_done = true;
            if (sc > best) {
                best = sc;
                iter_best = m;
                if (sc > alpha) alpha = sc;
            }
        }
        if (stop_) {
            // A move that beat the previous best during a partial iteration is still trustworthy.
            if (first_done && iter_best.valid() && iter_best != root[0].second) {
                res.best = iter_best;
                res.score = best;
            }
            break;
        }
        res.best = iter_best;
        res.score = best;
        res.depth = depth;
        // Re-order root moves: best first, the rest by this iteration's scores.
        for (int i = 0; i < n; ++i) root[i].first = iter_scores[i];
        std::stable_sort(root.begin(), root.end(),
                         [](const auto& a, const auto& b) { return a.first > b.first; });

        double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - start_).count();
        if (best >= WIN - 200 || best <= -WIN + 200) break;  // forced result found
        if (el > budget * 0.45) break;                       // next depth would not finish
    }
    res.nodes = nodes_;
    res.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start_).count();
    return res;
}

}  // namespace rs
