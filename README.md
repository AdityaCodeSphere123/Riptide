# 🌊 Riptide

**A fast C++ engine for _Rivers & Stones_, a two-player strategy game where pieces flip between stones and rivers.**

Stones score points. Rivers carry pieces across the board in one move. Riptide reads both: it searches
millions of positions per second, so you can learn the game against an opponent that rarely misses a
river highway.

---

## Contents

1. [The game at a glance](#1-the-game-at-a-glance)
2. [Board and setup](#2-board-and-setup)
3. [Pieces](#3-pieces)
4. [Objective and winning](#4-objective-and-winning)
5. [Your turn: the four actions](#5-your-turn-the-four-actions)
   - [Move](#51-move)
   - [River movement](#52-river-movement)
   - [Push with a stone](#53-push-with-a-stone)
   - [Push with a river](#54-push-with-a-river)
   - [Rotate a river](#55-rotate-a-river)
   - [Flip a piece](#56-flip-a-piece)
6. [The score areas](#6-the-score-areas)
7. [How a game ends](#7-how-a-game-ends)
8. [Final scores](#8-final-scores)
9. [Engine details and differences from the original spec](#9-engine-details-and-differences-from-the-original-spec)
10. [Playing against Riptide](#10-playing-against-riptide)
11. [How Riptide thinks](#11-how-riptide-thinks)
12. [Project layout and tools](#12-project-layout-and-tools)

---

## 1. The game at a glance

- Two players, **Circle** (red) and **Square** (blue). Circle moves first.
- Every piece has two faces: a **stone** face (the only face that scores) and a **river** face (a fast lane
  that points horizontally or vertically).
- On each turn you take exactly **one** action: **Move**, **Push**, **Flip** or **Rotate**.
- You win by filling your **score area (SA)** with your own **stones**. Your SA sits right in front of
  your opponent's starting position, so you have to cross the board to reach it.
- Each player has a clock. If yours runs out, you lose.

```mermaid
flowchart LR
    T([Your turn]) --> A{Choose ONE action}
    A --> M[Move a stone or river<br/>1 step, or ride a river]
    A --> P[Push a stone<br/>with a stone or a river]
    A --> F[Flip a piece<br/>stone ↔ river]
    A --> R[Rotate one of your rivers<br/>by 90°]
    M --> W{Your SA full<br/>of your stones?}
    P --> W
    F --> W
    R --> W
    W -- yes --> V([You win])
    W -- no --> O([Opponent's turn])
```

---

## 2. Board and setup

Pieces sit on the **intersections** of a grid (the dots). Nothing can stand between dots, and there is
never more than one piece on an intersection.

The original rules define three boards:

| Board | Grid (rows × columns) | Pieces per player | Score-area cells (stones needed to win) |
|---|---|---|---|
| Small (default) | 13 × 12 | 12 | 4 |
| Medium | 15 × 14 | 14 | 5 |
| Large | 17 × 16 | 16 | 6 |

The engine in this repository plays the **small 13 × 12** board.

### Starting position (13 × 12)

Coordinates are written `[x, y]`: `x` is the column (0–11, left to right) and `y` is the row (0–12, top
to bottom).

```
          x →   0  1  2  3  4  5  6  7  8  9 10 11
   y  0         .  .  .  .  .  .  .  .  .  .  .  .
   ↓  1         .  .  .  .  .  .  .  .  .  .  .  .
      2         .  .  .  .  *  *  *  *  .  .  .  .     ← CIRCLE's score area (row 2, columns 4–7)
      3         .  .  .  s  s  s  s  s  s  .  .  .     ┐ Square's 12 stones
      4         .  .  .  s  s  s  s  s  s  .  .  .     ┘ (rows 3–4, columns 3–8)
      5         .  .  .  .  .  .  .  .  .  .  .  .
      6         .  .  .  .  .  .  .  .  .  .  .  .
      7         .  .  .  .  .  .  .  .  .  .  .  .
      8         .  .  .  c  c  c  c  c  c  .  .  .     ┐ Circle's 12 stones
      9         .  .  .  c  c  c  c  c  c  .  .  .     ┘ (rows 8–9, columns 3–8)
     10         .  .  .  .  *  *  *  *  .  .  .  .     ← SQUARE's score area (row 10, columns 4–7)
     11         .  .  .  .  .  .  .  .  .  .  .  .
     12         .  .  .  .  .  .  .  .  .  .  .  .

   c = Circle stone   s = Square stone   * = score-area cell   . = empty intersection
```

- Circle starts at the bottom and races **up** to row 2. Square starts at the top and races **down** to row 10.
- Rows 0–1 and 11–12 are open board **behind** each score area. Pieces can go there and attack the score
  area from behind.
- The score areas are always the 4 middle columns: `start = (columns − 4) // 2`.

---

## 3. Pieces

```
   Stone side            River side (horizontal)        River side (vertical)
     ( )                      (—)                            ( | )
   no mark               line across the piece          line up and down
```

- **Stone**: a piece with no mark. Only stones count in a score area.
- **River**: a piece with a line through it. The line is the river's **flow direction**, either
  **horizontal** (`—`) or **vertical** (`|`).
- All pieces start stone side up. Pieces are never captured or removed, so each side keeps 12 pieces all game.
- **Both players may ride any river**, including the opponent's.

In the diagrams below: `-` is a horizontal river, `|` is a vertical river, `@` is the piece making the
move, and `+` is a square it can land on.

---

## 4. Objective and winning

You win if either of these happens:

1. **You fill your score area.** Every SA cell (4 on the small board) holds one of **your own pieces, stone
   side up**, before your opponent does the same. You win the moment the last one lands. A river sitting
   in your SA does not count until you flip it to its stone side.
2. **Your opponent runs out of time** before anyone has filled their score area.

---

## 5. Your turn: the four actions

On your turn you must take **exactly one** of these actions, using one of your own pieces:

| Key (GUI) | Action | What it does |
|---|---|---|
| `M` | **Move** | Move a stone or river one step, or ride rivers across the board |
| `P` | **Push** | Push a stone with your stone (1 step) or your river (along its flow) |
| `F` | **Flip** | Turn a stone into a river (choose `H` or `V`), or a river into a stone |
| `R` | **Rotate** | Turn one of your rivers 90° (horizontal ↔ vertical) |

### 5.1 Move

- **Both stones and rivers can move.**
- A piece moves exactly **one step up, down, left or right** (no diagonals) onto an **empty** intersection.
- If the square you step toward holds a **river**, you can ride it instead (see [River movement](#52-river-movement)).
- **Restrictions:**
  - You cannot leave the board.
  - You cannot move into, or pass through, the **opponent's score area**. You may enter your own.
  - You cannot stack pieces: a piece can never land on an occupied intersection.
  - You cannot "move" onto a stone. To displace a stone you must **push** it (see below).

```
   Simple move: @ can step to any empty neighbour.

        .  +  .
        +  @  +
        .  s  .        ← occupied: @ cannot move there (but could push it)
```

### 5.2 River movement

Stepping onto a river launches your piece along that river.

- If the square next to your piece holds a **river** (yours or your opponent's), your piece can enter it
  and **travel any number of empty squares along the river's flow direction**, in either direction.
- You choose where to stop: any empty square along the way is a legal landing spot. You cannot stop *on*
  a river.
- Travel is **blocked by a stone** (yours or your opponent's). You can stop before it but not pass it.
- If the flow carries you into **another river**, you continue along **that river's** direction, and so on
  through the whole connected network.
- River movement can **never enter or cross the opponent's score area**. The flow stops at its edge.
- **Both stones and rivers** can ride rivers.
- The square your piece starts on counts as empty for its own ride, so the flow can carry it back past
  where it started.

```
   Example: @ is next to river R1 (horizontal). R1 leads into R2 (vertical).

          x→  0  1  2  3  4  5  6
      y 0     .  .  .  .  +  .  .
        1     .  .  .  .  +  .  .        R2's flow carries @ up to the top edge...
        2     .  .  .  .  +  .  .
        3     +  @  -  +  |  .  .        @ enters R1 at [2,3]. R1 flows left (past @'s own square to [0,3])
        4     .  .  .  .  +  .  .        and right to [3,3], then hits R2 at [4,3] and turns.
        5     .  .  .  .  s  .  .        ...and down until the stone at [4,5] blocks it.

   Every + is a legal landing square for this one move.
   Put a stone at [4,1] and the landings at [4,1] and [4,0] disappear:
   the flow stops at the stone.
```

### 5.3 Push with a stone

- Your **stone** can push an **adjacent stone** (yours or your opponent's) **exactly one step** in the same
  direction. Your stone then moves into the square the pushed stone left.
- The push is legal only if the square behind the pushed stone is **empty** and **on the board**.
- The push is **illegal** if the pushed stone would be forced off the board or into the opponent's score
  area, or has no legal square to go to in that direction.
- **Only one piece** can be pushed. You cannot push a line of two or more pieces.
- Only stones get pushed. If the neighbour is a river, you ride it instead (see [River movement](#52-river-movement)).

```
   Before:   .  @  s  .            After:   .  .  @  s

   Illegal:  @  s  s  .      ← the square behind the first s is occupied: no chain pushes
   Illegal:  @  s |edge      ← the stone would be pushed off the board
```

### 5.4 Push with a river

River pushes are more powerful than stone pushes.

- Your **river** can push an **adjacent stone** (yours or your opponent's; it must be a stone, never a
  river) **any number of squares along your river's flow direction**. You choose the distance.
- The pushed stone travels by the [river movement rules](#52-river-movement): it is stopped by stones,
  follows connected rivers, and cannot push anything else along the way.
- The pushed stone may not land in **its owner's opponent's** score area.
- After the push your river moves into the square the stone left and **flips to its stone side**.
- The push is illegal if the stone has no legal landing square.

```
   A horizontal river R at [1,1] pushes the stone s at [2,1]:

          x→  0  1  2  3  4  5
      y 0     .  .  .  .  .  .
        1     +  R  s  +  +  +       s may slide right to [3,1], [4,1] or [5,1],
        2     .  .  .  .  .  .       or along the flow the other way, past R's old square, to [0,1].

   After pushing s to [4,1]:
        1     .  .  c  .  s  .       R has moved to [2,1] and is now a stone (c).
```

> In this engine a river can push a stone on **any** of its four sides. The stone always travels along
> the **pusher's** flow direction, starting from its own square.

### 5.5 Rotate a river

- Instead of moving, you can **rotate one of your rivers by 90°**: horizontal → vertical or vertical → horizontal.
- You must actually change the direction. You cannot "rotate" and keep the same orientation, and 180°
  turns don't exist.
- Rotating uses your whole turn.

```
   ( — )   R   ( | )
```

### 5.6 Flip a piece

- You can flip **one of your pieces anywhere on the board**:
  - **Stone → river**: you also choose its direction (`H` horizontal or `V` vertical).
  - **River → stone**: it becomes a scoring piece again. Flipping a river that is already inside your SA
    to its stone side is a way to score.
- Flipping uses your whole turn.

```
   ( )  F + H  →  ( — )          ( | )  F  →  ( )
```

---

## 6. The score areas

```
   row 2  :  .  .  .  .  *  *  *  *  .  .  .  .    Circle's SA: only Circle stones score here.
                                                   Square pieces may never enter it.
   row 10 :  .  .  .  .  *  *  *  *  .  .  .  .    Square's SA: only Square stones score here.
                                                   Circle pieces may never enter it.
```

- **Only stone sides score.** A river in your SA does not count until it is flipped.
- Pieces in a score area **stay in play**. They can still be flipped, rotated or pushed, so a scored stone
  can be un-scored. Your opponent can never enter your SA, though, so in this engine only **your own**
  pieces can push a stone out of it.
- Nobody may move, ride a river, or be pushed **into the opponent's** score area.

---

## 7. How a game ends

| Situation | Result |
|---|---|
| A player's score area is completely filled with their stones | **That player wins immediately** |
| One player's clock runs out | **The other player wins** |
| Both clocks run out | **Draw** |
| Both players have made the maximum number of moves (500 each, i.e. 1000 turns) | **Draw** |

The original spec gives each player a total time per match of **2 / 3 / 4 minutes** on the small / medium /
large boards. This engine defaults to **1 minute** each; change it with `--time <minutes>`.

---

## 8. Final scores

Notation, all counting **stone-side-up** pieces only:

- `n`: pieces already in that player's own score area
- `m`: pieces that can reach that player's own score area in **one** move (a river already inside the SA
  also counts, since one flip scores it)
- `n_total`: pieces per player (12 / 14 / 16)
- `W`: reward per stone in the SA: `W = 10` (13 × 12), `8` (15 × 14), `6.5` (17 × 16)

**Victory**

```
Total score = 100·[win]  +  W · ([lose] − [win]) · (n_lose + m_lose / n_total)
```

The winner gets 100 minus the loser's score. The loser keeps credit for how close they came.

**Draw**: each player gets a draw score of **30** (low on purpose, to discourage draws) plus a margin score:

```
Margin score = 39 + (n_self + m_self / n_total) − (n_opp + m_opp / n_total)
Total score  = 30 + Margin score / 4
```

> This engine (`compute_final_scores` in `main/gameEngine.py`) implements a simplified version for the
> small board: on a win the loser scores `n_lose + m_lose/10` and the winner `100 − that`; on a draw each
> player scores `30 + (39 + (n_self + m_self/10) − (n_opp + m_opp/10)) / 4`.

---

## 9. Engine details and differences from the original spec

`main/gameEngine.py` is the referee, and Riptide follows **exactly** what it accepts. The notes below are
everything a player should know about how it behaves.

- **An invalid move costs you your turn.** The engine prints the reason and play passes to your opponent.
- **Move limit**: 1000 turns in total (500 per player). Then the game is a draw.
- **Board size**: only the small 13 × 12 board, with 4 scoring cells (`WIN_COUNT = 4`).
- **Previous-position rule not enforced**: the spec says a river push may not recreate the exact board
  position of the previous turn. The engine does not check this.
- **Score-area pushes**: the spec says pieces in a score area can still be pushed. The engine never lets a
  piece enter the opponent's score area, so only you can push your own stones out of your SA.
- **River pushes from the side**: see the note in [5.4](#54-push-with-a-river).
- **Quirk**: the engine's validator does not check that a plain `move` is actually reachable. A typed or
  hand-crafted move can teleport a piece to any empty square outside the opponent's SA. Riptide never
  does this, and you shouldn't either if you want to learn the real game.

---

## 10. Playing against Riptide

### Setup

```sh
pip install -r main/requirements.txt pybind11      # pygame, numpy, scipy + pybind11 for the C++ build
cd main
./compile.sh                                        # builds build/student_agent_module*.so
```

### Play

```sh
# You are Circle (you move first), Riptide is Square, 10 minutes each:
python3 gameEngine.py --mode hvai --circle student --square student_cpp --time 10

# Same in the terminal, without the GUI:
python3 gameEngine.py --mode hvai --circle student --square student_cpp --time 10 --nogui

# Watch Riptide play the random agent:
python3 gameEngine.py --mode aivai --circle random --square student_cpp
```

In `hvai` mode the engine makes **you** Circle whenever `--circle` is anything other than `random`, and
the bot named by `--square` plays against you.

**GUI controls:** click one of your pieces to select it, then press

| Key | Action |
|---|---|
| `M` | Move mode (legal squares are highlighted; click one) |
| `P` | Push mode |
| `F` | Flip (for a stone, then press `H` or `V` for the river direction) |
| `R` | Rotate river |
| `ESC` | Cancel the selection |
| `S` | Save the game |

**CLI moves** are JSON, with coordinates as `[x, y]`:

```json
{"action":"move",   "from":[3,8], "to":[3,7]}
{"action":"push",   "from":[3,8], "to":[3,7], "pushed_to":[3,6]}
{"action":"flip",   "from":[3,8], "orientation":"vertical"}
{"action":"rotate", "from":[3,8]}
```

### Settings

| Environment variable | Effect |
|---|---|
| `STONES_MAX_THINK=10` | Let Riptide think up to 10 s per move (default 5 s; it also never uses more than ~4.5% of its remaining clock) |
| `STONES_VERBOSE=1` | Print search depth, evaluation and node count for each Riptide move |

---

## 11. How Riptide thinks

| Part | What it does |
|---|---|
| **Board** | One byte per intersection; incremental Zobrist hashing; make/unmake with no copying |
| **Rules** | Move generation that matches the engine exactly (checked on 770 000+ moves by `tools/test_rules.py`) |
| **Search** | Iterative-deepening negamax with alpha-beta, principal-variation search, a transposition table, killer moves, history heuristic and late-move reductions; usually 7–9 plies at about 3 million positions per second |
| **Quiescence** | Extends the search through scoring moves, so it doesn't stop just before a decisive score |
| **Evaluation** | Scored stones, plus the distance of the four best-placed pieces to an *open* scoring cell, measured around pieces in the way; river-aware detection of stones that can score next turn (one threat versus several) |
| **Clock** | Spends about 4.5% of its remaining time per move and keeps a fixed reserve, so even 1000-turn games never end on time |
| **Loops** | Positions that already happened count as slightly disliked draws, so it doesn't shuffle back and forth |

Benchmark at the default 1-minute clocks, alternating colours: **18 wins, 0 losses** against the
earlier versions, three other independent bots and the bundled Python agent.

---

## 12. Project layout and tools

```
README.md                 ← you are here
main/
  gameEngine.py           referee: rules, GUI/CLI, clocks, final scores
  agent.py                random agent + agent factory
  student_agent.py        a simple Python agent
  student_agent_cpp.py    Python wrapper that loads Riptide
  agent.hpp               Move / Board types shared with Python
  rules.hpp/.cpp          board representation and exact game rules
  search.hpp/.cpp         evaluation and search
  student_agent.hpp/.cpp  engine ↔ search glue and pybind11 bindings
  CMakeLists.txt, compile.sh
  tools/
    arena.py              headless matches between any two agents (each in its own process)
    test_rules.py         fuzz test: C++ move generator vs. gameEngine.py
```

```sh
cd main
python3 tools/arena.py .:student_agent_cpp .:agent:RandomAgent --games 4 --time 1
python3 tools/test_rules.py 30          # 30 random games, every position cross-checked
```
