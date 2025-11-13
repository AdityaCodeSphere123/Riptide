import build1.student_agent_module as student_agent
from abc import ABC, abstractmethod
from typing import List, Dict, Any, Optional


def get_opponent(player: str) -> str:
    return "square" if player == "circle" else "circle"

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
        pass

class StudentAgent(BaseAgent):
    def __init__(self, player: str):
        super().__init__(player)
        self.agent = student_agent.StudentAgent(player)

    def choose(self, board: List[List[Any]],  rows: int, cols: int, score_cols: List[int], current_player_time: float, opponent_time: float) -> Optional[Dict[str, Any]]:
        """
        Corrected choose: convert the board's Piece objects into a tuple-of-tuples
        of ACTUAL C++ student_agent.Piece objects, as expected by the binding.
        """
        cpp_rows = rows
        cpp_cols = cols

        # Build board as list-of-lists of Piece objects
        cpp_board_rows = []
        for y in range(cpp_rows):
            row_list = []
            for x in range(cpp_cols):
                piece_obj = board[y][x]

                # Normalize empty cell cases (None or empty dict)
                if piece_obj is None or (isinstance(piece_obj, dict) and len(piece_obj) == 0):
                    row_list.append(student_agent.Piece()) # Append default Piece (all 0s)
                    continue

                # If incoming cell is already a dict, use it; else try to get .to_dict()
                if isinstance(piece_obj, dict):
                    raw = piece_obj
                elif hasattr(piece_obj, "to_dict"):
                    raw = piece_obj.to_dict()
                else:
                    try:
                        raw = dict(piece_obj)
                    except Exception:
                        raw = {}

                # If raw is empty after conversion, treat as empty cell
                if not raw:
                    row_list.append(student_agent.Piece()) # Append default Piece (all 0s)
                    continue

                # --- START: CRITICAL FIX ---
                # We CANNOT use a generic setattr loop. We must manually
                # convert the string values from the dict into the
                # integer codes that the C++ Piece struct expects.
                
                cpp_piece = student_agent.Piece() # Creates a new Piece, all fields = 0

                # Get string values from the raw dict
                owner_str = str(raw.get("owner", ""))
                side_str = str(raw.get("side", "stone"))
                orientation_str = str(raw.get("orientation", ""))

                # 1. Set Owner (0=none, 1=circle, 2=square)
                if owner_str == "circle":
                    cpp_piece.owner = 1
                elif owner_str == "square":
                    cpp_piece.owner = 2
                # else: it remains 0 (default)

                # 2. Set Side (0=stone, 1=river)
                if side_str == "river":
                    cpp_piece.side = 1
                # else: it remains 0 (stone/default)

                # 3. Set Orientation (0=none, 1=horizontal, 2=vertical)
                if orientation_str == "horizontal":
                    cpp_piece.orientation = 1
                elif orientation_str == "vertical":
                    cpp_piece.orientation = 2
                # else: it remains 0 (none/default)

                row_list.append(cpp_piece)
                # --- END: CRITICAL FIX ---

            cpp_board_rows.append(row_list)

        # Convert to immutable sequences (tuples of tuples of Piece objects)
        cpp_board = tuple(tuple(r) for r in cpp_board_rows)
        cpp_score_cols = tuple(int(x) for x in score_cols)

        # Ensure times are floats
        t_me = float(current_player_time)
        t_opp = float(opponent_time)

        # Call C++
        cpp_move = self.agent.choose(
            cpp_board,
            cpp_rows,
            cpp_cols,
            cpp_score_cols,
            t_me,
            t_opp
        )

        if cpp_move is None or not cpp_move.action:
            return None

        # Translate C++ Move back to Python dict
        move_dict = {
            "action": cpp_move.action,
            "from": cpp_move.from_pos,
            "to": cpp_move.to_pos,
        }

        if cpp_move.action == "push" and getattr(cpp_move, "pushed_to", None):
            move_dict["pushed_to"] = cpp_move.pushed_to
        
        # --- FIX FOR FLIP/ROTATE ---
        # Your C++ code returns an integer orientation, but the game
        # engine might expect a string. Let's convert it back.
        if (cpp_move.action == "flip" or cpp_move.action == "rotate") and getattr(cpp_move, "orientation", 0) != 0:
            orientation_code = getattr(cpp_move, "orientation", 0)
            if orientation_code == 1:
                move_dict["orientation"] = "horizontal"
            elif orientation_code == 2:
                move_dict["orientation"] = "vertical"
            else:
                # Fallback, just in case
                move_dict["orientation"] = "horizontal" 
        # --- END FIX FOR FLIP/ROTATE ---

        return move_dict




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
            print("Agent successfully generated a move")
        else:
            print("Agent returned no move")
    
    except ImportError:
        agent = StudentAgent("circle")
        print("StudentAgent created successfully")

if __name__ == "__main__":
    # Run basic test when file is executed directly
    test_student_agent()