"""
Student Agent Implementation for River and Stones Game

This file contains the essential utilities and template for implementing your AI agent.
Your task is to complete the StudentAgent class with intelligent move selection.

Game Rules:
- Goal: Get 4 of your stones into the opponent's scoring area
- Pieces can be stones or rivers (horizontal/vertical orientation)  
- Actions: move, push, flip (stone↔️river), rotate (river orientation)
- Rivers enable flow-based movement across the board

Your Task:
Implement the choose() method in the StudentAgent class to select optimal moves.
You may add any helper methods and modify the evaluation function as needed.
"""

import random
import copy
from typing import List, Dict, Any, Optional, Tuple
from abc import ABC, abstractmethod
# Avoid importing gameEngine at module import time to prevent circular imports
# (agent.py imports student_agent, and gameEngine imports agent). Import
# gameEngine helpers locally where needed instead.

Move = Dict[str, Any]

DEPTH = 1
BEAM_WIDTH = 6

PIECE_SCORING_WEIGHT = 100_000
PIECE_DISTANCE_WEIGHT = 60.0
PIECE_MOBILITY_WEIGHT = 8.0
RIVER_MOBILITY_WEIGHT = 6.0
# ==================== GAME UTILITIES ====================
# Essential utility functions for game state analysis

def in_bounds(x: int, y: int, rows: int, cols: int) -> bool:
    """Check if coordinates are within board boundaries."""
    return 0 <= x < cols and 0 <= y < rows

def score_cols_for(cols: int) -> List[int]:
    """Get the column indices for scoring areas."""
    w = 4
    start = max(0, (cols - w) // 2)
    return list(range(start, start + w))

def top_score_row() -> int:
    """Get the row index for Circle's scoring area."""
    return 2

def bottom_score_row(rows: int) -> int:
    """Get the row index for Square's scoring area."""
    return rows - 3

def is_opponent_score_cell(x: int, y: int, player: str, rows: int, cols: int, score_cols: List[int]) -> bool:
    """Check if a cell is in the opponent's scoring area."""
    if player == "circle":
        return (y == bottom_score_row(rows)) and (x in score_cols)
    else:
        return (y == top_score_row()) and (x in score_cols)

def is_own_score_cell(x: int, y: int, player: str, rows: int, cols: int, score_cols: List[int]) -> bool:
    """Check if a cell is in the player's own scoring area."""
    if player == "circle":
        return (y == top_score_row()) and (x in score_cols)
    else:
        return (y == bottom_score_row(rows)) and (x in score_cols)

def get_opponent(player: str) -> str:
    """Get the opponent player identifier."""
    return "square" if player == "circle" else "circle"

# ==================== BOARD MOVE GENERATION ====================

def distance_value(dist: float) -> float:
    return 2000/(dist + 1)

def generate_all_moves(board:List[List[Optional[Any]]],
                       player:str, rows:int, cols:int, score_cols:List[int]) -> List[Dict[str,Any]]:
    from gameEngine import get_river_flow_destinations
    # This is a convenience implementation; agents have their own generators,
    # but main provides this as well for reference or alternative usage.
    moves=[]
    dirs=[(1,0),(-1,0),(0,1),(0,-1)]
    for y in range(rows):
        for x in range(cols):
            p = board[y][x]
            if not p or p.owner != player: continue
            if p.side == "stone":
                for dx,dy in dirs:
                    nx,ny = x+dx,y+dy
                    if not in_bounds(nx,ny,rows,cols): continue
                    if is_opponent_score_cell(nx,ny,player,rows,cols,score_cols): continue
                    if board[ny][nx] is None:
                        moves.append({"action":"move","from":[x,y],"to":[nx,ny]})
                    else:
                        target = board[ny][nx]
                        if target.side == "river":
                            # moves that flow through the river
                            flow = get_river_flow_destinations(board, nx, ny, x, y, player, rows, cols, score_cols)
                            for d in flow:
                                moves.append({"action":"move","from":[x,y],"to":d})
                        else:
                            # moves to push the stone pieces (can push self and opponent pieces both)
                            px,py = nx+dx, ny+dy
                            if in_bounds(px,py,rows,cols) and board[py][px] is None and not is_opponent_score_cell(px,py,target.owner,rows,cols,score_cols):
                                moves.append({"action":"push","from":[x,y],"to":[nx,ny],"pushed_to":[px,py]})
                # flips (do NOT mutate the board's piece; just propose flip moves)
                for ori in ("horizontal","vertical"):
                    moves.append({"action":"flip","from":[x,y],"orientation":ori})
            else:
                for dx,dy in dirs:
                    nx,ny = x+dx,y+dy
                    if not in_bounds(nx,ny,rows,cols): continue
                    if is_opponent_score_cell(nx,ny,player,rows,cols,score_cols): continue
                    if board[ny][nx] is None:
                        moves.append({"action":"move","from":[x,y],"to":[nx,ny]})
                    else:
                        target = board[ny][nx]
                        if target.side == "river":
                            # moves that flow through the river
                            flow = get_river_flow_destinations(board, nx, ny, x, y, player, rows, cols, score_cols)
                            for d in flow:
                                moves.append({"action":"move","from":[x,y],"to":d})
                        else:
                            # moves to push the stone pieces (can push self and opponent pieces both)
                            px,py = nx+dx, ny+dy
                            if in_bounds(px,py,rows,cols) and board[py][px] is None and not is_opponent_score_cell(px,py,target.owner,rows,cols,score_cols):
                                moves.append({"action":"push","from":[x,y],"to":[nx,ny],"pushed_to":[px,py]})
                # flip to stone side
                moves.append({"action":"flip","from":[x,y]})
                # rotate (propose rotate move without mutating the piece)
                moves.append({"action":"rotate","from":[x,y]})
    return moves

# ==================== BOARD EVALUATION ====================

def count_stones_in_scoring_area(board: List[List[Any]], player: str, rows: int, cols: int, score_cols: List[int]) -> int:
    """Count how many stones a player has in their scoring area."""
    count = 0
    
    if player == "circle":
        score_row = top_score_row()
    else:
        score_row = bottom_score_row(rows)
    
    for x in score_cols:
        if in_bounds(x, score_row, rows, cols):
            piece = board[score_row][x]
            if piece and piece.owner == player:
                if piece.side == "stone":
                    count += 1
                else:
                    count += 0.5  # partial credit for river in scoring area
    
    return count

def basic_evaluate_board(board: List[List[Any]], player: str, rows: int, cols: int, score_cols: List[int]) -> float:
    """
    Basic board evaluation function.
    
    Returns a score where higher values are better for the given player.
    Students can use this as a starting point and improve it.
    """
    score = 0.0
    opponent = get_opponent(player)
    
    # Count stones in scoring areas
    player_scoring_stones = count_stones_in_scoring_area(board, player, rows, cols, score_cols)
    opponent_scoring_stones = count_stones_in_scoring_area(board, opponent, rows, cols, score_cols)
    
    score += player_scoring_stones * 100  
    score -= opponent_scoring_stones * 100  
    
    # Count total pieces and positional factors
    for y in range(rows):
        for x in range(cols):
            piece = board[y][x]
            if piece and piece.owner == player and piece.side == "stone":
                # Basic positional scoring
                if player == "circle":
                    score += (rows - y) * 0.1
                else:
                    score += y * 0.1
    
    return score

def manhattan_distance(x1: int, y1: int, x2: int, y2: int) -> int:
    """Calculate Manhattan distance between two points."""
    return abs(x1 - x2) + abs(y1 - y2)

def manhattan_distance_to_nearest_scoring_area(x: int, y: int, player: str, rows: int, cols: int, score_cols: List[int]) -> int:
    """Calculate Manhattan distance from a point to the nearest scoring area."""
    if player == "circle":
        target_row = top_score_row()
    else:
        target_row = bottom_score_row(rows)
    
    min_distance = float('inf')
    for sc in score_cols:
        distance = manhattan_distance(x, y, sc, target_row)
        if distance < min_distance:
            min_distance = distance
    
    return min_distance

def manhattan_distance_to_nearest_empty_scoring_area(board: List[List[Any]], x: int, y: int, player: str, rows: int, cols: int, score_cols: List[int]) -> int:
    """Calculate Manhattan distance from a point to the nearest scoring area."""
    if player == "circle":
        target_row = top_score_row()
    else:
        target_row = bottom_score_row(rows)
    
    min_distance = float('inf')
    for sc in score_cols:
        if y == target_row and x == sc:
            return 0
        if board[target_row][sc] is not None:
            continue  # Skip occupied scoring cells
        distance = manhattan_distance(x, y, sc, target_row)
        if distance < min_distance:
            min_distance = distance
    
    return min_distance


def _bfs_mobility(board, player, rows, cols, score_cols, distance_grid):
    mobility = 0.0
    directions = ((1,0), (-1,0), (0,1), (0,-1))

    def dv(x, y):
        # MUST be decreasing in distance
        return distance_value(distance_grid[y][x])

    for y in range(rows):
        for x in range(cols):
            piece = board[y][x]
            if not piece or piece.owner != player:
                continue

            if piece.side == "stone":
                cur = dv(x, y)
                best_gain = 0.0
                # reward potential *improvement* to any empty neighbor
                for dx, dy in directions:
                    nx, ny = x + dx, y + dy
                    if not in_bounds(nx, ny, rows, cols):
                        continue
                    if board[ny][nx] is None:
                        gain = max(0.0, cur - dv(nx, ny))
                        best_gain = max(best_gain, gain)
                mobility += best_gain

            # else:  # river
            #     flow_bonus = 0.0
            #     try:
            #         from gameEngine import get_river_flow_destinations
            #         flow_cells = get_river_flow_destinations(
            #             board, x, y, x, y, piece.owner, rows, cols, score_cols
            #         )
            #         # Only count empty, closer cells
            #         cur = dv(x, y)
            #         gains = [
            #             max(0.0, cur - dv(fx, fy))
            #             for (fx, fy) in flow_cells
            #             if board[fy][fx] is None
            #         ]
            #         # smooth aggregate: prefer some traffic but avoid huge inflation
            #         flow_bonus = min(1.2, sum(gains))
            #     except ImportError:
            #         pass

            #     # Modest orientation bias, scaled by actual usable flow
            #     if getattr(piece, "orientation", None) == "vertical":
            #         mobility += 0.2 + 0.9 * flow_bonus
            #     else:
            #         mobility += 0.1 + 0.5 * flow_bonus
    return mobility

def _river_lane_potential(board, player, rows, cols, score_cols, distance_grid):
    try:
        from gameEngine import get_river_flow_destinations
    except ImportError:
        return 0.0

    def dist(y, x):  # keep your grid indexing consistent
        return distance_value(distance_grid[y][x])

    total_gain = 0.0
    for y in range(rows):
        for x in range(cols):
            piece = board[y][x]
            if not piece or piece.owner != player or piece.side != "river":
                continue

            curd = dist(y, x)
            gains = 0.0
            flow_cells = get_river_flow_destinations(board, x, y, x, y, player, rows, cols, score_cols)
            for fx, fy in flow_cells:
                if board[fy][fx] is None:  # <- critical: empties only
                    gains += max(0.0, dist(fy, fx))
            total_gain += gains
    return total_gain

def bfs_river_aware_distances(board: List[List[Any]],
                                                 player: str,
                                                 rows: int, cols: int,
                                                 score_cols: List[int]) -> List[List[int]]:
    """
    River-aware multi-source distance using graph reversal.

    Build reversed edges by asking the engine: "from cell (vx,vy), which target
    cells can that piece reach in one legal move?" For each returned destination
    dest we add an edge dest <- (vx,vy). Then BFS from seeded scoring cells
    over this reversed graph to compute minimal MOVE-count to reach a scoring cell.

    Returns the same shaped dist grid (rows x cols) where dist[y][x] is minimal
    number of moves for a piece at (x,y) to reach an empty scoring cell (or a
    stone already in scoring row). Unreachable cells are set to rows*cols.
    """
    from collections import deque

    maxd = rows * cols
    dist = [[maxd for _ in range(cols)] for _ in range(rows)]

    # target scoring row for this player
    target_row = top_score_row() if player == "circle" else bottom_score_row(rows)

    # Try to import authoritative move generator (best). Fallback to agent helper.
    from gameEngine import compute_valid_targets as compute_valid_targets_fn

    # Build reversed adjacency lists: for each cell (vx,vy) compute where it CAN go,
    # then for each dest add (vx,vy) as a predecessor of dest.
    rev_preds: List[List[List[Tuple[int,int]]]] = [[[] for _ in range(cols)] for _ in range(rows)]

    # compute_valid_targets expects (board, sx, sy, player, rows, cols, score_cols)
    # We must supply 'player' as mover's owner to reflect correct valid moves.
    for vy in range(rows):
        for vx in range(cols):
            # If there is no piece or piece belongs to other player, still compute for both owners?
            # We want distances for stones of 'player' and also for opponent stones (we call function twice externally),
            # so here we call compute_valid_targets with the given `player` **and** we will call this function
            # separately for opponent when needed by caller. So we pass `player` argument as provided.
            try:
                info = compute_valid_targets_fn(board, vx, vy, player, rows, cols, score_cols)
            except Exception:
                # if compute fails for this cell, skip adding preds for it (safe)
                continue
            # moves: set of (tx,ty) -- these are landing squares for the mover
            moves = info.get('moves', set())
            for (tx, ty) in moves:
                if in_bounds(tx, ty, rows, cols):
                    rev_preds[ty][tx].append((vx, vy))
            # pushes: list of ((tx,ty),(ptx,pty)) where mover lands at (tx,ty)
            pushes = info.get('pushes', [])
            for of, pf in pushes:
                tx, ty = of
                if in_bounds(tx, ty, rows, cols):
                    rev_preds[ty][tx].append((vx, vy))

    # Seed BFS queue with empty scoring cells and player's stones already in scoring row
    q = deque()
    for sc in score_cols:
        if in_bounds(sc, target_row, rows, cols) and board[target_row][sc] is None:
            dist[target_row][sc] = 0
            q.append((sc, target_row))

    for sc in score_cols:
        if in_bounds(sc, target_row, rows, cols):
            piece = board[target_row][sc]
            if piece is not None and getattr(piece, "owner", None) == player and getattr(piece, "side", None) == "stone":
                if dist[target_row][sc] != 0:
                    dist[target_row][sc] = 0
                    q.append((sc, target_row))

    # If no seeds, nothing reachable
    if not q:
        return dist

    # BFS over reversed graph (traverses predecessors)
    while q:
        cx, cy = q.popleft()
        cd = dist[cy][cx]
        for (px, py) in rev_preds[cy][cx]:
            # predecessor cell (px,py) can reach (cx,cy) in one move, so its distance is cd+1
            if dist[py][px] > cd + 1:
                dist[py][px] = cd + 1
                q.append((px, py))

    return dist

def bfs_evaluate_board(board: List[List[Any]], player: str, rows: int, cols: int, score_cols: List[int], dist_grid_player: List[List[int]]) -> float:
    """
    Enhanced board evaluation using reachable distances precomputed by multi-source BFS.

    Uses multi_source_distance_to_empty_scoring_cells to compute a distance grid for every cell
    (occupied or empty). Then scores the board by:
      - stones in scoring area (big weight),
      - closeness (small distance => higher score) of up to 5 closest stones for each side,
      - small positional bias to break ties.
    """
    score = 0.0
    opponent = get_opponent(player)

    # direct scoring area counts (very high weight)
    player_scoring_stones = count_stones_in_scoring_area(board, player, rows, cols, score_cols)
    opponent_scoring_stones = count_stones_in_scoring_area(board, opponent, rows, cols, score_cols)
    score += player_scoring_stones * 100
    score -= opponent_scoring_stones * 100

    player_dists: List[int] = []

    for y in range(rows):
        for x in range(cols):
            piece = board[y][x]
            if piece and piece.side == 'stone':
                if piece.owner == player:
                    d = dist_grid_player[y][x]
                    player_dists.append(d)

    player_dists.sort()

    # Score up to 5 closest stones non target reached stones for each side.
    # Closer => higher contribution (capped).
    for d in player_dists[:6]:
        score += distance_value(d)
            
    # small positional bias to break ties (keeps moves forward oriented) till 
    # it reaches 2nd last row (circle) or 2nd row (square)
    for y in range(rows):
        for x in range(cols):
            piece = board[y][x]
            if piece and piece.owner == player and piece.side == "stone":
                if player == "circle" and y < rows - 2:
                    score += (rows - y) * 0.01
                elif player == "square" and y > 1:
                    score += y * 0.01

    return score

def heuristic_evaluate_board(board: List[List[Any]], player: str, rows: int, cols: int, score_cols: List[int]) -> float:
    """
    Heuristic board evaluation using approximate mobility and river lane potential.

    Scores the board by:
      - stones in scoring area (big weight),
      - approximate mobility of pieces (medium weight),
      - river lane potential (medium weight),
      - small positional bias to break ties.
    """
    score = 0.0
    opponent = get_opponent(player)

    maxd = rows * cols
    
    # Number of stones in scoring areas (very high weight)
    player_scoring_stones = count_stones_in_scoring_area(board, player, rows, cols, score_cols)
    opponent_scoring_stones = count_stones_in_scoring_area(board, opponent, rows, cols, score_cols)
    score += player_scoring_stones * PIECE_SCORING_WEIGHT
    score -= opponent_scoring_stones * PIECE_SCORING_WEIGHT

    # Use the O(rows*cols) multi-source BFS that fills distances for every cell.
    dist_grid_player = bfs_river_aware_distances(board, player, rows, cols, score_cols)
    dist_grid_opp = bfs_river_aware_distances(board, opponent, rows, cols, score_cols)


    # bfs evaluation (very high weight)
    score += bfs_evaluate_board(board, player, rows, cols, score_cols, dist_grid_player) * PIECE_DISTANCE_WEIGHT
    score -= bfs_evaluate_board(board, opponent, rows, cols, score_cols, dist_grid_opp) * PIECE_DISTANCE_WEIGHT

    # Approximate mobility (medium weight)
    player_mobility = _bfs_mobility(board, player, rows, cols, score_cols, dist_grid_player)
    opponent_mobility = _bfs_mobility(board, opponent, rows, cols, score_cols, dist_grid_opp)
    score += player_mobility * PIECE_MOBILITY_WEIGHT
    score -= opponent_mobility * PIECE_MOBILITY_WEIGHT

    # River lane potential (medium weight)
    player_river_potential = _river_lane_potential(board, player, rows, cols, score_cols, dist_grid_player)
    opponent_river_potential = _river_lane_potential(board, opponent, rows, cols, score_cols, dist_grid_opp)
    score += player_river_potential * RIVER_MOBILITY_WEIGHT
    score -= opponent_river_potential * RIVER_MOBILITY_WEIGHT
            
    # no need for tie-breaking positional bias here
    return score

def manhattan_evaluate_board(board: List[List[Any]], player: str, rows: int, cols: int, score_cols: List[int]) -> float:
    """
    Board evaluation using Manhattan distances to nearest empty scoring cells.

    Scores the board by:
      - stones in scoring area (big weight),
      - closeness (small distance => higher score) of up to 5 closest stones for each side,
      - small positional bias to break ties.
    """
    score = 0.0
    opponent = get_opponent(player)

    # direct scoring area counts (very high weight)
    player_scoring_stones = count_stones_in_scoring_area(board, player, rows, cols, score_cols)
    opponent_scoring_stones = count_stones_in_scoring_area(board, opponent, rows, cols, score_cols)
    score += player_scoring_stones * 2000
    score -= opponent_scoring_stones * 2000

    player_dists: List[int] = []
    opp_dists: List[int] = []

    for y in range(rows):
        for x in range(cols):
            piece = board[y][x]
            if piece and piece.side == 'stone':
                if piece.owner == player:
                    d = manhattan_distance_to_nearest_empty_scoring_area(board, x, y, player, rows, cols, score_cols)
                    player_dists.append(d)
                else:
                    d = manhattan_distance_to_nearest_empty_scoring_area(board, x, y, opponent, rows, cols, score_cols)
                    opp_dists.append(d)

    player_dists.sort()
    opp_dists.sort()

    # Score up to 5 closest stones non target reached stones for each side.
    # Closer => higher contribution (capped).
    count = 0
    maxd = rows + cols
    for d in player_dists:
        if d == 0:
            score += 2000  # bonus for being in scoring area (but not counted already)
            continue # don't count scoring stones here
        if d==1:
            score += 500  # bonus for being in scoring area (but not counted already)
            continue
        else:
            score += max(0, (maxd - d))
        count += 1
        if count >= 5:
            break    

    count = 0
    for d in opp_dists:
        if d == 0:
            score -= 2000  # penalty for opponent being in scoring area (but not counted already)
            continue # don't

def move_priority(move: Dict[str, Any]) -> int:
    """Simple priority to prefer certain move types (higher is better).
    Order: move > push > flip > rotate (so rotate is least preferred).
    """
    action = move.get('action') if isinstance(move, dict) else None
    if action == 'move':
        return 4
    if action == 'push':
        return 3
    if action == 'flip':
        return 2
    if action == 'rotate':
        return 1
    return 0

def simulate_move(board: List[List[Any]], move: Dict[str, Any], player: str, rows: int, cols: int, score_cols: List[int]) -> Tuple[bool, Any]:
    """
    Simulate a move on a copy of the board.
    
    Args:
        board: Current board state
        move: Move to simulate
        player: Player making the move
        rows, cols: Board dimensions
        score_cols: Scoring column indices
    
    Returns:
        (success: bool, new_board_state or error_message)
    """
    # Import the game engine's move validation function
    try:
        from gameEngine import validate_and_apply_move
        board_copy = copy.deepcopy(board)
        success, message = validate_and_apply_move(board_copy, move, player, rows, cols, score_cols)
        return success, board_copy if success else message
    except ImportError:
        # Fallback to basic simulation if game engine not available
        return True, copy.deepcopy(board)
    


def _cell_snapshot(board: List[List[Any]], x:int, y:int) -> Optional[Dict]:
    """Return None if empty, else {'obj':obj, 'attrs': dict(...)}"""
    cell = board[y][x]
    if cell is None:
        return None
    try:
        attrs = dict(vars(cell))
    except TypeError:
        # fallback: conservative attribute capture (works for many simple objects)
        attrs = {k: getattr(cell, k) for k in dir(cell)
                 if not k.startswith("_") and hasattr(cell, k)}
    return {"obj": cell, "attrs": attrs}

def _make_change_entry(board: List[List[Any]], x:int, y:int) -> Dict:
    return {"x": x, "y": y, "was": _cell_snapshot(board, x, y)}

def reverse_changes(board: List[List[Any]], changes: List[Dict]) -> None:
    """
    Reverse a list of change entries produced by validate_and_apply_move_changes.
    This restores object identity and attributes for each cell recorded.
    """
    # Restore each snapshot exactly as recorded
    for c in changes:
        x = c["x"]; y = c["y"]
        snap = c["was"]
        if snap is None:
            board[y][x] = None
        else:
            obj = snap["obj"]
            # clear any other cell that currently references this same object
            # (prevents duplicates if the object moved)
            rows = len(board); cols = len(board[0]) if rows else 0
            for ry in range(rows):
                for rx in range(cols):
                    if board[ry][rx] is obj and (rx,ry) != (x,y):
                        board[ry][rx] = None
            board[y][x] = obj
            # restore attributes
            try:
                vars(obj).clear()
                vars(obj).update(snap["attrs"])
            except TypeError:
                for k,v in snap["attrs"].items():
                    try:
                        setattr(obj, k, v)
                    except Exception:
                        pass

def validate_and_apply_move_changes(board:List[List[Any]],
                                    move:Dict[str,Any],
                                    player:str,
                                    rows:int, cols:int, score_cols:List[int]) -> Tuple[bool,str,List[Dict]]:
    """
    Validate and apply the move in-place. Returns (success, msg, changes).
    `changes` is a list of per-cell snapshots describing the previous state; use reverse_changes(board, changes) to undo.
    """
    if not isinstance(move, dict):
        return False, "move must be dict", []

    # Import helpers lazily to avoid circular imports at module load time.
    try:
        from gameEngine import compute_valid_targets, get_river_flow_destinations
    except Exception:
        # fallback to agent helpers if gameEngine not available
        try:
            from agent import agent_compute_valid_moves as compute_valid_targets, agent_river_flow as get_river_flow_destinations
        except Exception:
            # last resort: set placeholders that will raise if used
            compute_valid_targets = None
            get_river_flow_destinations = None

    action = move.get("action")
    # helper lambdas from your original code - assume these exist globally:
    # in_bounds(x,y,rows,cols), is_opponent_score_cell(x,y,player,rows,cols,score_cols),
    # compute_valid_targets(...), get_river_flow_destinations(...)
    # If names differ, adapt them.

    # collect coordinates that will be modified (order matters for stable undo)
    coords: List[Tuple[int,int]] = []

    if action == "move":
        fr = move.get("from"); to = move.get("to")
        if not fr or not to:
            return False, "move needs from & to", []
        fx,fy = int(fr[0]), int(fr[1]); tx,ty = int(to[0]), int(to[1])
        if not in_bounds(fx,fy,rows,cols) or not in_bounds(tx,ty,rows,cols):
            return False, "oob", []
        if is_opponent_score_cell(tx,ty,player,rows,cols,score_cols):
            return False, "can't go into opponent score", []
        piece = board[fy][fx]
        if piece is None or piece.owner != player:
            return False, "invalid piece", []

        if board[ty][tx] is None:
            coords = [(fx,fy),(tx,ty)]
            # snapshot then move
            changes = [_make_change_entry(board,x,y) for x,y in coords]
            board[ty][tx] = board[fy][fx]; board[fy][fx] = None
            return True, "moved", changes

        # destination occupied -> requires pushed_to
        pushed = move.get("pushed_to")
        if not pushed:
            return False, "destination occupied; pushed_to required", []
        ptx,pty = int(pushed[0]), int(pushed[1])
        dx = tx - fx; dy = ty - fy
        if (ptx,pty) != (tx+dx, ty+dy):
            return False, "invalid pushed_to", []
        if not in_bounds(ptx,pty,rows,cols):
            return False, "oob", []
        if is_opponent_score_cell(ptx,pty,player,rows,cols,score_cols):
            return False, "can't push into opponent score", []
        if board[pty][ptx] is not None:
            return False, "pushed_to not empty", []

        # here three cells change; but user said max two pieces — still safe to snapshot 3
        coords = [(fx,fy),(tx,ty),(ptx,pty)]
        changes = [_make_change_entry(board,x,y) for x,y in coords]
        board[pty][ptx] = board[ty][tx]; board[ty][tx] = piece; board[fy][fx] = None
        return True, "move+push applied", changes

    elif action == "push":
        fr = move.get("from"); to = move.get("to"); pushed = move.get("pushed_to")
        if not fr or not to or not pushed:
            return False, "push needs from,to,pushed_to", []
        fx, fy = int(fr[0]), int(fr[1])
        tx, ty = int(to[0]), int(to[1])
        px, py = int(pushed[0]), int(pushed[1])
        if not (in_bounds(fx,fy,rows,cols) and in_bounds(tx,ty,rows,cols) and in_bounds(px,py,rows,cols)):
            return False, "oob", []
        pushed_player = board[ty][tx].owner if board[ty][tx] else None
        if (is_opponent_score_cell(tx,ty,player,rows,cols,score_cols) or
            is_opponent_score_cell(px,py,pushed_player,rows,cols,score_cols)):
            return False, "push would enter opponent score cell", []
        piece = board[fy][fx]
        if piece is None or piece.owner != player:
            return False, "invalid piece", []
        if board[ty][tx] is None:
            return False, "to must be occupied", []
        if board[py][px] is not None:
            return False, "pushed_to not empty", []
        if piece.side == "river" and board[ty][tx].side == "river":
            return False, "rivers cannot push rivers", []
        info = compute_valid_targets(board, fx, fy, player, rows, cols, score_cols)
        valid_pairs = info['pushes']
        if ((tx,ty), (px,py)) not in valid_pairs:
            return False, "push pair invalid", []

        coords = [(fx,fy),(tx,ty),(px,py)]
        changes = [_make_change_entry(board,x,y) for x,y in coords]
        board[py][px] = board[ty][tx]  # enemy goes to pushed_to
        board[ty][tx] = board[fy][fx]  # mover goes into enemy's cell
        board[fy][fx] = None           # origin cleared

        mover = board[ty][tx]
        if mover.side == "river":
            mover.side = "stone"
            mover.orientation = None

        return True, "push applied", changes

    elif action == "flip":
        fr = move.get("from")
        if not fr:
            return False, "flip needs from", []
        fx,fy = int(fr[0]), int(fr[1])
        if not in_bounds(fx,fy,rows,cols):
            return False, "oob", []
        piece = board[fy][fx]
        if piece is None or piece.owner != player:
            return False, "invalid piece", []

        # flipping changes only this cell (but may modify piece attrs)
        coords = [(fx,fy)]
        changes = [_make_change_entry(board,x,y) for x,y in coords]

        if piece.side == "stone":
            ori = move.get("orientation")
            if ori not in ("horizontal","vertical"):
                return False, "stone->river needs orientation", []
            # check resulting river flow doesn't reach opponent score
            # temporarily commit for flow computation then revert via snapshot later if needed
            piece.side = "river"; piece.orientation = ori
            flow = get_river_flow_destinations(board, fx, fy, fx, fy, player, rows, cols, score_cols)
            # revert actual object now (we already have snapshot)
            piece.side = "stone"; piece.orientation = None
            for (dx,dy) in flow:
                if is_opponent_score_cell(dx,dy,player,rows,cols,score_cols):
                    return False, "flip would allow flow into opponent score", []
            # commit flip
            board[fy][fx].side = "river"; board[fy][fx].orientation = ori
            return True, "flipped to river", changes
        else:
            board[fy][fx].side = "stone"; board[fy][fx].orientation = None
            return True, "flipped to stone", changes

    elif action == "rotate":
        fr = move.get("from")
        if not fr:
            return False, "rotate needs from", []
        fx,fy = int(fr[0]), int(fr[1])
        if not in_bounds(fx,fy,rows,cols):
            return False, "oob", []
        piece = board[fy][fx]
        if piece is None or piece.owner != player:
            return False, "invalid", []
        if piece.side != "river":
            return False, "rotate only on river", []

        coords = [(fx,fy)]
        changes = [_make_change_entry(board,x,y) for x,y in coords]

        # toggle orientation
        old_ori = piece.orientation
        piece.orientation = "horizontal" if piece.orientation=="vertical" else "vertical"
        flow = get_river_flow_destinations(board, fx, fy, fx, fy, player, rows, cols, score_cols)
        for (dx,dy) in flow:
            if is_opponent_score_cell(dx,dy,player,rows,cols,score_cols):
                # revert orientation (mutated object) and return failure; caller can use changes to undo any attribute change
                piece.orientation = old_ori
                return False, "rotation allows flow into opponent score", []
        return True, "rotated", changes

    return False, "unknown action", []

    
class MinMaxTreeNode:
    """
    Node class for Min-Max tree.
    """
    def __init__(self, board: List[List[Any]], player: str = None, is_max_node: bool = True):
        self.board = board
        self.rows = len(board)
        self.cols = len(board[0]) if board else 0
        self.score_cols = score_cols_for(self.cols)
        self.player = player
        self.opponent_player = get_opponent(player) if player else None
        self.is_max_node = is_max_node
        self.children: List[Tuple[Dict[str, Any], 'MinMaxTreeNode']] = []
        self.score: Optional[float] = None
    
    def add_child(self, move: Dict[str, Any], child_node: 'MinMaxTreeNode'):
        self.children.append((move, child_node))
    
    def is_leaf(self) -> bool:
        return len(self.children) == 0
    
    def generate_children(self):
        moves = generate_all_moves(self.board, self.player, self.rows, self.cols, self.score_cols)
        next_player = get_opponent(self.player)
        
        for move in moves:
            success, new_board = simulate_move(self.board, move, self.player, self.rows, self.cols, self.score_cols)
            if success:
                child_node = MinMaxTreeNode(new_board, next_player, not self.is_max_node)
                self.add_child(move, child_node)
        
        return self.children
    

class MinMaxTree:
    """
    Min-Max Tree for decision making.
    """
    from typing import Callable
    def __init__(self, root: MinMaxTreeNode, evaluation_function: Callable[[List[List[Any]], str, int, int, List[int]], float]):
        self.root = root
        self.evaluation_function = evaluation_function
        # keep track of the original root player's perspective for evaluations
        self.root_player = root.player

    def _search(self, node: MinMaxTreeNode, depth: int, maximizing_player: bool,
                rows: int, cols: int, score_cols: List[int],
                alpha: Optional[float] = None, beta: Optional[float] = None,
                beam_width: Optional[int] = None) -> tuple[float, Move]:
        """
        Generic search routine used by minimax, alphabeta and beam variants.

        - If alpha and beta are provided, performs alpha-beta pruning.
        - If beam_width is provided (int), performs a beam selection on the first ply
          by heuristically evaluating immediate child boards and keeping top-k moves.
        """
        # Terminal evaluation at depth 0
        if depth == 0:
            node.score = self.evaluation_function(node.board, self.root_player, rows, cols, score_cols)
            return node.score, None

        moves = generate_all_moves(node.board, node.player, rows, cols, score_cols)
        if not moves:
            node.score = self.evaluation_function(node.board, self.root_player, rows, cols, score_cols)
            return node.score, None

        # If beam search requested, score immediate children and keep top-k moves
        moves_to_consider = moves
        if beam_width is not None and beam_width > 0:
            move_scores: List[Tuple[float, Dict[str, Any]]] = []
            for move in moves:
                succ, msg, changes = validate_and_apply_move_changes(node.board, move, node.player, rows, cols, score_cols)
                if succ:
                    child_node = MinMaxTreeNode(node.board, get_opponent(node.player), not maximizing_player)
                    score_here = self.evaluation_function(child_node.board, self.root_player, rows, cols, score_cols)
                    move_scores.append((score_here, move))
                    reverse_changes(node.board, changes)
            # sort by score and take top beam_width
            move_scores.sort(key=lambda x: x[0], reverse=maximizing_player)
            moves_to_consider = [m for _, m in move_scores[:beam_width]]

        best_move: Optional[Dict[str, Any]] = None
        if maximizing_player:
            best_val = float('-inf')
            for move in moves_to_consider:
                succ, msg, changes = validate_and_apply_move_changes(node.board, move, node.player, rows, cols, score_cols)
                if not succ:
                    continue
                child_node = MinMaxTreeNode(node.board, get_opponent(node.player), False)
                # choose recursion mode depending on whether alpha/beta are used
                if alpha is not None and beta is not None:
                    val, _ = self._search(child_node, depth - 1, False, rows, cols, score_cols, alpha, beta, beam_width)
                else:
                    val, _ = self._search(child_node, depth - 1, False, rows, cols, score_cols, None, None, None)
                # undo
                reverse_changes(node.board, changes)

                if val > best_val or (val == best_val and move_priority(move) > move_priority(best_move)):
                    best_val = val
                    best_move = move

                # update alpha/beta if applicable
                if alpha is not None:
                    alpha = max(alpha, val)
                    if beta is not None and beta <= alpha:
                        break

            node.score = best_val
            return best_val, best_move
        else:
            best_val = float('inf')
            for move in moves_to_consider:
                succ, msg, changes = validate_and_apply_move_changes(node.board, move, node.player, rows, cols, score_cols)
                if not succ:
                    continue
                child_node = MinMaxTreeNode(node.board, get_opponent(node.player), True)
                if alpha is not None and beta is not None:
                    val, _ = self._search(child_node, depth - 1, True, rows, cols, score_cols, alpha, beta, beam_width)
                else:
                    val, _ = self._search(child_node, depth - 1, True, rows, cols, score_cols, None, None, None)
                reverse_changes(node.board, changes)

                if val < best_val or (val == best_val and move_priority(move) > move_priority(best_move)):
                    best_val = val
                    best_move = move

                if beta is not None:
                    beta = min(beta, val)
                    if alpha is not None and beta <= alpha:
                        break

            node.score = best_val
            return best_val, best_move

    
    def minimax(self, node: MinMaxTreeNode, depth: int, maximizing_player: bool, rows: int, cols: int, score_cols: List[int]) -> tuple[float, Move]:
        # Delegate to generic search without alpha-beta and without beam
        return self._search(node, depth, maximizing_player, rows, cols, score_cols, None, None, None)

        
class AlphaBetaTree(MinMaxTree):
    """
    Alpha-Beta Pruning Tree for decision making.
    """
    def alphabeta(self, node: MinMaxTreeNode, depth: int, alpha: float, beta: float, maximizing_player: bool, rows: int, cols: int, score_cols: List[int]) -> tuple[float, Move]:
        # Delegate to generic search with alpha-beta enabled
        return self._search(node, depth, maximizing_player, rows, cols, score_cols, alpha, beta, None)
     
class BeamAlphaBetaTree(AlphaBetaTree):
    """
    Beam Search with Alpha-Beta Pruning Tree for decision making.
    """
    from typing import Callable
    def __init__(self, root: MinMaxTreeNode, evaluation_function: Callable[[List[List[Any]], str, int, int, List[int]], float], beam_width: int = 3):
        super().__init__(root, evaluation_function)
        self.beam_width = beam_width
        
    def beam_alphabeta(self, node: MinMaxTreeNode, depth: int, alpha: float, beta: float, maximizing_player: bool, rows: int, cols: int, score_cols: List[int]) -> tuple[float, Move]:
        if depth == 0:
            node.score = self.evaluation_function(node.board, self.root_player, rows, cols, score_cols)
            return node.score, None

        moves = generate_all_moves(node.board, node.player, rows, cols, score_cols)
        if not moves:
            node.score = self.evaluation_function(node.board, self.root_player, rows, cols, score_cols)
            return node.score, None
        
        # Evaluate and sort moves to keep only the top `beam_width` moves
        move_scores = []
        for move in moves:
            succ, msg, changes = validate_and_apply_move_changes(node.board, move, node.player, rows, cols, score_cols)
            if succ:
                child_node = MinMaxTreeNode(node.board, get_opponent(node.player), not maximizing_player)
                eval_score = self.evaluation_function(child_node.board, self.root_player, rows, cols, score_cols)
                move_scores.append((eval_score, move))
                reverse_changes(node.board, changes)  # revert the board to original state
        
        # Sort moves based on their evaluation scores
        move_scores.sort(key=lambda x: x[0], reverse=maximizing_player)
        top_moves = [move for _, move in move_scores[:min(self.beam_width, len(move_scores))]]
        
        best_move: Optional[Dict[str, Any]] = None
        if maximizing_player:
            max_eval: float = float('-inf')
            for move in top_moves:
                succ, msg, changes = validate_and_apply_move_changes(node.board, move, node.player, rows, cols, score_cols)
                if succ:
                    child_node = MinMaxTreeNode(node.board, get_opponent(node.player), False)
                    eval, _ = self.beam_alphabeta(child_node, depth - 1, alpha, beta, False, rows, cols, score_cols)
                    if eval > max_eval or (eval == max_eval and move_priority(move) > move_priority(best_move)):
                        max_eval = eval
                        best_move = move
                    reverse_changes(node.board, changes)  # revert the board to original state     
                    alpha = max(alpha, eval)
                    if beta <= alpha:
                        break  # Beta cut-off
            node.score = max_eval
            return (max_eval, best_move)
        else:
            min_eval = float('inf')
            for move in top_moves:
                succ, msg, changes = validate_and_apply_move_changes(node.board, move, node.player, rows, cols, score_cols)
                if succ:
                    child_node = MinMaxTreeNode(node.board, get_opponent(node.player), True)
                    eval, _ = self.beam_alphabeta(child_node, depth - 1, alpha, beta, True, rows, cols, score_cols)
                    if eval < min_eval or (eval == min_eval and move_priority(move) > move_priority(best_move)):
                        min_eval = eval
                        best_move = move
                    reverse_changes(node.board, changes)  # revert the board to original state
                    beta = min(beta, eval)
                    if beta <= alpha:
                        break  # Alpha cut-off
            node.score = min_eval
            return (min_eval, best_move)

# ==================== BASE AGENT CLASS ====================

class BaseAgent(ABC):
    """
    Abstract base class for all agents.
    """
    
    def __init__(self, player: str):
        """Initialize agent with player identifier."""
        self.player = player
        self.opponent = get_opponent(player)
    
    @abstractmethod
    def choose(self, board: List[List[Any]], rows: int, cols: int, score_cols: List[int], current_player_time: float, opponent_time: float) -> Optional[Dict[str, Any]]:
        """
        Choose the best move for the current board state.
        
        Args:
            board: 2D list representing the game board
            rows, cols: Board dimensions
            score_cols: List of column indices for scoring areas
        
        Returns:
            Dictionary representing the chosen move, or None if no moves available
        """
        pass

# ==================== STUDENT AGENT IMPLEMENTATION ====================

class StudentAgent(BaseAgent):
    """
    Student Agent Implementation
    
    TODO: Implement your AI agent for the River and Stones game.
    The goal is to get 4 of your stones into the opponent's scoring area.
    
    You have access to these utility functions:
    - generate_all_moves(): Get all legal moves for current player
    - basic_evaluate_board(): Basic position evaluation 
    - simulate_move(): Test moves on board copy
    - count_stones_in_scoring_area(): Count stones in scoring positions
    """
    
    def __init__(self, player: str):
        super().__init__(player)
        self.depth = DEPTH  # Example depth for Min-Max search
    
    def choose(self, board: List[List[Any]], rows: int, cols: int, score_cols: List[int], current_player_time: float, opponent_time: float) -> Optional[Move]:
        """
        Choose the best move for the current board state.
        
        Args:
            board: 2D list representing the game board
            rows, cols: Board dimensions  
            score_cols: Column indices for scoring areas
            
        Returns:
            Dictionary representing your chosen move
        """
        # Generate all possible moves
        possible_moves = generate_all_moves(board, self.player, rows, cols, score_cols)
        
        if not possible_moves:
            return None  # No valid moves available
        
        # Create the root node for Min-Max tree
        # root_node = MinMaxTree(board, self.player, True)
        # minmax_tree = MinMaxTree(root_node, manhattan_evaluate_board)
        # _, best_move = minmax_tree.minimax(root_node, self.depth, True, rows, cols, score_cols)
        
        # Using Alpha-Beta Pruning for better performance
        root_node = MinMaxTreeNode(board, self.player, True)
        alphabeta_tree = AlphaBetaTree(root_node, heuristic_evaluate_board)
        _, best_move = alphabeta_tree.alphabeta(root_node, self.depth, float('-inf'), float('inf'), True, rows, cols, score_cols)
        
        # BeamAlphaBetaTree_instance = BeamAlphaBetaTree(root_node, heuristic_evaluate_board, beam_width=BEAM_WIDTH)
        # _, best_move = BeamAlphaBetaTree_instance.beam_alphabeta(root_node, self.depth, float('-inf'), float('inf'), True, rows, cols, score_cols)
        return best_move 
        

# ==================== TESTING HELPERS ====================

def test_student_agent():
    """
    Basic test to verify the student agent can be created and make moves.
    """
    print("Testing StudentAgent...")
    
    try:
        from gameEngine import default_start_board, DEFAULT_ROWS, DEFAULT_COLS
        
        rows, cols = DEFAULT_ROWS, DEFAULT_COLS
        score_cols = score_cols_for(cols)
        board = default_start_board(rows, cols)
        
        agent = StudentAgent("circle")
        move = agent.choose(board, rows, cols, score_cols,1.0,1.0)
        
        if move:
            print("✓ Agent successfully generated a move")
        else:
            print("✗ Agent returned no move")
    
    except ImportError:
        agent = StudentAgent("circle")
        print("✓ StudentAgent created successfully")

if __name__ == "__main__":
    # Run basic test when file is executed directly
    test_student_agent()