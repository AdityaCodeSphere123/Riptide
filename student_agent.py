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
from collections import deque
from abc import ABC, abstractmethod
import time

time_rem = 60


# from gameEngine import get_river_flow_destinations, generate_all_moves

class Piece:
    def __init__(self, owner:str, side:str="stone", orientation:Optional[str]=None):
        self.owner = owner
        self.side = side
        self.orientation = orientation if orientation else "horizontal"
    def copy(self): return Piece(self.owner, self.side, self.orientation)
    def to_dict(self): return {"owner":self.owner,"side":self.side,"orientation":self.orientation}
    @staticmethod
    def from_dict(d:Optional[Dict[str,Any]]):
        if d is None: return None
        return Piece(d["owner"], d.get("side","stone"), d.get("orientation","horizontal"))

def get_river_flow_destinations(board:List[List[Optional[Piece]]],
                                rx:int, ry:int, sx:int, sy:int, player:str,
                                rows:int, cols:int, score_cols:List[int],
                                river_push:bool=False) -> List[Tuple[int,int]]:
    destinations=[]; visited=set(); queue=deque([(rx,ry)])
    while queue:
        x,y = queue.popleft()
        if (x,y) in visited or not in_bounds(x,y,rows,cols): continue
        visited.add((x,y))
        cell = board[y][x]
        if river_push and x==rx and y==ry:
            cell = board[sy][sx]

        # what is this??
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

def generate_all_moves(board:List[List[Optional[Piece]]],
                       player:str, rows:int, cols:int, score_cols:List[int]) -> List[Dict[str,Any]]:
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
                # flips
                for ori in ("horizontal","vertical"):
                    # p.side="river"; p.orientation=ori   MISTAKE IN HELPER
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
                            px, py = nx + dx, ny + dy
                            flow = get_river_flow_destinations(board, nx, ny, x, y, player, rows, cols, score_cols, river_push=True)
                            for d in flow:
                                moves.append({"action":"push","from":[x,y],"to":[nx,ny],"pushed_to":d})
                            # if in_bounds(px, py, rows, cols) and board[py][px] is None and not is_opponent_score_cell(px, py, target.owner, rows, cols, score_cols):
                            #     moves.append({"action":"push","from":[x,y],"to":[nx,ny],"pushed_to":[px,py]})

                            
                # flip to stone side
                moves.append({"action":"flip","from":[x,y]})
                # rotate
                new_ori = "vertical" if p.orientation=="horizontal" else "horizontal"
                # p.orientation = new_ori   MISTAKE IN HELPER
                moves.append({"action":"rotate","from":[x,y]})
    return moves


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

# ==================== MOVE GENERATION HELPERS ====================

def get_valid_moves_for_piece(board, x: int, y: int, player: str, rows: int, cols: int, score_cols: List[int]) -> List[Dict[str, Any]]:
    """
    Generate all valid moves for a specific piece.
    
    Args:
        board: Current board state
        x, y: Piece position
        player: Current player
        rows, cols: Board dimensions
        score_cols: Scoring column indices
    
    Returns:
        List of valid move dictionaries
    """
    moves = []
    piece = board[y][x]
    
    if piece is None or piece.owner != player:
        return moves
    
    directions = [(1, 0), (-1, 0), (0, 1), (0, -1)]
    
    if piece.side == "stone":
        # Stone movement
        for dx, dy in directions:
            nx, ny = x + dx, y + dy
            if not in_bounds(nx, ny, rows, cols):
                continue
            
            if is_opponent_score_cell(nx, ny, player, rows, cols, score_cols):
                continue
            
            if board[ny][nx] is None:
                # Simple move
                moves.append({"action": "move", "from": [x, y], "to": [nx, ny]})
            elif board[ny][nx].owner != player:
                # Push move
                px, py = nx + dx, ny + dy
                if (in_bounds(px, py, rows, cols) and 
                    board[py][px] is None and 
                    not is_opponent_score_cell(px, py, player, rows, cols, score_cols)):
                    moves.append({"action": "push", "from": [x, y], "to": [nx, ny], "pushed_to": [px, py]})
        
        # Stone to river flips
        for orientation in ["horizontal", "vertical"]:
            moves.append({"action": "flip", "from": [x, y], "orientation": orientation})
    
    else:  # River piece
        # River to stone flip
        moves.append({"action": "flip", "from": [x, y]})
        
        # River rotation
        moves.append({"action": "rotate", "from": [x, y]})
    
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
                count += 1
                if piece.side == "stone":
                    count += 4
    
    return count

def real_count(board: List[List[Any]], player: str, rows: int, cols: int, score_cols: List[int]) -> int:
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
                count += 1
    
    return count

def stone_count(board: List[List[Any]], player: str, rows: int, cols: int, score_cols: List[int]) -> int:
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
    
    return count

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
    
def manhattan_distance(board,x1: int, y1: int, player: str, rows:int, cols: int) -> int:
    """Calculate Manhattan distance to scoring area."""
    if player == "circle":
        y2 = top_score_row()
    else:
        y2 = bottom_score_row(rows)

    start = max(0, (cols - 4) // 2)
    end = start + 4

    first = start
    last = end
    for i in range(start,end+1):
        if board[y2][i] is None:
            first = i
            break
    for i in range(end-1,start-1,-1):   
        if board[y2][i] is None:
            last = i
            break
    if x1 < first:
        x2 = first
    elif x1 > last - 1:
        x2 = last - 1
    else:
        x2 = x1
    
    return abs(x1 - x2) + abs(y1 - y2)

def curr_manhattan(board: List[List[Any]], player: str, rows: int, cols: int, score_cols: List[int]) -> Tuple[int, int]:
    """
        For each stone, find the distance to the opponent's scoring area.
        Return the sum of top 4 closest distances.
    """
    distance_p = 0
    distance_o = 0
    for y in range(rows):
        for x in range(cols):
            p = board[y][x]
            if not p: continue

            if p.owner == player:
                distance_p += (pow(manhattan_distance(board,x, y, player, rows, cols), 0.5))
            else:
                o = get_opponent(player)
                distance_o += (pow(manhattan_distance(board,x, y, o, rows, cols), 0.5))
    return distance_p, distance_o

def next_move_closest(board: List[List[Any]], player: str, rows: int, cols: int, score_cols: List[int]) -> int:
    """
        For each stone, find the closest it can get to the opponent's scoring area after one move.
    """
    dirs = [(1, 0), (-1, 0), (0, 1), (0, -1)]
    distances = {}
    for y in range(rows):
        for x in range(cols):
            dist = manhattan_distance(board,x, y, player, rows, cols)
            p = board[y][x]
            if not p or p.owner != player: continue
            if p.side == "stone":
                for dx,dy in dirs:
                    nx,ny = x+dx,y+dy
                    if not in_bounds(nx,ny,rows,cols): continue
                    if is_opponent_score_cell(nx,ny,player,rows,cols,score_cols):
                        dist = 0
                        break
                    if board[ny][nx] is None:
                        dist = min(dist, manhattan_distance(board,nx,ny,player,rows,cols))
                    else:
                        target = board[ny][nx]
                        if target.side == "river":
                            flow = get_river_flow_destinations(board, nx, ny, x, y, player, rows, cols, score_cols)
                            for d in flow:
                                dist = min(dist, manhattan_distance(board,d[0],d[1],player,rows,cols))
                        else:
                            px,py = nx+dx, ny+dy
                            if in_bounds(px,py,rows,cols) and board[py][px] is None and not is_opponent_score_cell(px,py,target.owner,rows,cols,score_cols):
                                dist = min(dist, manhattan_distance(board,nx,ny,player,rows,cols))
                                if target.owner == player:
                                    distances[(nx,ny)] = min(distances.get((nx,ny),manhattan_distance(board,nx,ny,player,rows,cols)), manhattan_distance(board,px,py,player,rows,cols))
            else:
                for dx,dy in dirs:
                    nx,ny = x+dx,y+dy
                    if not in_bounds(nx,ny,rows,cols): continue
                    if is_opponent_score_cell(nx,ny,player,rows,cols,score_cols): 
                        dist = 0
                        break
                    if board[ny][nx] is None:
                        dist = min(dist, manhattan_distance(board,nx,ny,player,rows,cols))
                    else:
                        target = board[ny][nx]
                        if target.side == "river":
                            flow = get_river_flow_destinations(board, nx, ny, x, y, player, rows, cols, score_cols)
                            for d in flow:
                                dist = min(dist, manhattan_distance(board,d[0],d[1],player,rows,cols))
                        else:
                            px,py = nx+dx, ny+dy
                            if in_bounds(px,py,rows,cols) and board[py][px] is None and not is_opponent_score_cell(px,py,target.owner,rows,cols,score_cols):
                                dist = min(dist, manhattan_distance(board,px,py,player,rows,cols))
                            # TODO: where the stone that got pushed goes?

            distances[(x,y)] = dist

    distances = sorted(distances.items(), key=lambda item: item[1])
    return [dist[1] for dist in distances]

def min_moves_to_scoring_area(board, player, rows, cols, score_cols,max_depth):
    dirs = [(1, 0), (-1, 0), (0, 1), (0, -1)]
    ans=0
    ans_list = []
    # x-- cols, y--rows
    for y in range(rows):
        for x in range(cols):
            p=board[y][x]
            if(p==None or (p.owner!=player)):continue 
            l=0 
            q=[(x,y)]
            ans+=rows+cols

            depth={}
            depth[(x,y)]=0
            while l<len(q):
                nx,ny=q[l]
                l+=1
                if(depth[(nx,ny)]>max_depth):
                    break
                if(is_own_score_cell(nx,ny,player,rows,cols,score_cols)):
                    
                    ans+=depth[(nx,ny)]
                    if(depth[(nx,ny)]==1):
                        ans-=200
                    ans-=rows+cols
                    ans_list.append(depth[(nx,ny)])
                    break 
                for dx,dy in dirs:
                    if(in_bounds(nx+dx,ny+dy,rows,cols)):
                        if((nx+dx,ny+dy) not in depth):
                            depth[(nx+dx,ny+dy)]=depth[(nx,ny)]+1
                            if(board[ny+dy][nx+dx]==None or board[ny+dy][nx+dx].side=="river" ):
                                q.append((nx+dx,ny+dy))
                if(board[ny][nx] and board[ny][nx].side=="river"):
                    if(board[ny][nx].orientation=="horizontal"):
                        x1=nx-1 
                        while(x1>=0):
                            if((x1,ny) in depth):
                                x1-=1
                                continue
                            if(board[ny][x1]==None or board[ny][x1].side=="river"):
                                depth[(x1,ny)]=depth[(nx,ny)]+1
                                q.append((x1,ny))
                            else:
                                break
                            x1-=1
                        x1=nx+1
                        while(x1<cols):
                            if((x1,ny) in depth):
                                x1+=1
                                continue
                            if(board[ny][x1]==None or board[ny][x1].side=="river"):
                                depth[(x1,ny)]=depth[(nx,ny)]+1
                                q.append((x1,ny))
                            else:break 
                            x1+=1
                    else:
                        y1=ny-1 
                        while(y1>=0):
                            if((nx,y1) in depth):
                                y1-=1
                                continue
                            if(board[y1][nx]==None or board[y1][nx].side=="river"):
                                depth[(nx,y1)]=depth[(nx,ny)]+1
                                q.append((nx,y1))
                            else:break 
                            y1-=1
                        y1=ny+1
                        while(y1<rows):
                            if(((nx,y1)) in depth):
                                y1+=1
                                continue
                            if(board[y1][nx]==None or board[y1][nx].side=="river"):
                                depth[(nx,y1)]=depth[(nx,ny)]+1
                                q.append((nx,y1))
                            else:
                                break 
                            y1+=1              
    ans_list.sort()
    return ans_list


def get_row_seven(board, player, rows, cols, score_cols):
    count = 0
    if player == "circle":
        score_row = top_score_row()
    else:
        score_row = bottom_score_row(rows)
    
    for x in range(cols):
        if (x in score_cols): continue
        if in_bounds(x, score_row, rows, cols):
            piece = board[score_row][x]
            if piece and piece.owner == player:
                count += 1
                
    return count

def num_rivers(board, player, rows, cols):
    count = 0
    for y in range(rows):
        for x in range(cols):
            p = board[y][x]
            if not p: continue
            if p.owner == player and p.side == "river":
                count += 1
    return count


def defence_frontier(board, player, rows, cols, score_cols):
    # Calculate defensive positioning around player's own scoring area
    defense_score = 0
    
    # Determine scoring row for the player
    if player == "square":
        score_row = top_score_row()
    else:
        score_row = bottom_score_row(rows)
    
    cnt = 0

    # Check positions adjacent to scoring cells
    for x in score_cols:
        # Check positions immediately adjacent to scoring cells
        for dx, dy in [(0, -1), (0, 1), (-1, 0), (1, 0)]:
            nx, ny = x+dx, score_row + dy
            
            # Only consider cells around the scoring area that are in bounds
            if not in_bounds(nx, ny, rows, cols):
                continue
            
            # Give bonus for having own pieces protecting the scoring area
            piece = board[ny][nx]
            if piece and piece.owner == player and piece.side == "stone":
                if (cnt>=8):
                    defense_score -= 10
                defense_score -= 3
                cnt+=1
            

            elif piece and piece.owner == player and piece.side == "river":
                if (cnt>=8):
                    defense_score -= 10
                if piece.orientation == "vertical" and ny == score_row:
                    defense_score += 2
                    cnt+=1
                elif piece.orientation == "horizontal" and ny != score_row:
                    defense_score += 2
                    cnt+=1
                else:
                    defense_score -= 3
            
            # Penalize opponent pieces near our scoring area
            elif piece and piece.owner != player:
                defense_score -= 2
    
    # Check two squares away for strategic positioning
    # for x in score_cols:
    #     for dx, dy in [(0, -2), (0, 2), (-2, 0), (2, 0), (-1, -1), (-1, 1), (1, -1), (1, 1)]:
    #         nx, ny = x + dx, score_row + dy
            
    #         if not in_bounds(nx, ny, rows, cols):
    #             continue
                
    #         piece = board[ny][nx]
    #         if piece and piece.owner == player:
    #             defense_score += 1  # Smaller bonus for pieces that are 2 steps away
    # print(defense_score)
    return defense_score

def rows_behind_goal(board, player, rows, cols, score_cols):
    count = 0
    ct = 0
    if player == "circle":
        score_row = top_score_row()
        for y in range(0, score_row):
            for x in range(cols):
                piece = board[y][x]
                if piece and piece.owner == player and piece.side == "stone":
                    # ct+=1
                    count += (y)
                    if piece.side == "river":
                        count*=1.5
                    
    else:
        score_row = bottom_score_row(rows)
        for y in range(score_row+1, rows):
            for x in range(cols):
                piece = board[y][x]
                if piece and piece.owner == player and piece.side == "river" :
                    count += (rows - 1 - y)
                    if piece.side == "river":
                        count*=1.5
    # print(ct)  
    return count

def opp_river_attack(board, player, rows, cols, score_cols ):
    # how many cells are covered by opponent rivers near our scoring area
    
    if player == "square":
        area = range(top_score_row()+1)
    else:
        area = range(bottom_score_row(rows), rows)
    cells = set()
    score = 0
    for x in range(cols):
        for y in area:
            piece = board[y][x]
            if piece and piece.owner != player and piece.side == "river":
                for cell in get_river_flow_destinations(board, x, y, -1, -1, get_opponent(player), rows, cols, score_cols):
                    if (cell[1] in area):
                        cells.add(cell)

    for cell in cells:
        if is_own_score_cell(cell[0], cell[1], player, rows, cols, score_cols):
            score += 10
        else:
            score += 1
    
    # print(score)
    return score

def throw_opp(board, player, rows, cols, score_cols):
    # counts how many of my rivers are aligned with any of opponents stone
    count = 0
    # Check for each river piece on the board if it can influence opponent stones
    for y in range(rows):
        for x in range(cols):
            piece = board[y][x]
            if piece and piece.owner == player and piece.side == "river":
                # Check for opponent stones in the direction of river flow
                if piece.orientation == "horizontal":
                    # For horizontal rivers, check left and right
                    for dx in [-1, 1]:
                        nx = x + dx
                        while in_bounds(nx, y, rows, cols):
                            adjacent_piece = board[y][nx]
                            if adjacent_piece:
                                if adjacent_piece.owner != player and adjacent_piece.side == "stone":
                                    count += 1
                                break
                            nx += dx
                else:  # vertical river
                    # For vertical rivers, check above and below
                    for dy in [-1, 1]:
                        ny = y + dy
                        while in_bounds(x, ny, rows, cols):
                            adjacent_piece = board[ny][x]
                            if adjacent_piece:
                                if adjacent_piece.owner != player and adjacent_piece.side == "stone":
                                    count += 1
                                break
                            ny += dy
    # print(count)
    return count

def evaluate_board(board: List[List[Any]], player: str, rows: int, cols: int, score_cols: List[int]) -> float:
    """
    Advanced board evaluation function.
    
    Returns a score where higher values are better for the given player.
    """
    score = 0.0


    if real_count(board, player, rows, cols, score_cols) == 4:
        score+=stone_count(board, player, rows, cols, score_cols)*1000000000


    opponent = get_opponent(player)
    
    # Count stones in scoring areas
    player_scoring_stones = count_stones_in_scoring_area(board, player, rows, cols, score_cols)
    opponent_scoring_stones = count_stones_in_scoring_area(board, opponent, rows, cols, score_cols)

    score += pow(player_scoring_stones,1) * 50000000
    score -= pow(opponent_scoring_stones,1) * 50000000

    # score-=throw_opp(board, player, rows, cols, score_cols)*2

    # Additional heuristics
    # dist_p, dist_o = curr_manhattan(board, player, rows, cols, score_cols)
    # score -= dist_p * 100
    # score += dist_o * 75

    # a = 500
    # d = -10

    # next_dist_p = next_move_closest(board, player, rows, cols, score_cols)
    # next_dist_o = next_move_closest(board, opponent, rows, cols, score_cols)

    # for i in range(len(next_dist_p)):
    #     score -= next_dist_p[i] * max(0,(a + i*d))
    #     score += next_dist_o[i] * max(0,(a + i*d))

    opponent_winning = (real_count(board, opponent, rows, cols, score_cols) > 2)

    if (time_rem>50 and (not opponent_winning)):

        score-=opp_river_attack(board, player, rows, cols, score_cols)*50000000

        if (time_rem<55):
            score+=rows_behind_goal(board, player, rows, cols, score_cols)*200000

        max_depth=rows+cols
        # if(time_rem<40):
        #     max_depth=15
        player_min_moves = min_moves_to_scoring_area(board, player, rows, cols, score_cols,max_depth)
        opponent_min_moves = min_moves_to_scoring_area(board, opponent, rows, cols, score_cols,max_depth)

        x = 500
        y = -5
        for i in range(min(7,len(player_min_moves))):
            score -= player_min_moves[i] * (x + i*y)
        for i in range(min(7,len(opponent_min_moves))):
            attack_fack = 7
            # if time_rem >20 and time_rem<30:
            #     attack_fack=15
            score += opponent_min_moves[i] * (x + i*y)/attack_fack
    else:

        score+=rows_behind_goal(board, player, rows, cols, score_cols)*200000
        a = 500
        d = -10

        next_dist_p = next_move_closest(board, player, rows, cols, score_cols)
        next_dist_o = next_move_closest(board, opponent, rows, cols, score_cols)

        for i in range(len(next_dist_p)):
            score -= next_dist_p[i] * max(0,(a + i*d))
            score += next_dist_o[i] * max(0,(a + i*d))

        dist_p, dist_o = curr_manhattan(board, player, rows, cols, score_cols)
        score -= dist_p * 150
        score += dist_o * 75
        # score-=defence_frontier(board, opponent, rows, cols, score_cols)*10000000

    score-=get_row_seven(board, player, rows, cols, score_cols)*4000
    score-=num_rivers(board, opponent, rows, cols)*10000


    score+=defence_frontier(board, player, rows, cols, score_cols)*20000000

    # score+=defence_frontier(board, player, rows, cols, score_cols)*3000000
    # score-=2*player_min_moves
    # score+=opponent_min_moves
    return score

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




    def mini_max(self,board,rows,cols,score_cols,alpha,beta,depth,cutoff,bit):
        # print("called")
        if(cutoff==depth):
            return (evaluate_board(board,self.player, rows,cols,score_cols),{})
        if(bit==0):
            # my turn
            # Make a deep copy to protect the board from being modified by generate_all_moves
            board_copy = copy.deepcopy(board)
            moves=generate_all_moves(board_copy, self.player, rows, cols, score_cols)
            best=-float("inf")
            best_move={}
            for move in moves:
                if(alpha>=beta):break
                success, new_board = simulate_move(board,move,self.player,rows,cols,score_cols)
                if not success:
                    continue  # Skip invalid moves

                this_evalutation=(self.mini_max(new_board,rows,cols,score_cols,alpha,beta,depth+1,cutoff,bit^1))[0]
                if(this_evalutation>best):
                    if (random.random()>0.9):
                        continue
                    best=this_evalutation
                    best_move=move
                alpha=max(alpha,best)
            return (best,best_move)

        else:
            # opponent's turn
            # Make a deep copy to protect the board from being modified by generate_all_moves
            board_copy = copy.deepcopy(board)
            moves=generate_all_moves(board_copy, self.opponent, rows, cols, score_cols)
            best=float("inf")
            best_move={}
            for move in moves:
                if(alpha>=beta):break 
                success, new_board = simulate_move(board,move,self.opponent,rows,cols,score_cols)
                if not success:
                    continue  # Skip invalid moves

                this_evalutation=(self.mini_max(new_board,rows,cols,score_cols,alpha,beta,depth+1,cutoff,bit^1))[0]
                if(this_evalutation<best):
                    if (random.random()>0.9):
                        continue
                    best=this_evalutation
                    best_move=move
                beta=min(beta,best)  
            return (best,best_move)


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
        # import time
        # time.sleep(1)

        global time_rem

        depth = 1

        # if (20<time_rem and time_rem<40):
        #     depth = 2

        start = time.perf_counter()
        k = self.mini_max(board,rows,cols,score_cols,-float("inf"),float("inf"),0,depth,0)[1]
        end = time.perf_counter()
        time_rem -= (end - start)
        # print(time_rem)
        return k

# ==================== TESTING HELPERS ====================

def test_student_agent():
    """
    Basic test to verify the student agent can be created and make moves.
    """
    #print("Testing StudentAgent...")
    
    try:
        from gameEngine import default_start_board, DEFAULT_ROWS, DEFAULT_COLS
        
        rows, cols = DEFAULT_ROWS, DEFAULT_COLS
        score_cols = score_cols_for(cols)
        board = default_start_board(rows, cols)
        
        agent = StudentAgent("circle")
        move = agent.choose(board, rows, cols, score_cols,1.0,1.0)
        
    
    except ImportError:
        agent = StudentAgent("circle")
        #print("✓ StudentAgent created successfully")

if __name__ == "__main__":
    # Run basic test when file is executed directly
    test_student_agent()