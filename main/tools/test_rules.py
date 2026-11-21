"""Cross-check the C++ move generator against gameEngine.py.

Plays random games with the engine and, at every position, checks for both players that
  * the C++ legal-move set equals the engine's (compute_valid_targets + flips/rotations,
    with pushes filtered by validate_and_apply_move), and
  * applying each C++ move gives exactly the board the engine produces.

Run from the main/ folder:  python3 tools/test_rules.py [games] [seed]
"""
import copy
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import gameEngine as ge  # noqa: E402
from student_agent_cpp import convert_board_to_dict  # noqa: E402
import build.student_agent_module as sam  # noqa: E402

CODE = {("circle", "stone"): 1, ("circle", "horizontal"): 2, ("circle", "vertical"): 3,
        ("square", "stone"): 4, ("square", "horizontal"): 5, ("square", "vertical"): 6}


def encode(board):
    out = []
    for row in board:
        for p in row:
            if p is None:
                out.append("0")
            else:
                key = (p.owner, "stone" if p.side == "stone" else p.orientation)
                out.append(str(CODE[key]))
    return "".join(out)


def key_of(m):
    a = m["action"]
    f = tuple(m["from"])
    if a == "move":
        return ("move", f, tuple(m["to"]))
    if a == "push":
        return ("push", f, tuple(m["to"]), tuple(m["pushed_to"]))
    if a == "flip":
        return ("flip", f, m.get("orientation") or "")
    return ("rotate", f)


def engine_moves(board, player, rows, cols, sc):
    out = []
    for y in range(rows):
        for x in range(cols):
            p = board[y][x]
            if not p or p.owner != player:
                continue
            info = ge.compute_valid_targets(board, x, y, player, rows, cols, sc)
            for t in info["moves"]:
                out.append({"action": "move", "from": [x, y], "to": list(t)})
            for (t, d) in info["pushes"]:
                m = {"action": "push", "from": [x, y], "to": list(t), "pushed_to": list(d)}
                ok, _ = ge.validate_and_apply_move(copy.deepcopy(board), m, player, rows, cols, sc)
                if ok:
                    out.append(m)
            if p.side == "stone":
                out.append({"action": "flip", "from": [x, y], "orientation": "horizontal"})
                out.append({"action": "flip", "from": [x, y], "orientation": "vertical"})
            else:
                out.append({"action": "flip", "from": [x, y]})
                out.append({"action": "rotate", "from": [x, y]})
    return out


def cpp_moves(agent, board, player, rows, cols, sc):
    res = []
    for m in agent.legal_moves(convert_board_to_dict(board), rows, cols, sc, player):
        d = {"action": m.action, "from": m.from_pos, "to": m.to_pos}
        if m.action == "push":
            d["pushed_to"] = m.pushed_to
        if m.action == "flip" and m.orientation:
            d["orientation"] = m.orientation
        res.append(d)
    return res


def main():
    games = int(sys.argv[1]) if len(sys.argv) > 1 else 40
    rng = random.Random(int(sys.argv[2]) if len(sys.argv) > 2 else 1)
    rows, cols = ge.DEFAULT_ROWS, ge.DEFAULT_COLS
    sc = ge.score_cols_for(cols)
    agent = sam.StudentAgent("circle")
    positions = moves_checked = 0
    for g in range(games):
        board = ge.default_start_board(rows, cols)
        player = "circle"
        for ply in range(rng.randint(20, 160)):
            for who in ("circle", "square"):
                ref = engine_moves(board, who, rows, cols, sc)
                mine = cpp_moves(agent, board, who, rows, cols, sc)
                rk = sorted(key_of(m) for m in ref)
                mk = sorted(key_of(m) for m in mine)
                if rk != mk:
                    print("MISMATCH at game", g, "ply", ply, "player", who)
                    print(ge.board_to_ascii(board, rows, cols, sc))
                    print("engine only:", sorted(set(rk) - set(mk)))
                    print("c++ only:   ", sorted(set(mk) - set(rk)))
                    print("dupes c++:", len(mk) - len(set(mk)))
                    sys.exit(1)
                after = agent.boards_after_moves(convert_board_to_dict(board), rows, cols, sc, who)
                for m, b in zip(mine, after):
                    nb = copy.deepcopy(board)
                    ok, msg = ge.validate_and_apply_move(nb, m, who, rows, cols, sc)
                    if not ok or encode(nb) != b:
                        print("APPLY MISMATCH", m, ok, msg)
                        sys.exit(1)
                    moves_checked += 1
                positions += 1
            ref = engine_moves(board, player, rows, cols, sc)
            # bias towards flips/rotations so positions get lots of rivers
            m = rng.choice(ref)
            ok, msg = ge.validate_and_apply_move(board, m, player, rows, cols, sc)
            assert ok, msg
            if ge.check_win(board, rows, cols, sc):
                break
            player = ge.opponent(player)
    print(f"OK: {positions} positions, {moves_checked} moves matched the engine exactly")


if __name__ == "__main__":
    main()
