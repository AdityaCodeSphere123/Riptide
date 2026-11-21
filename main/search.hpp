// search.hpp - evaluation and iterative-deepening alpha-beta search.
#pragma once

#include <chrono>
#include <cstdint>
#include <unordered_set>
#include <vector>

#include "rules.hpp"

namespace rs {

constexpr int INF = 1000000;
constexpr int WIN = 100000;   // score for a win at the root; WIN - ply for deeper wins
constexpr int MAX_PLY = 64;

struct SearchResult {
    Mv best;
    int score = 0;       // from the root player's point of view
    int depth = 0;       // last fully completed depth
    uint64_t nodes = 0;
    double seconds = 0;
};

class Searcher {
public:
    Searcher();

    // Search the position for g.side within `budget` seconds.
    // `history` holds hashes of positions that already occurred in the game;
    // reaching one again is scored as a (slightly disliked) draw so the bot avoids loops.
    SearchResult think(Game& g, double budget, const std::unordered_set<uint64_t>& history);

    // Static evaluation from the point of view of the side to move.
    int evaluate(const Game& g) const;

private:
    struct TTEntry {
        uint64_t key = 0;
        Mv mv;
        int32_t score = 0;
        int8_t depth = -1;
        uint8_t bound = 0;  // 1 = exact, 2 = lower, 3 = upper
    };

    int search(Game& g, int depth, int alpha, int beta, int ply);
    int qsearch(Game& g, int alpha, int beta, int ply, int qdepth);
    int side_value(const Game& g, int p, bool to_move) const;
    int order_score(const Game& g, const Mv& m, const Mv& tt_move, int ply) const;
    bool repetition(const Game& g, int ply) const;
    int draw_score(const Game& g) const;
    bool time_up();
    void store(uint64_t key, const Mv& mv, int score, int depth, int bound, int ply);

    std::vector<TTEntry> tt_;
    uint64_t tt_mask_ = 0;
    Mv killers_[MAX_PLY][2];
    std::vector<int> history_;  // [from * MAX_CELLS + to]
    uint64_t path_[MAX_PLY + 8] = {};
    const std::unordered_set<uint64_t>* game_history_ = nullptr;
    int root_side_ = 0;
    uint64_t nodes_ = 0;
    bool stop_ = false;
    std::chrono::steady_clock::time_point start_;
    double hard_limit_ = 1.0;
};

}  // namespace rs
