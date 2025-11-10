import build.student_agent_module as student_agent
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
        This is the corrected choose method.
        It converts the board of Piece objects into a board of dictionaries,
        AND it ensures all values (like 'orientation') are strings, not None.
        """
        
        # --- FIX: Convert board from Piece objects to Dictionaries ---
        cpp_board = []
        for y in range(rows):
            row_list = []
            for x in range(cols):
                piece_obj = board[y][x]
                if piece_obj is None:
                    row_list.append({})  # An empty dict for an empty cell
                else:
                    # Convert the Piece object to a dictionary
                    piece_dict = piece_obj.to_dict()
                    
                    # --- NEW FIX: Ensure all values are strings ---
                    # The C++ binding expects map<string, string>, but
                    # piece_dict['orientation'] can be None for stones.
                    if piece_dict.get('orientation') is None:
                        piece_dict['orientation'] = ""  # Convert None to an empty string
                    # --- END OF NEW FIX ---
                        
                    row_list.append(piece_dict)
            cpp_board.append(row_list)
        # --- END OF FIX ---

        # Pass the *fully converted* board to the C++ agent
        cpp_move = self.agent.choose(
            cpp_board, 
            rows, 
            cols, 
            score_cols, 
            current_player_time, 
            opponent_time
        )

        if cpp_move is None or not cpp_move.action:
            return None

        # Translate C++ Move struct back to Python dictionary
        move_dict = {
            "action": cpp_move.action,
            "from": cpp_move.from_pos,
            "to": cpp_move.to_pos,
        }
        
        if cpp_move.action == "push" and cpp_move.pushed_to:
            move_dict["pushed_to"] = cpp_move.pushed_to
        if cpp_move.action == "flip" and cpp_move.orientation:
            move_dict["orientation"] = cpp_move.orientation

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
