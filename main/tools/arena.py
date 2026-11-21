"""Headless match runner for Rivers & Stones agents.

Each agent runs in its own subprocess, so two different C++ builds (both named
student_agent_module) can play each other. Rules, clocks and the 1000-turn limit
follow gameEngine.py: an invalid move or None passes the turn, running out of time loses.

Agent spec:  DIR:MODULE[:CLASS]   (CLASS defaults to StudentAgent)
  e.g.  .:student_agent_cpp        the C++ bot in this folder
        .:agent:RandomAgent        the random agent
        .:student_agent            the Python student agent

Run from the main/ folder:
  python3 tools/arena.py .:student_agent_cpp .:agent:RandomAgent --games 4 --time 1
"""
import argparse
import concurrent.futures as cf
import json
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
MAIN = os.path.dirname(HERE)
sys.path.insert(0, MAIN)
import gameEngine as ge  # noqa: E402


# ---------------------------------------------------------------- worker side
def worker(spec, player):
    """Runs inside the subprocess: load the agent and answer move requests."""
    parts = spec.split(":")
    d, mod = parts[0], parts[1]
    cls = parts[2] if len(parts) > 2 else "StudentAgent"
    proto = os.fdopen(os.dup(1), "w")
    os.dup2(2, 1)  # anything the agent prints goes to stderr, not the protocol
    sys.stdout = sys.stderr
    d = os.path.abspath(d)
    os.chdir(d)
    sys.path.insert(0, d)
    import importlib

    agent = getattr(importlib.import_module(mod), cls)(player)

    class P:
        def __init__(self, o, s, ori):
            self.owner, self.side, self.orientation = o, s, ori or "horizontal"

        def copy(self):
            return P(self.owner, self.side, self.orientation)

        def to_dict(self):
            return {"owner": self.owner, "side": self.side, "orientation": self.orientation}

    for line in sys.stdin:
        req = json.loads(line)
        board = [[P(c["owner"], c["side"], c.get("orientation")) if c else None for c in row]
                 for row in req["board"]]
        try:
            mv = agent.choose(board, req["rows"], req["cols"], req["score_cols"], req["t_self"], req["t_opp"])
        except Exception as e:  # report and pass
            print("agent error:", repr(e), file=sys.stderr)
            mv = None
        if mv is not None and not isinstance(mv, dict):
            mv = dict(mv)
        proto.write(json.dumps(mv, default=list) + "\n")
        proto.flush()


# ---------------------------------------------------------------- referee side
class Remote:
    def __init__(self, spec, player, quiet=True):
        self.p = subprocess.Popen(
            [sys.executable, os.path.abspath(__file__), "--worker", spec, player],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL if quiet else None, text=True, bufsize=1)

    def choose(self, board, rows, cols, sc, t_self, t_opp):
        req = {"board": [[p.to_dict() if p else None for p in row] for row in board],
               "rows": rows, "cols": cols, "score_cols": sc, "t_self": t_self, "t_opp": t_opp}
        self.p.stdin.write(json.dumps(req) + "\n")
        self.p.stdin.flush()
        line = self.p.stdout.readline()
        return json.loads(line) if line else None

    def close(self):
        try:
            self.p.stdin.close()
            self.p.wait(timeout=5)
        except Exception:
            self.p.kill()


def play(circle_spec, square_spec, time_per_player, verbose=False):
    rows, cols = ge.DEFAULT_ROWS, ge.DEFAULT_COLS
    sc = ge.score_cols_for(cols)
    board = ge.default_start_board(rows, cols)
    agents = {"circle": Remote(circle_spec, "circle"), "square": Remote(square_spec, "square")}
    timers = {"circle": time_per_player, "square": time_per_player}
    current, winner, reason, invalid = "circle", None, "turn limit", {"circle": 0, "square": 0}
    turn = 0
    try:
        while turn <= 1000:
            t0 = time.time()
            mv = agents[current].choose(board, rows, cols, sc, timers[current], timers[ge.opponent(current)])
            timers[current] -= time.time() - t0
            if timers[current] <= 0:
                winner, reason = ge.opponent(current), f"{current} timed out"
                break
            if mv is not None:
                ok, msg = ge.validate_and_apply_move(board, mv, current, rows, cols, sc)
                if not ok:
                    invalid[current] += 1
                    if verbose:
                        print(f"  invalid move by {current}: {mv} ({msg})")
            w = ge.check_win(board, rows, cols, sc)
            if w:
                winner, reason = w, "4 stones scored"
                break
            current = ge.opponent(current)
            turn += 1
    finally:
        for a in agents.values():
            a.close()
    scores = ge.compute_final_scores(board, winner, rows, cols, sc, remaining_times=timers)
    if verbose:
        print(ge.board_to_ascii(board, rows, cols, sc))
    return {"winner": winner, "reason": reason, "turns": turn, "timers": timers,
            "scores": scores, "invalid": invalid}


def main():
    if len(sys.argv) > 1 and sys.argv[1] == "--worker":
        worker(sys.argv[2], sys.argv[3])
        return
    ap = argparse.ArgumentParser()
    ap.add_argument("a", help="agent A spec")
    ap.add_argument("b", help="agent B spec")
    ap.add_argument("--games", type=int, default=2, help="games (colours alternate)")
    ap.add_argument("--time", type=float, default=1.0, help="minutes per player")
    ap.add_argument("--jobs", type=int, default=2, help="games played in parallel")
    ap.add_argument("--verbose", action="store_true")
    args = ap.parse_args()

    tally = {"A": 0, "B": 0, "draw": 0}
    jobs = []
    with cf.ThreadPoolExecutor(max_workers=args.jobs) as ex:
        for g in range(args.games):
            a_is_circle = g % 2 == 0
            c, s = (args.a, args.b) if a_is_circle else (args.b, args.a)
            jobs.append((g, a_is_circle, ex.submit(play, c, s, args.time * 60, args.verbose)))
        for g, a_is_circle, fut in jobs:
            r = fut.result()
            a_col = "circle" if a_is_circle else "square"
            who = "draw" if r["winner"] is None else ("A" if r["winner"] == a_col else "B")
            tally[who] += 1
            print(f"game {g + 1}: A={a_col:6s} winner={who:4s} ({r['reason']}, {r['turns']} turns) "
                  f"clock left C={r['timers']['circle']:.1f}s S={r['timers']['square']:.1f}s "
                  f"invalid={r['invalid']}", flush=True)
    print(f"\nA ({args.a}) {tally['A']}  -  B ({args.b}) {tally['B']}  -  draws {tally['draw']}")


if __name__ == "__main__":
    main()
