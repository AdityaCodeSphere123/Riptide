#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include <string>
#include <vector>
#include <map>
#include <random>
#include <vector>
#include <algorithm>
#include <string>
#include <optional>
#include <queue>
#include <iostream>
// #include <bits/stdc++.h>



using namespace std;

using Cell = std::map<std::string, std::string>;
using Board = std::vector<std::vector<Cell>>;
// struct Piece {
//     Cell cell;
//     std::pair<int,int> position;
// };

namespace py = pybind11;

struct Move {
    std::string action;
    std::vector<int> from;
    std::vector<int> to;
    std::vector<int> pushed_to;
    std::string orientation;
};


/*
=========================================================
 STUDENT AGENT FOR STONES & RIVERS GAME
---------------------------------------------------------
 The Python game engine passes the BOARD state into C++.
 Each board cell is represented as a dictionary in Python:

    {
        "owner": "circle" | "square",          // which player owns this piece
        "side": "stone" | "river",             // piece type
        "orientation": "horizontal" | "vertical"  // only relevant if side == "river"
    }

 In C++ with pybind11, this becomes:

    std::vector<std::vector<std::map<std::string, std::string>>>

 Meaning:
   - board[y][x] gives the cell at (x, y).
   - board[y][x].empty() → true if the cell is empty (no piece).
   - board[y][x].at("owner") → "circle" or "square".
   - board[y][x].at("side") → "stone" or "river".
   - board[y][x].at("orientation") → "horizontal" or "vertical".

=========================================================
*/
bool in_bounds(int x, int y, int rows, int cols) {
    return x >= 0 && x < cols && y >= 0 && y < rows;
}

std::vector<int> score_cols_for(int cols) {
    int w = 4;
    if (cols == 12) w = 4;
    else if (cols == 14) w = 5;
    else if (cols == 16) w = 6;
    int start = std::max(0, (cols - w) / 2);
    std::vector<int> result;
    for (int i = start; i < start + w; ++i) {
        result.push_back(i);
    }
    return result;
}
int top_score_row() {
    return 2;
}

int bottom_score_row(int rows) {
    return rows - 3;
}
std::string get_opponent(const std::string& player) {
    return (player == "circle") ? "square" : "circle";
}
bool is_opponent_score_cell(int x, int y, const std::string& player, int rows, int cols, const std::vector<int>& score_cols) {
    if (player == "circle") {
        return (y == bottom_score_row(rows)) && (std::find(score_cols.begin(), score_cols.end(), x) != score_cols.end());
    } else {
        return (y == top_score_row()) && (std::find(score_cols.begin(), score_cols.end(), x) != score_cols.end());
    }
}
bool is_own_score_cell(int x, int y, const std::string& player, int rows, int cols, const std::vector<int>& score_cols) {
    if (player == "circle") {
        return (y == top_score_row()) && (std::find(score_cols.begin(), score_cols.end(), x) != score_cols.end());
    } else {
        return (y == bottom_score_row(rows)) && (std::find(score_cols.begin(), score_cols.end(), x) != score_cols.end());
    }
}


// bool validate_state(const Board& board, const std::string& player,
//                     const std::set<std::pair<int, int>>& my_pieces,
//                     const std::set<std::pair<int, int>>& opp_pieces) {
//     std::string opponent = get_opponent(player);
    
//     // Check if every piece in my_pieces exists on the board and is owned by me
//     for (const auto& coords : my_pieces) {
//         int c = coords.first;
//         int r = coords.second;
//         if (board[r][c].empty() || board[r][c].at("owner") != player) {
//             std::cerr << "\n\n!!! STATE CORRUPTION DETECTED !!!\n";
//             std::cerr << "Player: " << player << "\n";
//             std::cerr << "my_pieces set contains (" << c << ", " << r << "), but the board cell is either empty or owned by the wrong player.\n";
//             exit(1);
//         }
//     }
    
//     // Check if every piece in opp_pieces exists on the board and is owned by the opponent
//     for (const auto& coords : opp_pieces) {
//         int c = coords.first;
//         int r = coords.second;
//         if (board[r][c].empty() || board[r][c].at("owner") != opponent) {
//             std::cerr << "\n\n!!! STATE CORRUPTION DETECTED !!!\n";
//             std::cerr << "Player: " << player << "\n";
//             std::cerr << "opp_pieces set contains (" << c << ", " << r << "), but the board cell is either empty or owned by the wrong player.\n";
//             exit(1);
//         }
//     }

//     return true; // If we get here, the state is valid
// }

std::vector<std::pair<int,int>> get_river_flow_destinations(
    const Board& board,
    int rx, int ry, int sx, int sy, const std::string& player,
    int rows, int cols, const std::vector<int>& score_cols,
    bool river_push=false
) {
    std::vector<std::pair<int,int>> destinations;
    std::set<std::pair<int,int>> visited;
    std::queue<std::pair<int,int>> q;
    q.push({rx,ry});

    while (!q.empty()) {
        auto [x,y] = q.front(); q.pop();
        if (visited.count({x,y}) || !in_bounds(x,y,rows,cols)) continue;
        visited.insert({x,y});

        Cell cell = board[y][x];
        if (river_push && x==rx && y==ry) {
            cell = board[sy][sx];
        }

        if (cell.empty()) {
            if (!is_opponent_score_cell(x,y,player,rows,cols,score_cols)) {
                destinations.push_back({x,y});
            }
            continue;
        }

        if (cell.at("side") != "river") continue;

        std::vector<std::pair<int,int>> dirs = (cell.at("orientation")=="horizontal")
            ? std::vector<std::pair<int,int>>{{1,0},{-1,0}}
            : std::vector<std::pair<int,int>>{{0,1},{0,-1}};

        for (auto [dx,dy] : dirs) {
            int nx=x+dx, ny=y+dy;
            while (in_bounds(nx,ny,rows,cols)) {
                if (is_opponent_score_cell(nx,ny,player,rows,cols,score_cols)) break;
                Cell next = board[ny][nx];
                if (next.empty()) {
                    destinations.push_back({nx,ny});
                    nx+=dx; ny+=dy;
                    continue;
                }
                if (nx==sx && ny==sy) { nx+=dx; ny+=dy; continue; }
                if (next.at("side")=="river") {
                    q.push({nx,ny}); break;
                }
                break;
            }
        }
    }

    // remove duplicates
    std::set<std::pair<int,int>> seen;
    std::vector<std::pair<int,int>> out;
    for (auto& d : destinations) {
        if (!seen.count(d)) {
            seen.insert(d);
            out.push_back(d);
        }
    }
    return out;
}


// from typing import List, Optional, Dict, Any, Tuple

std::pair<bool, std::string> validate_and_apply_move(
    Board& board,
    const Move& m,
    const std::string& player,
    int rows,
    int cols,
    const std::vector<int>& score_cols,
    std::set<std::pair<int , int>>& my_pieces , std::set<std::pair<int , int>>& opp_pieces
) {
    int fx = m.from[0];
    int fy = m.from[1];
    // if (fx == 8 && fy == 5) {
    //     cout << m.action << " " << fx << " " << fy << " to " << (m.to.empty() ? -1 : m.to[0]) << " " << (m.to.empty() ? -1 : m.to[1]) << " pushed to " << (m.pushed_to.empty() ? -1 : m.pushed_to[0]) << " " << (m.pushed_to.empty() ? -1 : m.pushed_to[1]) << " ori " << m.orientation << endl;
    // }

    if (!in_bounds(fx, fy, rows, cols))
        return {false, "from position out of bounds"};

    Cell& piece = board[fy][fx];
    if (piece.empty() || piece.at("owner") != player)
        return {false, "invalid piece owner"};

    // ---- MOVE ----
    if (m.action == "move") {
        int tx = m.to[0];
        int ty = m.to[1];
        if (!in_bounds(tx, ty, rows, cols))
            return {false, "target out of bounds"};
        if (is_opponent_score_cell(tx, ty, player, rows, cols, score_cols))
            return {false, "cannot move into opponent score"};

        Cell& target = board[ty][tx];
        if (target.empty()) {
            target = piece;
            piece.clear();
            my_pieces.insert({tx,ty});
            my_pieces.erase({fx,fy});
            return {true, "moved"};
        }

        // must be a push
        return {false, "destination occupied; push required"};
        // if (m.pushed_to.empty())
        //     return {false, "destination occupied; pushed_to required"};
        // int px = m.pushed_to[0];
        // int py = m.pushed_to[1];
        // int dx = tx - fx, dy = ty - fy;
        // if (px != tx + dx || py != ty + dy)
        //     return {false, "invalid pushed_to"};
        // if (!in_bounds(px, py, rows, cols))
        //     return {false, "pushed_to out of bounds"};
        // if (is_opponent_score_cell(px, py, player, rows, cols, score_cols))
        //     return {false, "cannot push into opponent score"};
        // if (!board[py][px].empty())
        //     return {false, "pushed_to not empty"};

        // board[py][px] = target;
        // board[ty][tx] = piece;
        // piece.clear();
        // return {true, "move+push applied"};
    }

    // ---- PUSH ----
    else if (m.action == "push") {
        int tx = m.to[0];
        int ty = m.to[1];
        if (!in_bounds(tx, ty, rows, cols))
            return {false, "push target out of bounds"};

        if (board[ty][tx].empty())
            return {false, "invalid push target"};

        if (m.pushed_to.empty())
            return {false, "pushed_to required"};
        int px = m.pushed_to[0];
        int py = m.pushed_to[1];
        if (!in_bounds(px, py, rows, cols))
            return {false, "pushed_to out of bounds"};
        std::string pushed_player = board[ty][tx].at("owner");
        if (is_opponent_score_cell(tx,ty,player,rows,cols,score_cols) || is_opponent_score_cell(px, py, pushed_player, rows, cols, score_cols))
            return {false, "cannot push into opponent score"};
        if (!board[py][px].empty())
            return {false, "pushed_to not empty"};

        if (board[ty][tx].at("side") == "river") {
            return {false, "cannot push river piece"};
        }
        board[py][px] = board[ty][tx];
        board[ty][tx] = board[fy][fx];
        board[fy][fx].clear();

        if (board[ty][tx].at("side") == "river"){
            board[ty][tx].erase("orientation");
            board[ty][tx]["side"] = "stone";
        }
        my_pieces.erase({fx,fy});
        my_pieces.insert({tx,ty});
        if (player == pushed_player) {
            // pushing own piece
            // my_pieces.erase({tx,ty});
            my_pieces.insert({px,py});
        } else {
            // pushing opponent piece
            opp_pieces.erase({tx,ty});
            opp_pieces.insert({px,py});
        }

        return {true, "push applied"};
    }

    else if (m.action == "flip") {
        if (piece.at("side") == "stone") {
            std::string ori = m.orientation;
            if (ori != "horizontal" && ori != "vertical")
                return {false, "stone->river needs orientation"};

            // // Temporarily flip to river
            // std::string old_side = piece["side"];
            // piece["side"] = "river";
            // piece["orientation"] = ori;

            // // Check resulting river flow doesn't reach opponent score
            // auto flow = get_river_flow_destinations(board, fx, fy, fx, fy,
            //                                         player, rows, cols, score_cols);

            // // Revert back before decision
            // piece["side"] = "stone";
            // piece.erase("orientation");

            // for (auto [dx, dy] : flow) {
            //     if (is_opponent_score_cell(dx, dy, player, rows, cols, score_cols)) {
            //         return {false, "flip would allow flow into opponent score"};
            //     }
            // }

        // Commit flip
        piece["side"] = "river";
        piece["orientation"] = ori;
        return {true, "flipped to river"};
    } else {
        // River → Stone
        piece["side"] = "stone";
        piece.erase("orientation");
        return {true, "river flipped to stone"};
    }
}


    // ---- ROTATE ----
    else if (m.action == "rotate") {
        if (!in_bounds(fx, fy, rows, cols))
            return {false, "oob"};

        if (board[fy][fx].empty())
            return {false, "invalid"};

        auto& piece = board[fy][fx];
        if (piece["owner"] != player)
            return {false, "invalid"};

        if (piece["side"] != "river")
            return {false, "rotate only on river"};

        // Flip orientation
        std::string old_ori = piece["orientation"];
        piece["orientation"] = (old_ori == "vertical") ? "horizontal" : "vertical";

        // // Check if new flow is safe
        // auto flow = get_river_flow_destinations(board, fx, fy, fx, fy, player, rows, cols, score_cols);
        // for (auto [dx, dy] : flow) {
        //     if (is_opponent_score_cell(dx, dy, player, rows, cols, score_cols)) {
        //         // Revert orientation
        //         piece["orientation"] = old_ori;
        //         return {false, "rotation allows flow into opponent score"};
        //     }
        // }
        return {true, "rotated"};
    }


    return {false, "unknown action"};
}
bool simulate_move(Board& board,
                                     const Move& m,
                                     const std::string& player,
                                     int rows,
                                     int cols,
                                     const std::vector<int>& score_cols , std::set<std::pair<int,int>>& my_pieces , std::set<std::pair<int,int>>& opp_pieces ) {
    // Apply the move on the copy
    auto [success, message] = validate_and_apply_move(board, m, player, rows, cols, score_cols , my_pieces , opp_pieces);

    return success;
}   

bool undo_move(Board& board, const Move& m, const std::string& player, int rows, int cols, const std::vector<int>& score_cols , std::set<std::pair<int,int>>& my_pieces , std::set<std::pair<int,int>>& opp_pieces, const Cell& moving_piece ) {
    // Move inverse_move;
    if (m.action == "move") {
        board[m.from[1]][m.from[0]] = board[m.to[1]][m.to[0]];
        board[m.to[1]][m.to[0]].clear();
        my_pieces.insert({m.from[0], m.from[1]});
        my_pieces.erase({m.to[0], m.to[1]});
    } else if (m.action == "push") {
        board[m.from[1]][m.from[0]] = moving_piece;
        board[m.to[1]][m.to[0]] = board[m.pushed_to[1]][m.pushed_to[0]];
        board[m.pushed_to[1]][m.pushed_to[0]].clear();
        std::string pushed_player = board[m.to[1]][m.to[0]].at("owner");
        my_pieces.erase({m.to[0], m.to[1]});
        my_pieces.insert({m.from[0], m.from[1]});
        if (pushed_player == player) {
            // pushing own piece
            // my_pieces.erase({m.to[0], m.to[1]});
            my_pieces.erase({m.pushed_to[0], m.pushed_to[1]});
            my_pieces.insert({m.to[0], m.to[1]});
        }
        else {
            // pushing opponent piece
            opp_pieces.insert({m.to[0], m.to[1]});
            opp_pieces.erase({m.pushed_to[0], m.pushed_to[1]});
        }
        
    } else if (m.action == "flip") {
        board[m.from[1]][m.from[0]] = moving_piece;
        
    } else if (m.action == "rotate") {
        board[m.from[1]][m.from[0]]["orientation"] = (board[m.from[1]][m.from[0]]["orientation"] == "vertical") ? "horizontal" : "vertical";
    } else {
        return false; // unknown action
    }

    // auto [success, message] = validate_and_apply_move(const_cast<Board&>(board), inverse_move, player, rows, cols, score_cols);
    return true;
}
// struct Targets {
//     std::set<std::pair<int,int>> moves;
//     std::vector<std::pair<std::pair<int,int>, std::pair<int,int>>> pushes;
// };

// Targets compute_valid_targets(const Board& board, int sx, int sy, const std::string& player,
//                               int rows, int cols, const std::vector<int>& score_cols) {
//     Targets res;
//     if (!in_bounds(sx,sy,rows,cols)) return res;

//     const Cell& p = board[sy][sx];
//     if (p.empty() || p.at("owner") != player) return res;

//     std::vector<std::pair<int,int>> dirs = {{1,0},{-1,0},{0,1},{0,-1}};
//     for (auto [dx,dy] : dirs) {
//         int tx=sx+dx, ty=sy+dy;
//         if (!in_bounds(tx,ty,rows,cols)) continue;
//         if (is_opponent_score_cell(tx,ty,player,rows,cols,score_cols)) continue;

//         Cell target = board[ty][tx];
//         if (target.empty()) {
//             res.moves.insert({tx,ty});
//         } else if (target.at("side")=="river") {
//             auto flow = get_river_flow_destinations(board, tx,ty,sx,sy,player,rows,cols,score_cols);
//             for (auto d : flow) res.moves.insert(d);
//         } else {
//             if (p.at("side")=="stone") {
//                 int px=tx+dx, py=ty+dy;
//                 if (in_bounds(px,py,rows,cols) && board[py][px].empty() &&
//                     !is_opponent_score_cell(px,py,p.at("owner"),rows,cols,score_cols)) {
//                     res.pushes.push_back({{tx,ty},{px,py}});
//                 }
//             } else {
//                 std::string pushed_player = target.at("owner");
//                 auto flow = get_river_flow_destinations(board, tx,ty,sx,sy,pushed_player,rows,cols,score_cols,true);
//                 for (auto d : flow) {
//                     if (!is_opponent_score_cell(d.first,d.second,player,rows,cols,score_cols)) {
//                         res.pushes.push_back({{tx,ty},d});
//                     }
//                 }
//             }
//         }
//     }
//     return res;
// }

// not complete yet
std::vector<Move> generate_all_moves(const Board& board,
                                     const std::string& player,
                                     int rows, int cols,
                                     const std::vector<int>& score_cols) {
    std::vector<Move> moves;
    std::vector<std::pair<int,int>> dirs = {{1,0},{-1,0},{0,1},{0,-1}};
                                        // cout << rows << endl;
                                        static int count = 0;
                                        count++;
    for (int y = 0; y < rows; y++) {
        for (int x = 0; x < cols; x++) {
            // cout << y << " " << x << "\n";
            if (board[y][x].empty()) continue;
            const Cell& p = board[y][x];
            if (p.at("owner") != player) continue;

            if (p.at("side") == "stone") {
                // stone moves
                for (auto [dx,dy] : dirs) {
                    int nx = x + dx;
                    int ny = y + dy;
                    if (!in_bounds(nx, ny, rows, cols)) continue;
                    if (is_opponent_score_cell(nx, ny, player, rows, cols, score_cols)) continue;

                    if (board[ny][nx].empty()) {
                        moves.push_back({"move", {x,y}, {nx,ny}, {}, ""});
                        // if (count == 1) cout << "move" << x << " " << y << " to " << nx << " " << ny << endl;
                    } else {
                        const Cell& target = board[ny][nx];
                        if (target.at("side") == "river") {
                            auto flow = get_river_flow_destinations(board, nx, ny, x, y, player, rows, cols, score_cols);
                            for (auto [fx,fy] : flow) {
                                moves.push_back({"move", {x,y}, {fx,fy}, {}, ""});
                                // if (count == 1) cout << "move" << x << " " << y << " to " << nx << " " << ny << endl;
                            }
                        } else {
                            int px = nx + dx;
                            int py = ny + dy;
                            if (in_bounds(px,py,rows,cols) &&
                                board[py][px].empty() &&
                                !is_opponent_score_cell(px,py,target.at("owner"),rows,cols,score_cols)) {
                                moves.push_back({"push", {x,y}, {nx,ny}, {px,py}, ""});
                                // if (count  == 1) cout << "push" << x << " " << y << " to " << nx << " " << ny << " pushing to " << px << " " << py << endl;
                            }
                        }
                    }
                }
                // flips
                moves.push_back({"flip", {x,y}, {}, {}, "horizontal"});
                moves.push_back({"flip", {x,y}, {}, {}, "vertical"});
            }
            else { // river piece
                for (auto [dx,dy] : dirs) {
                    int nx = x + dx;
                    int ny = y + dy;
                    if (!in_bounds(nx, ny, rows, cols)) continue;
                    if (is_opponent_score_cell(nx, ny, player, rows, cols, score_cols)) continue;

                    if (board[ny][nx].empty()) {
                        moves.push_back({"move", {x,y}, {nx,ny}, {}, ""});
                    } else {
                        const Cell& target = board[ny][nx];
                        if (target.at("side") == "river") {
                            auto flow = get_river_flow_destinations(board, nx, ny, x, y, player, rows, cols, score_cols);
                            for (auto [fx,fy] : flow) {
                                moves.push_back({"move", {x,y}, {fx,fy}, {}, ""});
                            }
                        } else {
                            // cout << "huho" << endl;
                            auto flow = get_river_flow_destinations(board, nx,ny,x,y,target.at("owner"),rows,cols,score_cols,true);
                            for (auto [px,py] : flow) {
                                if (!is_opponent_score_cell(px,py,target.at("owner"),rows,cols,score_cols)) {
                                    moves.push_back({"push", {x,y}, {nx,ny}, {px,py}, ""});
                                    // cout << "push" << x << " " << y << " to " << nx << " " << ny << " pushing to " << px << " " << py << endl;
                                }
                        }
                    }
                }
                // flip back to stone
                moves.push_back({"flip", {x,y}, {}, {}, ""});
                // rotate
                moves.push_back({"rotate", {x,y}, {}, {}, ""});
            }
        }
    }

    
}
                                //  cout << moves.size() << endl;    
return moves;

}
// struct Piece {
//     std::string owner;   // "circle" or "square"
//     std::string side;    // "stone" or "river"
//     std::string orientation; // "horizontal" or "vertical" (valid only if side == "river")
// };

//havent checked:
// std::vector<Move> get_valid_moves_for_piece(
//     const std::vector<std::vector<std::optional<Piece>>>& board,
//     int x, int y, const std::string& player,
//     int rows, int cols, const std::vector<int>& score_cols
// ) {
//     std::vector<Move> moves;
//     if (!board[y][x].has_value() || board[y][x]->owner != player) {
//         return moves;

//     }

//     const Piece& piece = board[y][x].value();
//     std::vector<std::pair<int,int>> directions = {{1,0},{-1,0},{0,1},{0,-1}};

//     if (piece.side == "stone") {
//         for (auto [dx, dy] : directions) {
//             int nx = x + dx, ny = y + dy;
//             if (!in_bounds(nx, ny, rows, cols)) continue;
//             if (is_opponent_score_cell(nx, ny, player, rows, cols, score_cols)) continue;

//             if (!board[ny][nx].has_value()) {
//                 // simple move
//                 moves.push_back({"move", {x,y}, {nx,ny}, {}, ""});
//             } else if (board[ny][nx]->owner != player) {
//                 // push
//                 int px = nx + dx, py = ny + dy;
//                 if (in_bounds(px, py, rows, cols) && 
//                     !board[py][px].has_value() && 
//                     !is_opponent_score_cell(px, py, player, rows, cols, score_cols)) {
//                     moves.push_back({"push", {x,y}, {nx,ny}, {px,py}, ""});
//                 }
//             }
//         }
//         // stone to river flips
//         moves.push_back({"flip", {x,y}, {}, {}, "horizontal"});
//         moves.push_back({"flip", {x,y}, {}, {}, "vertical"});
//     }
//     else { // river piece
//         moves.push_back({"flip", {x,y}, {}, {}, ""}); // river -> stone
//         moves.push_back({"rotate", {x,y}, {}, {}, ""});
//     }

//     return moves;
// }

    vector<int> d_dist_away(const Board& board, const std::string& player, int rows, int cols, const std::vector<int>& score_cols , const std::set<std::pair<int , int>>& my_pieces , const std::set<std::pair<int , int>>& opp_pieces) {
        
    vector<int> dists(9 , 0);

    int own_score_row = (player == "circle") ? top_score_row() : bottom_score_row(rows);

    
    // for (int r = 0; r < rows; ++r) {
    //     for (int c = 0; c < cols; ++c) {
            
    //         if (!board[r][c].empty() && board[r][c].at("owner") == player) {
                
    //             int row_dist = std::abs(r - own_score_row);

    //             int min_col_dist = std::numeric_limits<int>::max();
    //             for (int score_c : score_cols) {
    //                 //check if the cell is empty then only consider it
    //                 if (board[own_score_row][score_c].empty()) {
    //                     min_col_dist = std::min(min_col_dist, std::abs(c - score_c));
    //                 }
    //             }

    //             total_distance += (row_dist + min_col_dist);
    //         }
    //     }
    // }
    for (const auto& piece : my_pieces) {
        int r = piece.second;
        int c = piece.first;

        int row_dist = std::abs(r - own_score_row);

        int min_col_dist = std::numeric_limits<int>::max();
        for (int score_c : score_cols) {
            //check if the cell is empty then only consider it
            if (score_c == c) min_col_dist = 0;
            else if (board[own_score_row][score_c].empty()) {
                min_col_dist = std::min(min_col_dist, std::abs(c - score_c));
            }
        }
        if (row_dist + min_col_dist < dists.size())
        dists[row_dist + min_col_dist]++;

    }
    // cout << "Total Manhattan distance for " << player << ": " << total_distance << endl;
    return dists;
    
}
long long sum_manhattan_distances(const Board& board, const std::string& player, int rows, int cols, const std::vector<int>& score_cols , const std::set<std::pair<int , int>>& my_pieces , const std::set<std::pair<int , int>>& opp_pieces) {
    long long total_distance = 0; 

    int own_score_row = (player == "circle") ? top_score_row() : bottom_score_row(rows);

    
    // for (int r = 0; r < rows; ++r) {
    //     for (int c = 0; c < cols; ++c) {
            
    //         if (!board[r][c].empty() && board[r][c].at("owner") == player) {
                
    //             int row_dist = std::abs(r - own_score_row);

    //             int min_col_dist = std::numeric_limits<int>::max();
    //             for (int score_c : score_cols) {
    //                 //check if the cell is empty then only consider it
    //                 if (board[own_score_row][score_c].empty()) {
    //                     min_col_dist = std::min(min_col_dist, std::abs(c - score_c));
    //                 }
    //             }

    //             total_distance += (row_dist + min_col_dist);
    //         }
    //     }
    // }
    for (const auto& piece : my_pieces) {
        int r = piece.second;
        int c = piece.first;

        int row_dist = std::abs(r - own_score_row);

        int min_col_dist = std::numeric_limits<int>::max();
        for (int score_c : score_cols) {
            //check if the cell is empty then only consider it
            if (board[own_score_row][score_c].empty()) {
                min_col_dist = std::min(min_col_dist, std::abs(c - score_c));
            }
        }

        total_distance += (row_dist + min_col_dist);
    }
    // cout << "Total Manhattan distance for " << player << ": " << total_distance << endl;
    return total_distance;
}

vector<int> how_many_horizontal_rivers(const Board& board, const std::string& player, int rows, int cols, const std::vector<int>& score_cols , const std::set<std::pair<int , int>>& my_pieces , const std::set<std::pair<int , int>>& opp_pieces) {
    int count = 0;
    int count2 = 0;
    int count3 = 0;
    // return 0;
    int opp_score_row = (player == "square") ? top_score_row() : bottom_score_row(rows);
    //count no. of horizontal rivers in opponents area that is if i am circle then rows 0 to 6 and vice versa
    int start_row = (player == "circle") ? 0 : (cols/2 + 1);
    int end_row = (player == "circle") ? cols/2 - 1 : cols;
    // for(int y = start_row; y <= end_row; y++){
    //     for(int x = 0; x < cols; x++){
    //         if(!board[y][x].empty() && board[y][x].at("owner") == player && board[y][x].at("side") == "river" && board[y][x].at("orientation") == "horizontal"){
    //             count++;
    //         }
    //     }
    // }
    for ( const auto& piece : my_pieces) {
        int r = piece.second;
        int c = piece.first;
        if ((abs(r - opp_score_row) == 1 )&& ((c<=4  && c>=3)|| (c>=7 && c<=8)) && board[r][c].at("side") == "river" && board[r][c].at("orientation") == "horizontal"){
            count2++;
        }
        if (r >= start_row && r <= end_row &&
            board[r][c].at("side") == "river" &&
            board[r][c].at("orientation") == "horizontal") {
            count++;
        }
        if (c == 0 || c == (cols - 1 )|| r == 0 || r == (rows - 1)) {
            count3++;
        }
    }
    return {count , min(count2 , 2)  , count3};
}

vector<int> obstacles_in_vertical_rivers(const Board& board, const std::string& player, int rows, int cols, const std::vector<int>& score_cols , const std::set<std::pair<int , int>>& my_pieces , const std::set<std::pair<int , int>>& opp_pieces) {

    //i want to find no.of obstacles for vertical rivers, that is if a vertical river is in a column then no. of poeces that are stone or horizontal river are its obstacle
    // returen a vector in which ith index is no. of river pieces that have i obstacles
    vector<int> obstacles_count(3,0); // assuming max 2 obstacles
    int count = 0;
        int own_score_row = (player == "circle") ? top_score_row() : bottom_score_row(rows);
    for ( const auto& piece : my_pieces) {
        int r = piece.second;
        int c = piece.first;
        if (board[r][c].at("side") == "river" && board[r][c].at("orientation") == "vertical") {
            //count obstacles in this column
            if (count == 2) continue;
            count ++;
            int obstacle = 0;
            for (int i = min(r , own_score_row); i <= max(r , own_score_row); i++) {
                if (i == r) continue;

                if (!board[i][c].empty() && (board[i][c].at("side") == "stone" || (board[i][c].at("side") == "river" && board[i][c].at("orientation") == "horizontal"))) {
                    obstacle++;
                }
            }
            if (obstacle >= obstacles_count.size()) obstacle = obstacles_count.size() - 1;
            obstacles_count[obstacle]++;
        }
    }
    return obstacles_count;

}

// int no_of_pieces_near_edges(const Board& board, const std::string& player, int rows, int cols, const std::vector<int>& score_cols , const std::set<std::pair<int , int>>& my_pieces , const std::set<std::pair<int , int>>& opp_pieces) {
//     int count = 0;
//     //count no. of pieces in first 2 and last 2 columns
//     for ( const auto& piece : my_pieces) {
//         int r = piece.second;
//         int c = piece.first;
//         if (c == 0 || c == (cols - 1 )|| r == 0 || r == (rows - 1)) {
//             count++;
//         }
//     }
//     return count;
// }

float evaluate_board(const Board& board, const std::string& player, int rows, int cols, const std::vector<int>& score_cols, const std::set<std::pair<int , int>>& my_pieces, const std::set<std::pair<int , int>>& opp_pieces ) {
    // validate_state(board, player , my_pieces, opp_pieces);
    float score = 0.0f;
    // return 0.0f;
    // return 0.0f;
    // static int count = 0;
    // count++;
    std::vector<float> weights = {300.0f , 490.0f ,0.9f};
    for (int i = 3; i<=9; i++){
        weights.push_back( weights.back() + (i-2));
    }
    weights.push_back(9.0f);
    weights.push_back(9.0f);
    weights.push_back(14.0f);
    weights.push_back(18.0f);
    weights.push_back(12.0f);
    weights.push_back(7.0f);
    std::vector<float> features(weights.size(), 0.0f);

    //  feature 1: piece in score area
    // cout << player << my_pieces[0].cell.at("owner") << " " << opp_pieces[0].cell.at("owner") << endl;
    int own_score_row = (player == "circle") ? top_score_row() : bottom_score_row(rows);
    int opp_score_row = (player == "circle") ? bottom_score_row(rows) : top_score_row();

    for (auto col : score_cols) {
        if (!board[own_score_row][col].empty() && board[own_score_row][col].at("owner") == player) {
            features[0] += 1.0f;
        }
        if (!board[opp_score_row][col].empty() && board[opp_score_row][col].at("owner") == get_opponent(player)) {
            features[0] -= 1.0f;
        }
    }
    // if (count == 1) cout << features[0] << endl;

    for (auto col : score_cols) {
        if (!board[own_score_row][col].empty() && board[own_score_row][col].at("owner") == player && board[own_score_row][col].at("side") == "stone") {
            features[1] += 1.0f;
        }
        if (!board[opp_score_row][col].empty() && board[opp_score_row][col].at("owner") == get_opponent(player) && board[opp_score_row][col].at("side") == "stone") {
            features[1] -= 1.0f;
        }
    }
    // if (count == 1) cout << features[1] << endl;
    // feature 2 : sum of manhattan distance of all peices to score

    // features[2] = -static_cast<float>(sum_manhattan_distances(board, player, rows, cols, score_cols , my_pieces , opp_pieces));
    // features[2] += static_cast<float>(sum_manhattan_distances(board, get_opponent(player), rows, cols, score_cols , opp_pieces , my_pieces));
    vector<int> dists_own = d_dist_away(board, player, rows, cols, score_cols , my_pieces , opp_pieces);
    vector<int> dists_opp = d_dist_away(board, get_opponent(player), rows, cols, score_cols , opp_pieces , my_pieces);
    for (size_t i = 1; i < dists_own.size(); ++i) {
        features[10-i] = static_cast<float>(dists_own[i] - dists_opp[i]);
        // if (count == 1) cout << features[10-i] << endl;

    }

    // feature 3 : number of horizontal rivers in opponent area
    vector<int> hori_rivers_own = how_many_horizontal_rivers(board, player, rows, cols, score_cols , my_pieces , opp_pieces);
    vector<int> hori_rivers_opp = how_many_horizontal_rivers(board, get_opponent(player), rows, cols, score_cols , opp_pieces , my_pieces);
    features[10] = static_cast<float>(hori_rivers_own[0] - hori_rivers_opp[0]);
    features[11] = static_cast<float>(hori_rivers_own[1] - hori_rivers_opp[1]);
    // cout << hori_rivers_own.first << " " << hori_rivers_opp.first << " " << hori_rivers_own.second << " " << hori_rivers_opp.second << endl;
    // if (count == 1) cout << features[10] << endl;
    features[12] -= hori_rivers_own[2];
    features[12] += hori_rivers_opp[2];

    vector<int> obs_own = obstacles_in_vertical_rivers(board, player, rows, cols, score_cols , my_pieces , opp_pieces);
    vector<int> obs_opp = obstacles_in_vertical_rivers(board, get_opponent(player), rows, cols, score_cols , opp_pieces , my_pieces);
    for (int i = 0; i < obs_own.size(); i++) {
        features[13 + i] = static_cast<float>(obs_own[i] - obs_opp[i]);
        // cout << features[13 + i] << " ";
    }
    // if (count == 1) cout << features[11] << endl;

    for (size_t i = 0; i < features.size(); ++i) {
        score += features[i] * weights[i];
    }
    // if (!board[2][5].empty() && board[1][5].empty()) {
    //     cout << "hi" << " " << score << endl;
    // }
    
    return score;

}


// float evaluate_change(Board& board, Move& m, const std::string& player, int rows, int cols, const std::vector<int>& score_cols, const std::set<std::pair<int , int>>& my_pieces, const std::set<std::pair<int , int>>& opp_pieces ){
//      float change = 0.0f;
//     // return 0.0f;
//     // return 0.0f;
//     // static int count = 0;
//     // count++;
//     std::vector<float> weights = {100.0f , 190.0f ,0.8f};
//     for (int i = 3; i<=9; i++){
//         weights.push_back( weights.back() + (i-2)*0.9f);
//     }
//     weights.push_back(9.0f);
//     weights.push_back(10.0f);
//     // std::vector<float> features(weights.size(), 0.0f);

//     Cell& cell = board[m.from[1]][m.from[0]];
//     if (move.action == "rotate"){

//     }
//     //  feature 1: piece in score area
//     // cout << player << my_pieces[0].cell.at("owner") << " " << opp_pieces[0].cell.at("owner") << endl;
//     int own_score_row = (player == "circle") ? top_score_row() : bottom_score_row(rows);
//     int opp_score_row = (player == "circle") ? bottom_score_row(rows) : top_score_row();

//     for (auto col : score_cols) {
//         if (!board[own_score_row][col].empty() && board[own_score_row][col].at("owner") == player) {
//             features[0] += 1.0f;
//         }
//         if (!board[opp_score_row][col].empty() && board[opp_score_row][col].at("owner") == get_opponent(player)) {
//             features[0] -= 1.0f;
//         }
//     }
//     // if (count == 1) cout << features[0] << endl;

//     for (auto col : score_cols) {
//         if (!board[own_score_row][col].empty() && board[own_score_row][col].at("owner") == player && board[own_score_row][col].at("side") == "stone") {
//             features[1] += 1.0f;
//         }
//         if (!board[opp_score_row][col].empty() && board[opp_score_row][col].at("owner") == get_opponent(player) && board[opp_score_row][col].at("side") == "stone") {
//             features[1] -= 1.0f;
//         }
//     }
//     // if (count == 1) cout << features[1] << endl;
//     // feature 2 : sum of manhattan distance of all peices to score

//     // features[2] = -static_cast<float>(sum_manhattan_distances(board, player, rows, cols, score_cols , my_pieces , opp_pieces));
//     // features[2] += static_cast<float>(sum_manhattan_distances(board, get_opponent(player), rows, cols, score_cols , opp_pieces , my_pieces));
//     vector<int> dists_own = d_dist_away(board, player, rows, cols, score_cols , my_pieces , opp_pieces);
//     vector<int> dists_opp = d_dist_away(board, get_opponent(player), rows, cols, score_cols , opp_pieces , my_pieces);
//     for (size_t i = 1; i < dists_own.size(); ++i) {
//         features[10-i] = static_cast<float>(dists_own[i] - dists_opp[i]);
//         // if (count == 1) cout << features[10-i] << endl;

//     }

//     // feature 3 : number of horizontal rivers in opponent area
//     features[10] = static_cast<float>(how_many_horizontal_rivers(board, player, rows, cols, score_cols , my_pieces , opp_pieces));
//     features[10] -= static_cast<float>(how_many_horizontal_rivers(board, get_opponent(player), rows, cols, score_cols , opp_pieces , my_pieces));

//     // if (count == 1) cout << features[10] << endl;
//     features[11] -= static_cast<float>(no_of_pieces_near_edges(board, player, rows, cols, score_cols , my_pieces , opp_pieces));
//     features[11] += static_cast<float>(no_of_pieces_near_edges(board, get_opponent(player), rows, cols, score_cols , opp_pieces , my_pieces));

//     // if (count == 1) cout << features[11] << endl;
//     for (size_t i = 0; i < features.size(); ++i) {
//         score += features[i] * weights[i];
//     }
//     // if (!board[2][5].empty() && board[1][5].empty()) {
//     //     cout << "hi" << " " << score << endl;
//     // }
//     return change;
// }
float max_value( Board& board, int depth, float alpha, float beta,
                const std::string& player, int rows, int cols,
                const std::vector<int>& score_cols , std::set<std::pair<int,int>>& my_pieces , std::set<std::pair<int,int>>& opp_pieces);
float min_value( Board& board, int depth, float alpha, float beta,
                const std::string& player, int rows, int cols,
                const std::vector<int>& score_cols , std::set<std::pair<int,int>>& my_pieces , std::set<std::pair<int,int>>& opp_pieces) {
                    if (depth == 0) {
                        // return transposition_table[board] = evaluate_board(board, player, rows, cols, score_cols);
                        return evaluate_board(board, get_opponent(player), rows, cols, score_cols , opp_pieces , my_pieces);
                    }
                std::vector<Move> moves = generate_all_moves(board, player, rows, cols, score_cols);
                // std::vector<Board> next_boards;
                float min_eval = std::numeric_limits<float>::infinity();

                vector<pair<Move , float>> ordering;
                if (depth > 1){
                for (const auto& m : moves) {
                    Cell moving_piece = board[m.from[1]][m.from[0]];
                    bool valid = simulate_move(board, m, player, rows,
                                                            cols, score_cols , my_pieces , opp_pieces);
                    if (!valid) {
                        cout << "not valid move";
                        continue;
                    }

                    int value = evaluate_board(board, get_opponent(player), rows, cols, score_cols, opp_pieces, my_pieces);
                    ordering.emplace_back(m, value);
                    undo_move(board, m, player, rows, cols, score_cols , my_pieces , opp_pieces , moving_piece);
                }
                 sort(ordering.begin(), ordering.end(), [](const auto& a, const auto& b) {
                    return a.second < b.second;
                });

                }
                else {
                    for (auto & m : moves){
                        ordering.emplace_back(m , 0);
                    }
                }
                
               
                for (const auto& [m , _] : ordering) {
                    Cell moving_piece = board[m.from[1]][m.from[0]];
                    bool valid = simulate_move(board, m, player, rows,
                                                            cols, score_cols , my_pieces , opp_pieces);
                    if (!valid) {
                        cout << "not valid move";
                        continue;
                    }

                    float eval = max_value(board, depth - 1, alpha, beta, get_opponent(player), rows, cols, score_cols , opp_pieces , my_pieces);
                    min_eval = std::min(min_eval, eval);
                    beta = std::min(beta, eval);
                    undo_move(board, m, player, rows, cols, score_cols , my_pieces , opp_pieces , moving_piece);
                    if (beta <= alpha) {
                        
                        // if (depth == 2) {cout << "pruned" << endl;
                        // cout << min_eval << endl;}
                        // return transposition_table[board] = min_eval;
                        return min_eval;
                    }
                    
                }
                // undo_move(board, moves.back(), player, rows, cols, score_cols , my_pieces , opp_pieces , board[moves.back().from[1]][moves.back().from[0]]);
                // sort(next_boards.begin(), next_boards.end() , [&](const Board& a, const Board& b) {
                //     if (transposition_table_old.count(a) && transposition_table_old.count(b)) {
                //         return transposition_table_old.at(a) < transposition_table_old.at(b);
                //     }
                //     else {
                //         return evaluate_board(a, player, rows, cols, score_cols) < evaluate_board(b, player, rows, cols, score_cols);
                //     }
                // });
                // for (const auto& nb : next_boards) {
                //     float eval = max_value(nb, depth - 1, alpha, beta, player, rows, cols, score_cols , my_pieces , opp_pieces);
                //     min_eval = std::min(min_eval, eval);
                //     beta = std::min(beta, eval);
                //     if (beta <= alpha) {
                        
                //         // if (depth == 2) {cout << "pruned" << endl;
                //         // cout << min_eval << endl;}
                //         // return transposition_table[board] = min_eval;
                //         return min_eval;
                //     }
                // }
                // if (depth == 2) {cout << "pruned" << endl;
                //         cout << min_eval << endl;}
                // cout << transposition_table_old.count(board) << endl;
                // return transposition_table[board] = min_eval;
                return min_eval;
                
            }
float max_value(Board& board, int depth, float alpha, float beta,
                const std::string& player, int rows, int cols,
                const std::vector<int>& score_cols  , std::set<std::pair<int,int>>& my_pieces , std::set<std::pair<int,int>>& opp_pieces) {
                    if (depth == 0) {
                        // return transposition_table[board] = evaluate_board(board, player, rows, cols, score_cols);
                        return evaluate_board(board, player, rows, cols, score_cols , my_pieces , opp_pieces);
                    }
                
                float max_eval = -std::numeric_limits<float>::infinity();
                std::vector<Move> moves = generate_all_moves(board, player, rows, cols, score_cols);
                std::vector<Board> next_boards;
                std::vector<std::pair<Move, Board>> ordering;

                if (depth > 1){
                for (const auto& m : moves) {
                    Cell moving_piece = board[m.from[1]][m.from[0]];
                    bool valid = simulate_move(board, m, player, rows,
                                                            cols, score_cols , my_pieces , opp_pieces);
                    if (!valid) {
                        cout << "not valid move";
                        continue;
                    }

                    int value = evaluate_board(board, player, rows, cols, score_cols , my_pieces , opp_pieces);
                    ordering.emplace_back(m, value);
                    undo_move(board, m, player, rows, cols, score_cols , my_pieces , opp_pieces , moving_piece);
                }
                 sort(ordering.begin(), ordering.end(), [](const auto& a, const auto& b) {
                    return a.second > b.second;
                });

                }
                else {
                    for (auto & m : moves){
                        ordering.emplace_back(m , 0);
                    }
                }

                for (const auto& [m , _] : ordering) {
                    Cell moving_piece = board[m.from[1]][m.from[0]];
                    bool valid = simulate_move(board, m, player, rows,
                                                            cols, score_cols , my_pieces , opp_pieces);
                    if (!valid) {
                        cout << "not valid move";
                        continue;
                    }
                    float eval = min_value(board, depth - 1, alpha, beta, get_opponent(player), rows, cols, score_cols , opp_pieces , my_pieces);
                    max_eval = std::max(max_eval, eval);
                    alpha = std::max(alpha, eval);
                    undo_move(board, m, player, rows, cols, score_cols , my_pieces , opp_pieces , moving_piece);
                    if (beta <= alpha) {
                        // return transposition_table[board] = max_eval;
                        return max_eval;
                    }

                    // if (valid) {
                    //     next_boards.push_back(new_board);
                    // }
                }
                // sort(next_boards.begin(), next_boards.end() , [&](const Board& a, const Board& b) {
                //     if (transposition_table_old.count(a) && transposition_table_old.count(b)) {
                //         return transposition_table_old.at(a) > transposition_table_old.at(b);
                //     }
                //     else {
                //         return evaluate_board(a, player, rows, cols, score_cols) > evaluate_board(b, player, rows, cols, score_cols);
                //     }
                // });
                // for (const auto& nb : next_boards) {
                //     float eval = min_value(nb, depth - 1, alpha, beta, player, rows, cols, score_cols , my_pieces , opp_pieces);
                //     max_eval = std::max(max_eval, eval);
                //     alpha = std::max(alpha, eval);
                //     if (beta <= alpha) {
                //         // return transposition_table[board] = max_eval;
                //         return max_eval;
                //     }
                // }
                // cout << transposition_table_old.count(board) << endl;
                // return transposition_table[board] = max_eval;
                return max_eval;
            }

Move minimax_decision(Board& board, const std::string& player, int rows, int cols, const std::vector<int>& score_cols, int depth, std::set<std::pair<int,int>> my_pieces , std::set<std::pair<int,int>> opp_pieces) {
    float best_value = -std::numeric_limits<float>::infinity();
    Move best_move;
    // std::map<Board, float> transposition_table_new;
    std::vector<Move> all_possible_moves = generate_all_moves(board, player, rows, cols, score_cols);
    // std::vector<move_piece_pair> valid_move_board_pairs;
    cout << evaluate_board(board, player, rows, cols, score_cols, my_pieces, opp_pieces) << endl;
    vector<std::pair<Move, float>> ordering;
    float alpha = -std::numeric_limits<float>::infinity();
    for (const auto& m : all_possible_moves) {
        Cell moving_piece = board[m.from[1]][m.from[0]];
        // Board new_board = board; // Create a copy of the board
        // std::set<std::pair<int,int>> my_pieces_new = my_pieces;
        // std::set<std::pair<int,int>> opp_pieces_new = opp_pieces;
        // cout << my_pieces_new[0].cell.at("owner") << " " << opp_pieces_new[0].cell.at("owner") << endl;
        auto valid = simulate_move(board , m, player, rows, cols, score_cols , my_pieces , opp_pieces);
        // validate_state(new_board, player , my_pieces_new , opp_pieces_new);
        if (valid) {
            // undo_move(new_board, m, player, rows, cols, score_cols , my_pieces_new , opp_pieces_new , board[m.from[1]][m.from[0]]);
            // valid_move_board_pairs.push_back({m, new_board, my_pieces_new, opp_pieces_new});
            ordering.emplace_back(m, evaluate_board(board, player, rows, cols, score_cols, my_pieces, opp_pieces));
            undo_move(board, m, player, rows, cols, score_cols , my_pieces , opp_pieces , moving_piece);
        }
        else {
            cout << "ihdsohdsoifs";
        }
    }

    // if (valid_move_board_pairs.empty()) {
    //     return {"", {}, {}, {}, ""}; // No valid moves found.
    // }
    std::sort (ordering.begin(), ordering.end(),
        [&](const std::pair<Move, float>& a, const std::pair<Move, float>& b) {
            return a.second > b.second;
        });

    best_move = ordering[0].first;

    for (auto& [m , _]: ordering) {
        // const Move& m = pair.move;
        // Board& new_board = pair.board;
        // std::set<std::pair<int,int>>& my_pieces_new = pair.my_pieces;
        // std::set<std::pair<int,int>>& opp_pieces_new = pair.opp_pieces;
        // cout << my_pieces_new.size() << " " << opp_pieces_new.size() << endl;
        // cout << my_pieces_new[0].cell.at("side") << endl;
        Cell moving_piece = board[m.from[1]][m.from[0]];
        auto valid = simulate_move(board , m, player, rows, cols, score_cols , my_pieces , opp_pieces);
        if (!valid ){
            continue;
        }
        float move_value = min_value(board, depth - 1, alpha,
                                     std::numeric_limits<float>::infinity(),
                                     get_opponent(player), rows, cols, score_cols, opp_pieces, my_pieces);
        alpha = std::max(alpha, move_value);
        // cout << alpha << " " << move_value << endl;
        if (move_value > best_value) {
            best_value = move_value;
            best_move = m;
            cout << best_value << endl;
        
            // cout << "Best move updated to: " << best_move.action << " from (" << best_move.from[0] << "," << best_move.from[1] << ") to (" << best_move.to[0] << "," << best_move.to[1] << ")\n";
        }
        undo_move(board, m, player, rows, cols, score_cols, my_pieces, opp_pieces, moving_piece);   
    }

    // transposition_table = transposition_table_new;
    return best_move;
}

class StudentAgent {
public:
    Move last_move;
    Move last_last_move;
    explicit StudentAgent(std::string side) : side(std::move(side)), gen(rd()) {}

    Move choose(const Board& board, int row, int col, const std::vector<int>& score_cols, float current_player_time, float opponent_time) {
        int rows = board.size();
        int cols = board[0].size();
        set<pair<int,int>> my_pieces;
        set<pair<int,int>> opp_pieces;
        // vector<Piece> my_pieces;
        // vector<Piece> opp_pieces;
        for(int r = 0; r < rows; r++){
            for(int c = 0; c < cols; c++){
                if(!board[r][c].empty()){
                    if(board[r][c].at("owner") == side){
                        my_pieces.insert({c,r});// x is col and y is row
                    }
                    else{
                        opp_pieces.insert({c,r});
                    }
                }
            }
        }
        // std::map<Board, float> transposition_table;
        int depth;
        if (current_player_time > 13.0f) depth = 3;
        else if (current_player_time > 3.0f) depth = 2;
        else depth = 1;
        // int depth = 2; // You can adjust the depth based on performance needs
        Board board_copy = board; // Create a mutable copy of the
        // cout << my_pieces[0].cell.at("owner") << " " << opp_pieces[0].cell.at("owner") << endl;

        Move best_move = minimax_decision(board_copy, side, rows, cols, score_cols, depth , my_pieces , opp_pieces);
        if (best_move.action == last_move.action && best_move.from == last_move.from && best_move.to == last_move.to && best_move.pushed_to == last_move.pushed_to && best_move.orientation == last_move.orientation) {
            // Choose a random move if the best move is the same as the last move
            std::vector<Move> all_moves = generate_all_moves(board, side, rows, cols, score_cols);
            if (!all_moves.empty()) {
                std::uniform_int_distribution<> dis(0, all_moves.size() - 1);
                best_move = all_moves[dis(gen)];
            }
        
        }
        if (best_move.action == last_last_move.action && best_move.from == last_last_move.from && best_move.to == last_last_move.to && best_move.pushed_to == last_last_move.pushed_to && best_move.orientation == last_last_move.orientation) {
            // Choose a random move if the best move is the same as the last move
            std::vector<Move> all_moves = generate_all_moves(board, side, rows, cols, score_cols);
            if (!all_moves.empty()) {
                std::uniform_int_distribution<> dis(0, all_moves.size() - 1);
                best_move = all_moves[dis(gen)];
            }
        
        }
        last_last_move = last_move;
        last_move = best_move;
        return best_move;
    }

private:
    std::string side;
    std::random_device rd;
    std::mt19937 gen;
};


// ---- PyBind11 bindings ----
PYBIND11_MODULE(student_agent_module, m) {
    py::class_<Move>(m, "Move")
        .def_readonly("action", &Move::action)
        .def_readonly("from_pos", &Move::from)
        .def_readonly("to_pos", &Move::to)
        .def_readonly("pushed_to", &Move::pushed_to)
        .def_readonly("orientation", &Move::orientation);

    py::class_<StudentAgent>(m, "StudentAgent")
        .def(py::init<std::string>())
        .def("choose", &StudentAgent::choose);
}