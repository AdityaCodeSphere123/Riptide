// rules.cpp - move generation and make/unmake for Rivers & Stones.
#include "rules.hpp"

#include <random>

namespace rs {

const Zobrist ZOB;

Zobrist::Zobrist() {
    std::mt19937_64 rng(0x5EED5EEDULL);
    for (auto& row : piece)
        for (auto& k : row) k = rng();
    side = rng();
}

static const int DX[4] = {1, -1, 0, 0};
static const int DY[4] = {0, 0, 1, -1};

void Game::setup(int rows, int cols, const std::vector<int>& score_cols) {
    R = rows;
    C = cols;
    N = rows * cols;
    for (int p = 0; p < 2; ++p)
        for (int i = 0; i < N; ++i) own_goal[p][i] = false;
    // Circle scores on row 2, square on row rows-3 (see gameEngine.top/bottom_score_row).
    for (int x : score_cols) {
        if (x < 0 || x >= C) continue;
        if (R > 2) own_goal[CIRCLE][idx(x, 2)] = true;
        if (R - 3 >= 0) own_goal[SQUARE][idx(x, R - 3)] = true;
    }
    // BFS distance to own goal on an empty board, never stepping on forbidden cells.
    for (int p = 0; p < 2; ++p) {
        std::vector<int> q;
        q.reserve(N);
        for (int i = 0; i < N; ++i) {
            dist[p][i] = 99;
            if (own_goal[p][i]) {
                dist[p][i] = 0;
                q.push_back(i);
            }
        }
        for (size_t h = 0; h < q.size(); ++h) {
            int i = q[h], x = x_of(i), y = y_of(i);
            for (int d = 0; d < 4; ++d) {
                int nx = x + DX[d], ny = y + DY[d];
                if (!inb(nx, ny)) continue;
                int j = idx(nx, ny);
                if (forbidden(p, j) || dist[p][j] != 99) continue;
                dist[p][j] = dist[p][i] + 1;
                q.push_back(j);
            }
        }
    }
    clear_board();
}

void Game::clear_board() {
    for (int i = 0; i < N; ++i) cell[i] = 0;
    scored[0] = scored[1] = 0;
    side = CIRCLE;
    hash = 0;
}

void Game::set_cell(int i, uint8_t c) {
    if (cell[i]) remove(i);
    if (c) put(i, c);
}

void Game::set_side(int s) {
    if (s != side) {
        side = s;
        hash ^= ZOB.side;
    }
}

void Game::put(int i, uint8_t c) {
    cell[i] = c;
    hash ^= ZOB.piece[i][c];
    if (is_stone(c) && own_goal[owner_of(c)][i]) ++scored[owner_of(c)];
}

void Game::remove(int i) {
    uint8_t c = cell[i];
    hash ^= ZOB.piece[i][c];
    if (is_stone(c) && own_goal[owner_of(c)][i]) --scored[owner_of(c)];
    cell[i] = 0;
}

// Mirrors gameEngine.get_river_flow_destinations(board, rx, ry, sx, sy, player, river_push).
// r: river cell the flow starts from; s: cell of the moving piece (skipped while scanning).
// With river_push, cell r is treated as if it held the pushing river from s.
int Game::flow(int r, int s, int player, bool river_push, int16_t* out) const {
    static thread_local uint32_t vis[MAX_CELLS], dst[MAX_CELLS];
    static thread_local uint32_t stamp = 0;
    if (++stamp == 0) {  // wrapped: reset marks
        for (int i = 0; i < MAX_CELLS; ++i) vis[i] = dst[i] = 0;
        stamp = 1;
    }
    int q[MAX_CELLS * 4];
    int qh = 0, qt = 0, n = 0;
    q[qt++] = r;
    while (qh < qt) {
        int i = q[qh++];
        if (vis[i] == stamp) continue;
        vis[i] = stamp;
        uint8_t c = (river_push && i == r) ? cell[s] : cell[i];
        if (c == 0) {
            if (!forbidden(player, i) && dst[i] != stamp) {
                dst[i] = stamp;
                out[n++] = int16_t(i);
            }
            continue;
        }
        if (!is_river(c)) continue;
        int x = x_of(i), y = y_of(i);
        int d0 = is_horizontal(c) ? 0 : 2;
        for (int d = d0; d < d0 + 2; ++d) {
            int nx = x + DX[d], ny = y + DY[d];
            while (inb(nx, ny)) {
                int j = idx(nx, ny);
                if (forbidden(player, j)) break;
                uint8_t nc = cell[j];
                if (nc == 0) {
                    if (dst[j] != stamp) {
                        dst[j] = stamp;
                        out[n++] = int16_t(j);
                    }
                    nx += DX[d];
                    ny += DY[d];
                    continue;
                }
                if (j == s) {
                    nx += DX[d];
                    ny += DY[d];
                    continue;
                }
                if (is_river(nc) && qt < MAX_CELLS * 4) q[qt++] = j;
                break;
            }
        }
    }
    return n;
}

int Game::gen_moves(Mv* out) const { return gen_moves_for(side, out); }

int Game::gen_moves_for(int p, Mv* out) const {
    static thread_local uint32_t seen[MAX_CELLS];
    static thread_local uint32_t stamp = 0;
    int16_t buf[MAX_CELLS];
    int n = 0;
    for (int i = 0; i < N; ++i) {
        uint8_t c = cell[i];
        if (!c || owner_of(c) != p) continue;
        if (++stamp == 0) {
            for (int k = 0; k < MAX_CELLS; ++k) seen[k] = 0;
            stamp = 1;
        }
        auto add_move = [&](int to) {
            if (seen[to] == stamp) return;
            seen[to] = stamp;
            Mv m;
            m.action = MOVE;
            m.from = int16_t(i);
            m.to = int16_t(to);
            out[n++] = m;
        };
        int x = x_of(i), y = y_of(i);
        for (int d = 0; d < 4; ++d) {
            int tx = x + DX[d], ty = y + DY[d];
            if (!inb(tx, ty)) continue;
            int t = idx(tx, ty);
            if (forbidden(p, t)) continue;
            uint8_t tc = cell[t];
            if (tc == 0) {
                add_move(t);
            } else if (is_river(tc)) {
                int k = flow(t, i, p, false, buf);
                for (int a = 0; a < k; ++a) add_move(buf[a]);
            } else if (is_stone(c)) {
                // Stone pushes any stone one step, if the landing cell is free.
                int px = tx + DX[d], py = ty + DY[d];
                if (!inb(px, py)) continue;
                int pi = idx(px, py);
                int q = owner_of(tc);
                if (cell[pi] == 0 && !forbidden(p, pi) && !forbidden(q, pi)) {
                    Mv m;
                    m.action = PUSH;
                    m.from = int16_t(i);
                    m.to = int16_t(t);
                    m.pushed = int16_t(pi);
                    out[n++] = m;
                }
            } else {
                // River pushes a stone along the pusher's orientation, through the river network.
                int q = owner_of(tc);
                int k = flow(t, i, q, true, buf);
                for (int a = 0; a < k; ++a) {
                    Mv m;
                    m.action = PUSH;
                    m.from = int16_t(i);
                    m.to = int16_t(t);
                    m.pushed = buf[a];
                    out[n++] = m;
                }
            }
        }
        if (is_stone(c)) {
            Mv m;
            m.action = FLIP;
            m.from = int16_t(i);
            m.orient = RIVER_H;
            out[n++] = m;
            m.orient = RIVER_V;
            out[n++] = m;
        } else {
            Mv m;
            m.action = FLIP;
            m.from = int16_t(i);
            out[n++] = m;
            m.action = ROTATE;
            out[n++] = m;
        }
        if (n > MAX_MOVES - 64) break;  // safety; never reached on normal boards
    }
    return n;
}

bool Game::can_score_next(int i) const {
    uint8_t c = cell[i];
    int p = owner_of(c);
    int x = x_of(i), y = y_of(i);
    int16_t buf[MAX_CELLS];
    for (int d = 0; d < 4; ++d) {
        int tx = x + DX[d], ty = y + DY[d];
        if (!inb(tx, ty)) continue;
        int t = idx(tx, ty);
        if (forbidden(p, t)) continue;
        uint8_t tc = cell[t];
        if (tc == 0) {
            if (own_goal[p][t]) return true;
        } else if (is_river(tc)) {
            int k = flow(t, i, p, false, buf);
            for (int a = 0; a < k; ++a)
                if (own_goal[p][buf[a]]) return true;
        }
    }
    return false;
}

int Game::scored_delta(const Mv& m) const {
    uint8_t c = cell[m.from];
    int p = owner_of(c);
    const bool* g = own_goal[p];
    switch (m.action) {
        case MOVE:
            return is_stone(c) ? int(g[m.to]) - int(g[m.from]) : 0;
        case PUSH: {
            // The pusher always ends up as a stone on `to`.
            int d = int(g[m.to]) - int(is_stone(c) && g[m.from]);
            if (owner_of(cell[m.to]) == p) d += int(g[m.pushed]) - int(g[m.to]);
            return d;
        }
        case FLIP:
            return is_stone(c) ? -int(g[m.from]) : int(g[m.from]);
        default:
            return 0;
    }
}

void Game::make(const Mv& m, Undo& u) {
    u.m = m;
    u.from_c = cell[m.from];
    u.to_c = m.to >= 0 ? cell[m.to] : 0;
    u.pushed_c = m.pushed >= 0 ? cell[m.pushed] : 0;
    uint8_t c = u.from_c;
    switch (m.action) {
        case MOVE:
            remove(m.from);
            put(m.to, c);
            break;
        case PUSH: {
            uint8_t pushed = u.to_c;
            remove(m.from);
            remove(m.to);
            put(m.pushed, pushed);
            put(m.to, is_river(c) ? make_piece(owner_of(c), STONE) : c);
            break;
        }
        case FLIP:
            remove(m.from);
            put(m.from, is_stone(c) ? make_piece(owner_of(c), m.orient) : make_piece(owner_of(c), STONE));
            break;
        case ROTATE:
            remove(m.from);
            put(m.from, make_piece(owner_of(c), kind_of(c) == RIVER_H ? RIVER_V : RIVER_H));
            break;
    }
    side ^= 1;
    hash ^= ZOB.side;
}

void Game::unmake(const Undo& u) {
    const Mv& m = u.m;
    switch (m.action) {
        case MOVE:
            remove(m.to);
            put(m.from, u.from_c);
            break;
        case PUSH:
            remove(m.to);
            remove(m.pushed);
            put(m.to, u.to_c);
            put(m.from, u.from_c);
            break;
        default:
            remove(m.from);
            put(m.from, u.from_c);
            break;
    }
    side ^= 1;
    hash ^= ZOB.side;
}

}  // namespace rs
