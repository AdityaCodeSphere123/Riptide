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
from collections import deque
import time

W = 50000 #parameter for scoring


# ==================== GAME UTILITIES ====================
# Essential utility functions for game state analysis


def agent_undo_move(board, move: Dict[str, Any], currdirection) -> None:
    action = move.get("action")
    if action == "move":
        fr = move.get("from")
        to = move.get("to")
        pushed_to = move.get("pushed_to", None)
        fx, fy = int(fr[0]), int(fr[1])
        tx, ty = int(to[0]), int(to[1])
        board[fy][fx] = board[ty][tx].copy()
        board[ty][tx] = None
        if pushed_to:
            ptx, pty = int(pushed_to[0]), int(pushed_to[1])
            board[ty][tx] = board[pty][ptx].copy()
            board[pty][ptx] = None
        # Undo move: move piece back
        
    elif action == "push":
        fr = move.get("from")
        to = move.get("to")
        pushed_to = move.get("pushed_to")
        fx, fy = int(fr[0]), int(fr[1])
        tx, ty = int(to[0]), int(to[1])
        px, py = int(pushed_to[0]), int(pushed_to[1])
        # Undo push: move pushed piece back
        board[fy][fx] = board[ty][tx].copy()
        if currdirection:
            board[fy][fx].orientation = currdirection
            board[fy][fx].side = "river"
        board[ty][tx] = board[py][px].copy()
        board[py][px] = None
        # Undo move: move piece back
        
    elif action == "flip":
        fr = move.get("from")
        fx, fy = int(fr[0]), int(fr[1])
        piece = board[fy][fx]
        if piece.side == "river":
            # Undo flip: river -> stone
            piece.side = "stone"
            piece.orientation = None
        else:
            # Undo flip: stone -> river
            piece.side = "river"
            ori = currdirection
            piece.orientation = ori
    elif action == "rotate":
        fr = move.get("from")
        fx, fy = int(fr[0]), int(fr[1])
        piece = board[fy][fx]
        # Undo rotate: revert orientation
        piece.orientation = "horizontal" if piece.orientation == "vertical" else "vertical"
    pass  # Implementing undo would require storing previous states or move details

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

TOP_SCORE_ROW = top_score_row()

def bottom_score_row(rows: int) -> int:
    """Get the row index for Square's scoring area."""
    return rows - 3

BOTTOM_SCORE_ROW = bottom_score_row(13)  # Example for 13 rows; adjust as needed

def is_opponent_score_cell(x: int, y: int, player: str, rows: int, cols: int, score_cols: List[int]) -> bool:
    """Check if a cell is in the opponent's scoring area."""
    if player == "circle":
        return (y == BOTTOM_SCORE_ROW) and (x in score_cols)
    else:
        return (y == TOP_SCORE_ROW) and (x in score_cols)

def is_own_score_cell(x: int, y: int, player: str, rows: int, cols: int, score_cols: List[int]) -> bool:
    """Check if a cell is in the player's own scoring area."""
    if player == "circle":
        return (y == TOP_SCORE_ROW) and (x in score_cols)
    else:
        return (y == BOTTOM_SCORE_ROW) and (x in score_cols)

def get_opponent(player: str) -> str:
    """Get the opponent player identifier."""
    return "square" if player == "circle" else "circle"

# ==================== MOVE GENERATION HELPERS ====================

# def get_valid_moves_for_piece(board, x: int, y: int, player: str, rows: int, cols: int, score_cols: List[int]) -> List[Dict[str, Any]]:
#     """
#     Generate all valid moves for a specific piece.
    
#     Args:
#         board: Current board state
#         x, y: Piece position
#         player: Current player
#         rows, cols: Board dimensions
#         score_cols: Scoring column indices
    
#     Returns:
#         List of valid move dictionaries
#     """
#     moves = []
#     piece = board[y][x]
    
#     if piece is None or piece.owner != player:
#         return moves
    
#     directions = [(1, 0), (-1, 0), (0, 1), (0, -1)]
    
#     if piece.side == "stone":
#         # Stone movement
#         for dx, dy in directions:
#             nx, ny = x + dx, y + dy
#             if not in_bounds(nx, ny, rows, cols):
#                 continue
            
#             if is_opponent_score_cell(nx, ny, player, rows, cols, score_cols):
#                 continue
            
#             if board[ny][nx] is None:
#                 # Simple move
#                 moves.append({"action": "move", "from": [x, y], "to": [nx, ny]})
#             elif board[ny][nx].owner != player:
#                 # Push move
#                 px, py = nx + dx, ny + dy
#                 if (in_bounds(px, py, rows, cols) and 
#                     board[py][px] is None and 
#                     not is_opponent_score_cell(px, py, player, rows, cols, score_cols)):
#                     moves.append({"action": "push", "from": [x, y], "to": [nx, ny], "pushed_to": [px, py]})
        
#         # Stone to river flips
#         for orientation in ["horizontal", "vertical"]:
#             moves.append({"action": "flip", "from": [x, y], "orientation": orientation})
    
#     else:  # River piece
#         # River to stone flip
#         moves.append({"action": "flip", "from": [x, y]})
        
#         # River rotation
#         moves.append({"action": "rotate", "from": [x, y]})
    
#     return moves
# student wala
# def generate_all_moves(board: List[List[Any]], player: str, rows: int, cols: int, score_cols: List[int]) -> List[Dict[str, Any]]:
#     """
#     Generate all legal moves for the current player.
    
#     Args:
#         board: Current board state
#         player: Current player ("circle" or "square")
#         rows, cols: Board dimensions
#         score_cols: Scoring column indices
    
#     Returns:
#         List of all valid move dictionaries
#     """
#     all_moves = []
    
#     for y in range(rows):
#         for x in range(cols):
#             piece = board[y][x]
#             if piece and piece.owner == player:
#                 piece_moves = get_valid_moves_for_piece(board, x, y, player, rows, cols, score_cols)
#                 all_moves.extend(piece_moves)
    
#     return all_moves
# from game engine

def get_river_flow_destinations(board:List[List[Any]],
                                rx:int, ry:int, sx:int, sy:int, player:str,
                                rows:int, cols:int, score_cols:List[int],
                                river_push:bool=False) -> List[Tuple[int,int]]:
    destinations=[]; visited=set(); queue=[(rx,ry)]
    while queue:
        x,y = queue.pop()
        if (x,y) in visited or not in_bounds(x,y,rows,cols): continue
        visited.add((x,y))
        cell = board[y][x]
        if river_push and x==rx and y==ry:
            cell = board[sy][sx]
        if cell is None:
            if is_opponent_score_cell(x,y,player,rows,cols,score_cols):
                # block entering opponent score
                pass
            else:
                destinations.append((x,y))
            continue
        if cell.side != "river":
            continue
        dirs = [(1,0),(-1,0)] if cell.orientation == "horizontal" else [(0,1),(0,-1)]
        for dx,dy in dirs:
            nx, ny = x+dx, y+dy
            while in_bounds(nx,ny,rows,cols):
                if is_opponent_score_cell(nx,ny,player,rows,cols,score_cols):
                    break
                next_cell = board[ny][nx]
                if next_cell is None:
                    destinations.append((nx,ny)); nx += dx; ny += dy; continue
                if nx==sx and ny==sy:
                    nx += dx; ny += dy; continue
                if next_cell.side == "river":
                    queue.append((nx,ny)); break
                break
    out=[]; seen=set()
    for d in destinations:
        if d not in seen:
            seen.add(d); out.append(d)
    return out

def calcflow(board:List[List[Any]],
                                sx:int, sy:int, player:str,
                                rows:int, cols:int, score_cols:List[int]) -> List[Tuple[int,int]]:
    # if board[sy][sx].side == "river": return []
    destinations=[]; visited=[[0 for _ in range(cols)] for _ in range(rows)]
    directions = [(1,0),(-1,0),(0,1),(0,-1)]
    queue = []
    for dx,dy in directions:
        nx, ny = sx+dx, sy+dy
        if in_bounds(nx,ny,rows,cols) and (board[ny][nx] is None or (board[ny][nx] is not None and board[ny][nx].side == "river")):
            queue.append((nx,ny))
    while queue:
        x,y = queue.pop()
        if visited[y][x] or not in_bounds(x,y,rows,cols): continue
        visited[y][x] = 1
        cell = board[y][x]
        # if river_push and x==rx and y==ry:
        #     cell = board[sy][sx]
        if cell is None:
            if is_opponent_score_cell(x,y,player,rows,cols,score_cols):
                # block entering opponent score
                pass
            else:
                visited[y][x] = 1
                destinations.append((x,y))
            continue
        if cell.side != "river":
            continue
        dirs = [(1,0),(-1,0)] if cell.orientation == "horizontal" else [(0,1),(0,-1)]
        for dx,dy in dirs:
            nx, ny = x+dx, y+dy
            while in_bounds(nx,ny,rows,cols):
                if is_opponent_score_cell(nx,ny,player,rows,cols,score_cols):
                    break
                next_cell = board[ny][nx]
                if next_cell is None:
                    if not visited[ny][nx]: destinations.append((nx,ny));visited[ny][nx] = 1
                    nx += dx; ny += dy; continue
                if nx==sx and ny==sy:
                    break
                if next_cell.side == "river":
                    queue.append((nx,ny)); break
                break
    
    return destinations

def generate_all_moves(board:List[List[Any]],
                       player:str, rows:int, cols:int, score_cols:List[int]) -> List[Dict[str,Any]]:
    # This is a convenience implementation; agents have their own generators,
    # but main provides this as well for reference or alternative usage.
    moves=[]
    dirs=[(1,0),(-1,0),(0,1),(0,-1)]
    # print("starting move gen")
    # for rows1 in board:
    #     print([p.to_dict() if p else None for p in rows1])
    for y in range(rows):
        for x in range(cols):
            # for rows1 in board:
            #     print([p.to_dict() if p else None for p in rows1])
            p = board[y][x]
            if not p or p.owner != player: continue
            
            if p.side == "stone":
                # print("stone at", x, y)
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
                            # print("found river at", nx, ny)
                            flow = get_river_flow_destinations(board, nx, ny, x, y, player, rows, cols, score_cols)
                            for d in flow:
                                moves.append({"action":"move","from":[x,y],"to":d})
                        else:
                            # moves to push the stone pieces (can push self and opponent pieces both)
                            px,py = nx+dx, ny+dy
                            if in_bounds(px,py,rows,cols) and board[py][px] is None and not is_opponent_score_cell(px,py,target.owner,rows,cols,score_cols):
                                moves.append({"action":"push","from":[x,y],"to":[nx,ny],"pushed_to":[px,py]})
                # flips
                for ori in ("horizontal","vertical"):
                    # p.side="river"; p.orientation=ori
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
                            # px,py = nx+dx, ny+dy
                            flow = get_river_flow_destinations(board, x, y, nx, ny, target.owner, rows, cols, score_cols)
                            for px, py in flow:
                                if in_bounds(px,py,rows,cols) and board[py][px] is None and not is_opponent_score_cell(px,py,target.owner,rows,cols,score_cols):
                                    moves.append({"action":"push","from":[x,y],"to":[nx,ny],"pushed_to":[px,py]})
                # flip to stone side
                moves.append({"action":"flip","from":[x,y]})
                # rotate
                # new_ori = "vertical" if p.orientation=="horizontal" else "horizontal"
                # p.orientation = new_ori
                moves.append({"action":"rotate","from":[x,y]})
    return moves

def compute_valid_targets(board:List[List[Any]],
                          sx:int, sy:int, player:str,
                          rows:int, cols:int, score_cols:List[int]) -> Dict[str,Any]:
    if not in_bounds(sx,sy,rows,cols):
        return {'moves': set(), 'pushes': []}
    p = board[sy][sx]
    if p is None or p.owner != player:
        return {'moves': set(), 'pushes': []}
    moves=set(); pushes=[]
    dirs=[(1,0),(-1,0),(0,1),(0,-1)]
    for dx,dy in dirs:
        tx,ty = sx+dx, sy+dy
        if not in_bounds(tx,ty,rows,cols): continue
        # block entering opponent score cell
        if is_opponent_score_cell(tx,ty,player,rows,cols,score_cols):
            continue
        target = board[ty][tx]
        if target is None:
            moves.add((tx,ty))
        elif target.side == "river":
            flow = get_river_flow_destinations(board, tx, ty, sx, sy, player, rows, cols, score_cols)
            for d in flow: moves.add(d)
        else:
            # stone occupied
            if p.side == "stone":
                px,py = tx+dx, ty+dy
                if in_bounds(px,py,rows,cols) and board[py][px] is None and not is_opponent_score_cell(px,py,p.owner,rows,cols,score_cols):
                    pushes.append(((tx,ty),(px,py)))
            else:
                pushed_player = target.owner
                flow = get_river_flow_destinations(board, tx, ty, sx, sy, pushed_player, rows, cols, score_cols, river_push=True)
                for d in flow:
                    if not is_opponent_score_cell(d[0],d[1],pushed_player,rows,cols,score_cols):
                        pushes.append(((tx,ty),(d[0],d[1])))
    return {'moves': moves, 'pushes': pushes}



def validate_and_apply_move(board:List[List[Any]],
                            move:Dict[str,Any],
                            player:str,
                            rows:int, cols:int, score_cols:List[int], player1) -> Tuple[bool, Any]:
    if not isinstance(move, dict):
        return False, "move must be dict"
    action = move.get("action")
    if action == "move":
        fr = move.get("from"); to = move.get("to")
        if not fr or not to: return False, "move needs from & to"
        fx,fy = int(fr[0]), int(fr[1]); tx,ty = int(to[0]), int(to[1])
        if not in_bounds(fx,fy,rows,cols) or not in_bounds(tx,ty,rows,cols): return False, "oob"
        if is_opponent_score_cell(tx,ty,player,rows,cols,score_cols): return False, "can't go into opponent score"
        piece = board[fy][fx]
        if piece is None or piece.owner != player: return False, "invalid piece"
        if board[ty][tx] is None:
            initialscore = xyscore(board, fx, fy, player1)+xyscore(board, tx, ty, player1)
            board[ty][tx]=piece.copy(); board[fy][fx]=None
            finalscore = xyscore(board, fx, fy, player1)+xyscore(board, tx, ty, player1)
            return True, finalscore-initialscore
        pushed = move.get("pushed_to")
        if not pushed: return False, "destination occupied; pushed_to required"
        ptx,pty = int(pushed[0]), int(pushed[1])
        dx = tx - fx; dy = ty - fy
        if (ptx,pty) != (tx+dx, ty+dy): return False, "invalid pushed_to"
        if not in_bounds(ptx,pty,rows,cols): return False, "oob"
        if is_opponent_score_cell(ptx,pty,player,rows,cols,score_cols): return False, "can't push into opponent score"
        if board[pty][ptx] is not None: return False, "pushed_to not empty"
        initialscore = xyscore(board, fx, fy, player1)+xyscore(board, tx, ty, player1)+xyscore(board, ptx, pty, player1)
        board[pty][ptx] = board[ty][tx].copy(); board[ty][tx] = piece.copy(); board[fy][fx] = None
        finalscore = xyscore(board, fx, fy, player1)+xyscore(board, tx, ty, player1)+xyscore(board, ptx, pty, player1)
        return True, finalscore-initialscore

    elif action == "push":
        fr = move.get("from"); to = move.get("to"); pushed = move.get("pushed_to")
        if not fr or not to or not pushed:
            return False, "push needs from,to,pushed_to"

        fx, fy = int(fr[0]), int(fr[1])
        tx, ty = int(to[0]), int(to[1])
        px, py = int(pushed[0]), int(pushed[1])

        if not (in_bounds(fx,fy,rows,cols) and in_bounds(tx,ty,rows,cols) and in_bounds(px,py,rows,cols)):
            return False, "oob"
        pushed_player = board[ty][tx].owner if board[ty][tx] else None
        if (is_opponent_score_cell(tx,ty,player,rows,cols,score_cols) or
            is_opponent_score_cell(px,py,pushed_player,rows,cols,score_cols)):
            return False, "push would enter opponent score cell"

        piece = board[fy][fx]
        if piece is None or piece.owner != player:
            return False, "invalid piece"

        if board[ty][tx] is None:
            return False, "to must be occupied"
        if board[py][px] is not None:
            return False, "pushed_to not empty"

        if piece.side == "river" and board[ty][tx].side == "river":
            return False, "rivers cannot push rivers"

        info = compute_valid_targets(board, fx, fy, player, rows, cols, score_cols)
        valid_pairs = info['pushes']
        if ((tx,ty), (px,py)) not in valid_pairs:
            # print(valid_pairs)
            # print("to",board[ty][tx].to_dict() if board[ty][tx] else None)
            # print("from",board[fy][fx].to_dict() if board[fy][fx] else None)
            # print("pushed",board[py][px].to_dict() if board[py][px] else None)
            return False, "push pair invalid"
        initialscore = xyscore(board, fx, fy, player1)+xyscore(board, tx, ty, player1)+xyscore(board, px, py, player1)
        board[py][px] = board[ty][tx].copy()  # enemy goes to pushed_to
        board[ty][tx] = board[fy][fx].copy()  # mover goes into enemy's cell
        board[fy][fx] = None           # origin cleared
        finalscore = xyscore(board, fx, fy, player1)+xyscore(board, tx, ty, player1)+xyscore(board, px, py, player1)
        mover = board[ty][tx]
        if mover.side == "river":
            mover.side = "stone"
            mover.orientation = None

        return True, finalscore-initialscore
    
        

        # if (tx,ty),(px,py) not in valid_pairs and not any(of==(tx,ty) and pf==(px,py) for of,pf in valid_pairs):
        #     return False, "push pair invalid"
        board[py][px] = board[ty][tx]; board[ty][tx] = board[fy][fx]; board[fy][fx] = None
        return True, "push applied"

    elif action == "flip":
        fr = move.get("from")
        # print("trying to flip,", fr)
        if not fr: return False, "flip needs from"
        fx,fy = int(fr[0]), int(fr[1])
        if not in_bounds(fx,fy,rows,cols): return False, "oob"
        piece = board[fy][fx]
        # print("gfound piece", piece)
        if piece is None or piece.owner != player: return False, "invalid piece"
        if piece.side == "stone":
            ori = move.get("orientation")
            if ori not in ("horizontal","vertical"): return False, "stone->river needs orientation"
            # check resulting river flow doesn't reach opponent score
            initialscore = xyscore(board, fx, fy, player1)
            piece.side="river"; piece.orientation=ori
            finalscore = xyscore(board, fx, fy, player)
            # flow = get_river_flow_destinations(board, fx, fy, fx, fy, player, rows, cols, score_cols)
            # revert for now; we will finalize only if safe
            # piece.side="stone"; piece.orientation=None
            # print(flow)
            # for (dx,dy) in flow:
            #     if is_opponent_score_cell(dx,dy,player,rows,cols,score_cols):
            #         return False, "flip would allow flow into opponent score"
            # commit flip
            # piece.side="river"; piece.orientation=ori

            return True, finalscore-initialscore
        else:
            initialscore = xyscore(board, fx, fy, player1)
            piece.side="stone"; piece.orientation=None
            finalscore = xyscore(board, fx, fy, player1)
            return True, finalscore-initialscore

    elif action == "rotate":
        fr = move.get("from")
        if not fr: return False, "rotate needs from"
        fx,fy = int(fr[0]), int(fr[1])
        if not in_bounds(fx,fy,rows,cols): return False, "oob"
        piece = board[fy][fx]
        if piece is None or piece.owner != player: return False, "invalid"
        if piece.side != "river": return False, "rotate only on river"
        piece.orientation = "horizontal" if piece.orientation=="vertical" else "vertical"
        # flow = get_river_flow_destinations(board, fx, fy, fx, fy, player, rows, cols, score_cols)
        # for (dx,dy) in flow:
        #     if is_opponent_score_cell(dx,dy,player,rows,cols,score_cols):
        #         piece.orientation = "horizontal" if piece.orientation=="vertical" else "vertical"
        #         return False, "rotation allows flow into opponent score"
        return True, 0

    return False, "unknown action"


# ==================== BOARD EVALUATION ====================

def count_stones_in_scoring_area(board: List[List[Any]], player: str, rows: int, cols: int, score_cols: List[int]) -> int:
    """Count how many stones a player has in their scoring area."""
    count = 0
    
    if player == "circle":
        score_row = TOP_SCORE_ROW
    else:
        score_row = BOTTOM_SCORE_ROW
    
    for x in score_cols:
        if in_bounds(x, score_row, rows, cols):
            piece = board[score_row][x]
            if piece and piece.owner == player and piece.side == "stone":
                count += 1
    
    return count

totaleval =0.0



def xyscore (board, x, y, player):
    if board[y][x] is None: return 0
    piece = board[y][x]
    if TOP_SCORE_ROW ==y or BOTTOM_SCORE_ROW ==y:
        if x in range(4,8):
            return 5*W if piece.owner == player else -5*W

    if player=='circle' :
        if piece.owner == 'circle' and abs(TOP_SCORE_ROW -y) <= 1 and x in range(3,9):
            return W
        if piece.owner == 'square'and abs(BOTTOM_SCORE_ROW -y) <= 1 and x in range(3,9):
            return -W
    else:
        if piece.owner == 'circle' and abs(TOP_SCORE_ROW -y) <= 1 and x in range(3,9):
            return -W
        if piece.owner == 'square' and abs(BOTTOM_SCORE_ROW -y) <= 1 and x in range(3,9):
            return W
    score = 0
        
    if piece:
        temp = 0
        if piece.owner == 'circle':
            mand = abs(TOP_SCORE_ROW - y)
            if x < 4:
                mand += (4 - x)
            elif x > 7:
                mand += (x - 7)
            if mand>=1: temp = max(0,10-mand)
        else:
            mand = abs(BOTTOM_SCORE_ROW - y)
            if x < 4:
                mand += (4 - x)
            elif x > 7:
                mand += (x - 7)
            if mand>=1: temp = max(0,10-mand)
        if piece.owner == player:
            score += temp
        else:
            score -= temp
    return score


def advanced_evaluate_board(board: List[List[Any]], player: str, rows: int, cols: int, score_cols: List[int], usebfs = False) -> float:
    global totaleval
    starttime = time.time()
    score = 0.0
    if usebfs:
        score+=bfs_evaluate_board(board, player, rows, cols, score_cols)-bfs_evaluate_board(board, get_opponent(player), rows, cols, score_cols)
    
    opponent = get_opponent(player)
    my_stones = count_stones_in_scoring_area(board, player, rows, cols, score_cols)
    opp_stones = count_stones_in_scoring_area(board, opponent, rows, cols, score_cols)
    if my_stones >= 4:
        return float('inf')
    if opp_stones >= 4:
        return float('-inf')
    diff = my_stones - opp_stones
    score += 10*W * (my_stones - opp_stones)
    if my_stones == 4: 
        return float('inf')
    if opp_stones == 4: 
        return float('-inf')
    for y in range(rows):
        for x in range(cols):
            score += xyscore(board, x, y, player)
            
    totaleval += time.time()-starttime
    # print("eval time", time.time()-starttime, "total eval time", totaleval)
    return score

bfstime = 0.0
def bfs_evaluate_board(board: List[List[Any]], player: str, rows: int, cols: int, score_cols: List[int]) -> float:
    global bfstime
    bfstime1 = time.time()
    # adjacency = [[[] for _ in range(cols)] for _ in range(rows)]
    score = 0.0
    for y in range(rows):
        for x in range(cols):
            # time1 = time.time()
            if board[y][x] is None: continue
            if board[y][x].owner != player: continue
            flow = calcflow(board, x, y, player, rows, cols, score_cols)
            minimum_distance = float('inf')
            if player == "circle":
                minimum_distance = abs(y - TOP_SCORE_ROW) + min(abs(x - sc) for sc in score_cols)
            else:
                minimum_distance = abs(y - BOTTOM_SCORE_ROW) + min(abs(x - sc) for sc in score_cols)

            for el in flow:
                elx, ely = el
                distance = 1+abs(ely - (TOP_SCORE_ROW if player == "circle" else BOTTOM_SCORE_ROW)) + min(abs(elx - sc) for sc in score_cols)
                if distance < minimum_distance:
                    minimum_distance = distance
            c = minimum_distance
            if c == 0:
                score+=10*W
            elif c == 1:
                score+=2*W
            elif c == 2:
                score+=0.1*W
            # else:
            #     score += max(0, 10 - c)
                # adjacency[el[1]][el[0]].append((x, y))
            # print("calcflow time", time.time()-time1)
            # piece = board[y][x]
            # if piece and piece.owner == player:
            #     flow = get_river_flow_destinations(board, x, y, x, y, player, rows, cols, score_cols)
    # print("graph making time", time.time()-bfstime1)
    # queue = deque()
    # distances = [[float('inf')] * cols for _ in range(rows)]
    # for sc in score_cols:
    #     if player == "circle":
    #         sr = TOP_SCORE_ROW
    #     else:
    #         sr = BOTTOM_SCORE_ROW
    #     queue.append((sc, sr, 0))  # (x, y, distance)
    #     distances[sr][sc] = 0


    # visited = [[0 for _ in range(cols)] for _ in range(rows)]
    
    # while queue:
    #     x, y, dist = queue.popleft()
    #     if dist > 5: continue
    #     if visited[y][x]: continue
    #     visited[y][x] = 1
    #     for nx, ny in adjacency[y][x]:
    #         if not visited[ny][nx]:
    #             distances[ny][nx] = dist + 1
    #             queue.append((nx, ny, dist + 1))
    # score = 0.0
    # for y in range(rows):
    #     for x in range(cols):
    #         c = distances[y][x]
    #         piece = board[y][x]
    #         if piece and piece.owner == player:
    #             if c == 0:
    #                 score+=10*W
    #             elif c == 1:
    #                 score+=5*W
    #             elif c == 2:
    #                 score+=W
    #             else:
    #                 score += max(0, 10 - c)
    bfstime += time.time()-bfstime1
    # print("bfs time", time.time()-bfstime1)
    # print("total bfs time", bfstime)
    return score        
    
# def simulate_move(board: List[List[Any]], move: Dict[str, Any], player: str, rows: int, cols: int, score_cols: List[int]) -> Tuple[bool, Any]:
#     """
#     Simulate a move on a copy of the board.
    
#     Args:
#         board: Current board state
#         move: Move to simulate
#         player: Player making the move
#         rows, cols: Board dimensions
#         score_cols: Scoring column indices
    
#     Returns:
#         (success: bool, new_board_state or error_message)
#     """
#     # Import the game engine's move validation function
#     try:
#         from gameEngine import validate_and_apply_move
#         board_copy = copy.deepcopy(board)
#         success, message = validate_and_apply_move(board_copy, move, player, rows, cols, score_cols)
#         return success, board_copy if success else message
#     except ImportError:
#         # Fallback to basic simulation if game engine not available
#         return True, copy.deepcopy(board)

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
        # TODO: Add any initialization you need
        self.nomoves = 0
        # self.alreadycalculated = {}
        self.zobrist_table = {}
        self.transposition = {}
        self.nettime =0
        for y in range(13):
            for x in range(12):
                for side in ("stone", "river"):
                    for owner in ("circle", "square"):
                        for orientation in ("horizontal", "vertical", None):
                            self.zobrist_table[(x, y, side, owner, orientation)] = random.getrandbits(64)

    def zobrist_hash(self, board, rows, cols):
        h = 0
        for y in range(rows):
            for x in range(cols):
                piece = board[y][x]
                if piece:
                    h ^= self.zobrist_table[(x, y, piece.side, piece.owner, piece.orientation)]
        return h
    def minimax(self, board, rows, cols, score_cols, ismax, alpha=float('-inf'), beta=float('inf'), depth=4, timet = 60, mintime = 0.0003, choosebfs = False):
        # from gameEngine import validate_and_apply_move
        starttime = time.time()
        chooserand = False
        maxeval = float('-inf')
        mineval = float('inf')
        bestmove = None
        dontchoose = None
        zobrist = self.zobrist_hash(board, rows, cols)
        key = (zobrist, ismax, depth)
        if key in self.transposition:
            if self.nomoves<400 :
                if random.uniform(0, 1) > 0.1: return self.transposition[key]
                elif self.transposition[key][1] > 0 : 
                    dontchoose = self.transposition[key][0]
                    chooserand = True
        currplayer = self.player if ismax else self.opponent
        if depth == 0:
            x = advanced_evaluate_board(board, self.player, rows, cols, score_cols)
            self.transposition[key] = (None, x)
            return None, x
        moves = generate_all_moves(board, currplayer, rows, cols, score_cols)
        # if depth == 2: print("depth 2 moves", moves)
        # if depth == 4:
        #     print("depth 4 moves", moves)
        if choosebfs:
            maxeval = float('-inf')
            for m in moves:
                tempscore1 = advanced_evaluate_board(board, self.player, rows, cols, score_cols, True)
                if tempscore1 > maxeval:
                    maxeval = tempscore1
                    bestmove = m
            return bestmove, maxeval
        if depth !=1:
            evals = []

            for m in moves:
                pusher = m.get("pushed_to", None)
                currdirection = None
                fromer = m.get("from")
                fx, fy = int(fromer[0]), int(fromer[1])
                if pusher or m.get("action") == "flip":
                    if board[fy][fx].side != "stone":
                        currdirection = board[fy][fx].orientation
                success, tempscore = validate_and_apply_move(board, m, currplayer, rows, cols, score_cols, self.player)
                # tempscore = advanced_evaluate_board(board, self.player, rows, cols, score_cols, True)
                if success:
                    # temp1 = advanced_evaluate_board(board, currplayer, rows, cols, score_cols)
                    evals.append((tempscore, m))
                    agent_undo_move(board, m, currdirection)
            if ismax:
                evals = sorted(evals, key=lambda x: x[0], reverse=True)
                moves = [x[1] for x in evals]
            else:
                evals = sorted(evals, key=lambda x: x[0])
                moves = [x[1] for x in evals]
        # if depth == 4:
        #     print("sorted depth 4 moves", moves)
        l = len(moves)
        for m in moves:
            if m == dontchoose and chooserand:
                continue
            # if depth == 4: print("trying move", m)
            # original_board = copy.deepcopy(board)
            pusher = m.get("pushed_to", None)
            currdirection = None
            fromer = m.get("from")
            fx, fy = int(fromer[0]), int(fromer[1])
            if pusher or m.get("action") == "flip":
                if board[fy][fx].side != "stone":
                    currdirection = board[fy][fx].orientation
            success, message = validate_and_apply_move(board, m, currplayer, rows, cols, score_cols, self.player)
            counted = count_stones_in_scoring_area(board, currplayer, rows, cols, score_cols)
            if counted == 4:
                agent_undo_move(board, m, currdirection)
                if ismax:
                    self.transposition[key] = (m, float('inf'))
                    return m, float('inf')
                else:
                    self.transposition[key] = (m, float('-inf'))
                    return m, float('-inf')
            # print("move success", success, message)
            if not success:
                continue
            _, temp = self.minimax(board, rows, cols, score_cols, not ismax, alpha, beta, depth-1, timet) 
          
            # if depth>1: print("depth", depth, "move", m, "got eval", temp, "best max" if ismax else "best min", maxeval if ismax else mineval, "time taken", time.time()-starttime, "time left", timet-(time.time()-starttime))
            # if depth == 4:
            #     print(m)
            #     print("for this m got value ", temp, "\n")
            agent_undo_move(board, m, currdirection)
            # for x in range(rows):
            #     for y in range(cols):
            #         if board[x][y] != original_board[x][y]:
            #             if board[x][y] is None or original_board[x][y] is None:
            #                 print("mismatch at", x, y)
            #                 print("original:", original_board[x][y])
            #                 print("current:", board[x][y])
            #                 print("move was", m)
            #                 continue
            #             if board[x][y].to_dict() != original_board[x][y].to_dict():
            #                 if board[x][y].side == "stone" and original_board[x][y].side == "stone":
            #                     continue
            #                 print("mismatch at", x, y)
            #                 print("original:", original_board[x][y].to_dict())
            #                 print("current:", board[x][y].to_dict())
            #                 print("move was", m)
            # board = original_board
            if ismax and temp > maxeval:
                maxeval = temp
                bestmove = m
                if depth == 3: print("new best move at depth 4", bestmove, "with eval", maxeval)
            # elif chooserand and ismax and maxeval-0.0001*maxeval<=temp <= maxeval and random.uniform(0,1) > 0.5:
            #     bestmove = m

            elif not ismax and temp < mineval:
                mineval = temp
                bestmove = m 
            # elif chooserand and not ismax and temp ==mineval and random.uniform(0,1) > 0.5:
            #     bestmove = m
            
            alpha = max(alpha, maxeval)
            beta = min(beta, mineval)
            if beta <= alpha or time.time()-starttime > timet:
                # if depth == 4:
                #     print("pruning")
                #     print(alpha, beta)
                if beta == float('inf'): continue
                break
            
        # print(bestmove) 
        if maxeval <0 and ismax:
            if chooserand:
                bestmove = dontchoose
                maxeval = self.transposition[key][1]
        self.transposition[key] = (bestmove, maxeval if ismax else mineval)
        return bestmove, maxeval if ismax else mineval
            
    
    def choose(self, board: List[List[Any]], rows: int, cols: int, score_cols: List[int], current_player_time: float, opponent_time: float) -> Optional[Dict[str, Any]]:
        """
        Choose the best move for the current board state.
        
        Args:
            board: 2D list representing the game board
            rows, cols: Board dimensions  
            score_cols: Column indices for scoring areas
            
        Returns:
            Dictionary representing your chosen move
        """
        if self.nomoves == 0:
            self.nettime = current_player_time
        starttime = time.time()
        print("Choosing move for", self.player, "move number", self.nomoves)
        # for row in board:
        #     print([p.to_dict() if p else None for p in row])
        # print("Current player time:", current_player_time, "Opponent time:", opponent_time)
        # TODO: Replace random selection with your AI algorithm
        depth = 4
        if self.nomoves < 10:
            depth = 4
        elif self.nettime < 50:
            depth = 4
        else :
            depth = 3
        # elif self.nettime < 50:
        #     depth = 2
        # else:
        #     depth = 1
        bestmove = self.minimax(board, rows, cols, score_cols, True, depth = depth, timet = self.nettime / 4)[0]
        # self.alreadycalculated[board] = bestmove
        print(bestmove)
        # for row in board:
        #     print([p.to_dict() if p else None for p in row])
        self.nomoves += 1
        self.nettime += time.time()-starttime
        print("Time taken for this move:", time.time()-starttime, "Total net time:", self.nettime)
        return bestmove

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