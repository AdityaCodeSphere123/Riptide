#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include <string>
#include <vector>
#include <map>
#include <utility>
#include <unordered_set>
#include <random>
#include <set>
#include <queue>
#include <algorithm>
#include <iostream>
#include <unordered_map>

namespace py = pybind11;

/*
=========================================================
 STUDENT AGENT FOR STONES & RIVERS GAME
---------------------------------------------------------
 The Python game engine passes the BOARD state into C++.
 Each board cell is represented as a dictionary in Python:

    {
        "owner": "circle" | "square",          // which player owns this piece
        "side": "stone" | "river",             // piece type
        "orientation": "horizontal" | "vertical" | ""  // only relevant if side == "river", empty for stones
    }

 In C++ with pybind11, this becomes:

    std::vector<std::vector<std::map<std::string, std::string>>>

 Meaning:
   - board[y][x] gives the cell at (x, y).
   - board[y][x].empty() → true if the cell is empty (no piece).
   - board[y][x].at("owner") → "circle" or "square".
   - board[y][x].at("side") → "stone" or "river".
   - board[y][x].at("orientation") → "horizontal", "vertical", or "" (empty for stones).

   =========================================================
   */

// to speed up the move generation function and evaulation function, instead of iterating full board, create a map of pieces positions for both players

// ---- Helper Functions ----
bool in_bounds(int x, int y, int rows, int cols)
{
    return x >= 0 && x < cols && y >= 0 && y < rows;
}

int top_score_row()
{
    return 2;
}

int bottom_score_row(int rows)
{
    return rows - 3;
}

// bool is_opponent_score_cell(int x, int y, int rows, int cols, const std::vector<int>& score_cols) {
//     // For this implementation, we need to know which player we're checking for
//     // Since this is called from StudentAgent context, we'll assume checking for current player
//     // Circle's opponent scoring area is bottom row, Square's is top row
//     // This function will be overloaded in the class to include player context
//     return false; // placeholder - will be properly implemented in class
// }

bool in_opponent_score_cells(int x, int y, std::string which_side)
    {
        if (which_side[0] == 'c')
        {
            // Circle's opponent is Square, Square scores at bottom
            return y==10 && (x>=4 && x<=7);
        }
        else
        {
            // Square's opponent is Circle, Circle scores at top
            return y==2 && (x>=4 && x<=7);
        }
    }

bool in_our_score_cells(int x, int y, std::string which_side)
    {
        if (which_side[0] == 'c')
        {
            return y==2 && (x>=4 && x<=7);
        }
        else
        {
            return y==10 && (x>=4 && x<=7);
        }
    }

std::vector<std::vector<int>> get_river_flow_destinations(
    std::vector<std::vector<std::map<std::string, std::string>>> &board,
    int rx, int ry, int sx, int sy, int rows, int cols, const std::vector<int> &score_cols)
{

    std::unordered_set<int> destinations; // will store x*100+y to represent positions
    std::vector<std::vector<int>> visited(13, std::vector<int>(13, 0));
    std::queue<std::pair<int, int>> queue;

    queue.push({rx, ry});

    while (!queue.empty())
    {
        auto [x, y] = queue.front();
        queue.pop();

        if (visited[x][y] == 1 || !in_bounds(x, y, rows, cols))
            continue;
        visited[x][y] = 1;

        // if (board[y][x].empty())
        // {
        //     // Empty cell - potential destination (will check scoring area restriction in main function)
        //     destinations.push_back({x, y});
        //     continue;
        // }
        auto source_cell=board[sy][sx];
        const auto &cell = board[y][x];
        // if (cell.at("side")[0] != 'r')
        //     continue;

        // Get flow directions based on river orientation
        std::vector<std::pair<int, int>> flow_dirs;
        if (cell.at("orientation")[0] == 'h')
        {
            flow_dirs = {{1, 0}, {-1, 0}};
        }
        else
        {
            flow_dirs = {{0, 1}, {0, -1}};
        }

        // Follow river flow in both directions
        for (auto [dx, dy] : flow_dirs)
        {
            int nx = x + dx, ny = y + dy;
            while (in_bounds(nx, ny, rows, cols) && !(in_opponent_score_cells(nx,ny,source_cell.at("owner"))))
            {
                if (board[ny][nx].empty())
                {
                    // destinations.insert({nx, ny});
                    destinations.insert(nx * 100 + ny);
                    nx += dx;
                    ny += dy;
                    continue;
                }

                // Skip source position
                if (nx == sx && ny == sy)
                {
                    nx += dx;
                    ny += dy;
                    continue;
                }

                // If we hit another river, add it to queue for further exploration
                if (board[ny][nx].at("side")[0] == 'r')
                {
                    queue.push({nx, ny});
                    break;
                }
                break;
            }
        }
    }
    std::vector<std::vector<int>> result;
    for (const auto &pos : destinations)
    {
        int x = pos / 100;
        int y = pos % 100;
        result.push_back({x, y});
    }
    return result;
}

std::vector<std::vector<int>> get_river_flow_destinations_for_push(
    std::vector<std::vector<std::map<std::string, std::string>>> &board,
    int rx, int ry, int sx, int sy, const std::string &pushed_player_owner,
    int rows, int cols, const std::vector<int> &score_cols)
{
    // Use a hash set for efficient O(1) average insertion and de-duplication
    std::unordered_set<int> destinations;
    std::vector<std::vector<int>> visited(13, std::vector<int>(13, 0));
    std::queue<std::pair<int, int>> queue;
   

    // Start the BFS from the cell the stone is pushed onto
    queue.push({rx, ry});
    visited[rx][ry] = 1;
    std::string stone_owner=board[ry][rx].at("owner");

    // Get the pusher's cell to check its orientation for the first step
    // We assume generate_all_moves has already confirmed board[sy][sx] is a river
    auto source_cell = board[sy][sx];

    while (!queue.empty())
    {
        auto [x, y] = queue.front();
        queue.pop();

        const auto &cell = board[y][x];

        // *** RULE 1: Determine orientation ***
        std::string orientation;
        bool is_first_step = (x == rx && y == ry);

        if (is_first_step)
        {
            // On the first step, we are on the pushed stone's square.
            // We MUST use the pusher's (source_cell) orientation.
            orientation = source_cell.at("orientation");
        }
        else
        {
            // It IS a river, so we can safely get its orientation
            orientation = cell.at("orientation");
        }

        // Get flow directions based on the determined orientation
        std::vector<std::pair<int, int>> flow_dirs;
        if (orientation[0] == 'h')
        {
            flow_dirs = {{1, 0}, {-1, 0}};
        }
        else
        {
            flow_dirs = {{0, 1}, {0, -1}};
        }
       
        // Follow river flow in both directions
        for (auto [dx, dy] : flow_dirs)
        {
            int nx = x + dx, ny = y + dy;
           
            // Continue flowing while in bounds
            while (in_bounds(nx, ny, rows, cols))
            {
                // if the cell at (nx,ny) is a scoring cell for the stone_owner's opponent, we cannot proceed further in this direction
                if (in_opponent_score_cells(nx, ny, stone_owner))
                {
                    break;
                }
               
                // Skip over the pusher's original position - don't land there, but continue flowing
                if (nx == sx && ny == sy)
                {
                    nx += dx;
                    ny += dy;
                    continue;
                }
               
                // *** RULE 2: Valid Landing Spots ***
                // A landing spot is valid if it's empty
                if (board[ny][nx].empty())
                {
                    // Check if this spot is the *pushed piece's* opponent score area
                    if (!in_opponent_score_cells(nx, ny, pushed_player_owner))
                    {
                        destinations.insert(nx * 100 + ny);
                    }
                    // Continue flowing over this empty spot
                    nx += dx;
                    ny += dy;
                    continue;
                }

                // If we hit another river, add it to queue for further exploration
                if (board[ny][nx].at("side")[0] == 'r')
                {
                    if (visited[nx][ny] == 0)
                    {
                        visited[nx][ny] = 1;
                        queue.push({nx, ny});
                    }
                    break; // Stop this direction's flow
                }
               
                // If we hit a stone (or anything not empty/river/source), we stop.
                break;
            }
        }
    }

    // Convert the hash set back to a vector of vectors
    std::vector<std::vector<int>> result;
    result.reserve(destinations.size());
    for (const auto &pos : destinations)
    {
        result.push_back({pos / 100, pos % 100});
    }
    return result;
}




// ---- Move struct ----
struct Move
{
    std::string action;
    std::vector<int> from;
    std::vector<int> to;
    std::vector<int> pushed_to;
    std::string orientation;
};

// ---- Student Agent ----
class StudentAgent
{
public:
    explicit StudentAgent(std::string side) : side(std::move(side)), gen(rd())
    {
        // Initialize piece position sets
        moves = 0;
        play = {"x", {-1, -1}, {-1, -1}, {-1, -1}, ""};
        position_weight.resize(13, std::vector<double>(6, 0));
        circle_pieces.clear();
        square_pieces.clear();
        // Initialize position weights for evaluation

        double f = 120;
        position_weight[0] = {9 * f, 10 * f, 11 * f, 12 * f, 14 * f, 14 * f};
        position_weight[1] = {10 * f,12 * f, 14 * f, 20 * f, 200 * f, 200 * f};
        position_weight[2] = {9 * f, 10 * f, 13 * f, 200 * f, 500 * f, 500 * f};
        position_weight[3] = {7 * f, 8 * f,  10 * f, 14 * f, 200 * f, 200 * f};
        position_weight[4] = {6 * f, 7 * f,  8 * f,  8.1 * f,  9 * f, 9 * f};
        position_weight[5] = {5 * f, 5.9 * f, 6.9 * f, 7 * f,  8 * f, 8 * f};
        position_weight[6] = {1.4 * f,1.5 * f,1.6 * f, 1.8 * f,2 * f,1.9 * f};
        position_weight[7] = {0 * f,0 * f, 0 * f, 0 * f, 0 * f, 0 * f};
        position_weight[8] = {0 * f,0 * f, 0 * f, 0 * f, 1.5 * f, 1.9 * f};
        position_weight[9] = {0 * f,0 * f, 0 * f, 2 * f, 2 * f, 2 * f};
        position_weight[10]= {0 * f,0 * f, 0 * f, 2 * f,   0 * f, 0 * f};
        position_weight[11]= {0 * f,0 * f, 0 * f, 0 * f, 0 * f, 0 * f};
        position_weight[12]= {0 * f,0 * f, 0 * f, 0 * f, 0 * f, 0 * f};


        last_move = {"x", {-1, -1}, {-1, -1}, {-1, -1}, ""};
        prev_move = {"x", {-1, -1}, {-1, -1}, {-1, -1}, ""};
        prev_to_prev_move = {"x", {-1, -1}, {-1, -1}, {-1, -1}, ""};
    }

private:
    // Helper method to check if a cell is in opponent's scoring area
    bool is_opponent_score_cell(int x, int y, int rows, int cols, const std::vector<int> &score_cols, std::string which_side) const
    {
        if (which_side[0] == 'c')
        {
            // Circle's opponent is Square, Square scores at bottom
            return y==10 && (x>=4 && x<=7);
        }
        else
        {
            // Square's opponent is Circle, Circle scores at top
            return y==2 && (x>=4 && x<=7);
        }
    }

public:
    Move choose(std::vector<std::vector<std::map<std::string, std::string>>> &board, int row, int col, const std::vector<int> &score_cols, float current_player_time, float opponent_time)
    {
        moves++;
        if (side[0] == 'c')
        {
            int count = 0;
            std::vector<std::map<std::string, std::string>> pieces = {board[2][4], board[2][5], board[2][6], board[2][7]};
            int pivot = 0;
            for (int i = 0; i < 4; i++)
            {
                if (!pieces[i].empty())
                    count++;
                if (!pieces[i].empty() && pieces[i].at("side")[0] == 'r')
                    pivot = i;
            }
            if (count == 4)
            {
                return {"flip", {4 + pivot, 2}, {4 + pivot, 2}, {}, ""};
            }
        }

        else
        {
            int count = 0;
            std::vector<std::map<std::string, std::string>> pieces = {board[10][4], board[10][5], board[10][6], board[10][7]};
            int pivot = 0;
            for (int i = 0; i < 4; i++)
            {
                if (!pieces[i].empty())
                    count++;
                if (!pieces[i].empty() && pieces[i].at("side")[0] == 'r')
                    pivot = i;
            }
            if (count == 4)
            {
                return {"flip", {4 + pivot, 10}, {4 + pivot, 10}, {}, ""};
            }
        }

        if (moves == 1)
        {
            if (side[0] == 'c')
            {
                return {"push", {3, 8}, {3, 9}, {3, 10}, ""};
            }
            else
            {
                return {"push", {3, 4}, {3, 3}, {3, 2}, ""};
            }
        }

        if (moves == 2)
        {
            if (side[0] == 'c')
            {
                return {"push", {8, 8}, {8, 9}, {8, 10}, ""};
            }
            else
            {
                return {"push", {8, 4}, {8, 3}, {8, 2}, ""};
            }
        }
        if(moves==3){
            if(side[0]=='c'){
                return {"flip",{5,9},{5,9},{}, "horizontal"};
            }
            else{
                return {"flip",{5,3},{5,3},{}, "horizontal"};
            }
        }
        if(moves==4){
            if(side[0]=='c'){
                return {"flip",{7,9},{7,9},{}, "horizontal"};
            }
            else{
                return {"flip",{7,3},{7,3},{}, "horizontal"};
            }
        }
        if(moves==5){
            if(side[0]=='c'){
                return {"flip",{4,9},{4,9},{}, "horizontal"};
            }
            else{
                return {"flip",{4,3},{4,3},{}, "horizontal"};
            }
        }
        if(moves==6){
            if(side[0]=='c'){
                return {"flip",{6,9},{6,9},{}, "horizontal"};
            }
            else{
                return {"flip",{6,3},{6,3},{}, "horizontal"};
            }
        }




        if (side[0]=='c'){
            // prioritize pushing defender stones back into scoring area
            // for now considering only simple case of one defender stone displaced directly in front of scoring area
            if(!board[10][3].empty() && board[10][3].at("owner")[0]=='s'){
                if(!board[11][3].empty() && board[11][3].at("owner")[0]=='c'){
                    Move m = {"push", {3,11}, {3,10}, {3,9}, ""};
                    prev_to_prev_move=prev_move;
                    prev_move = play;
                    play = m;
                    last_move = reverse_prev_move(board,play, board[play.from[1]][play.from[0]].at("orientation"));
                    return m;
                }
            }
            if(board[10][3].empty()){
                if(!board[11][3].empty() && board[11][3].at("owner")[0]=='c'){
                    Move m = {"move", {3,11}, {3,10}, {}, ""};
                    prev_to_prev_move=prev_move;
                    prev_move = play;
                    play = m;
                    last_move = reverse_prev_move(board,play, board[play.from[1]][play.from[0]].at("orientation"));
                    return m;
                }
            }
           

            // other side
            if(board[10][8].empty()){
                if(!board[11][8].empty() && board[11][8].at("owner")[0]=='c'){
                    Move m = {"move", {8,11}, {8,10}, {}, ""};
                    prev_to_prev_move=prev_move;
                    prev_move = play;
                    play = m;
                    last_move = reverse_prev_move(board,play, board[play.from[1]][play.from[0]].at("orientation"));
                    return m;
                }
            }
            if(!board[10][8].empty() && board[10][8].at("owner")[0]=='s'){
                if(!board[11][8].empty() && board[11][8].at("owner")[0]=='c'){
                    Move m = {"push", {8,11}, {8,10}, {8,9}, ""};
                    prev_to_prev_move=prev_move;
                    prev_move = play;
                    play = m;
                    last_move = reverse_prev_move(board,play, board[play.from[1]][play.from[0]].at("orientation"));
                    return m;
                }
            }
        }





        if (side[0]=='s'){
            // placed back defender stones if displaced from right/left
            if(!board[2][3].empty() && board[2][3].at("owner")[0]=='c'){
                if(!board[1][3].empty() && board[1][3].at("owner")[0]=='s'){
                    Move m = {"push", {3,1}, {3,2}, {3,3}, ""};
                    prev_to_prev_move=prev_move;
                    prev_move = play;
                    play = m;
                    last_move = reverse_prev_move(board,play, board[play.from[1]][play.from[0]].at("orientation"));
                    return m;
                }
            }
            if(board[2][3].empty()){
                if(!board[1][3].empty() && board[1][3].at("owner")[0]=='s'){
                    Move m = {"move", {3,1}, {3,2}, {}, ""};
                    prev_to_prev_move=prev_move;
                    prev_move = play;
                    play = m;
                    last_move = reverse_prev_move(board,play, board[play.from[1]][play.from[0]].at("orientation"));
                    return m;
                }
            }
           

            // other side
            if(board[2][8].empty()){
                if(!board[1][8].empty() && board[1][8].at("owner")[0]=='s'){
                    Move m = {"move", {8,1}, {8,2}, {}, ""};
                    prev_to_prev_move=prev_move;
                    prev_move = play;
                    play = m;
                    last_move = reverse_prev_move(board,play, board[play.from[1]][play.from[0]].at("orientation"));
                    return m;
                }
            }
            if(!board[2][8].empty() && board[2][8].at("owner")[0]=='c'){
                if(!board[1][8].empty() && board[1][8].at("owner")[0]=='s'){
                    Move m = {"push", {8,1}, {8,2}, {8,3}, ""};
                    prev_to_prev_move=prev_move;
                    prev_move = play;
                    play = m;
                    last_move = reverse_prev_move(board,play, board[play.from[1]][play.from[0]].at("orientation"));
                    return m;
                }
            }
        }

       

        // placed back defender stones if displaced from right/left

        // deterministic move generation
       

        int rows = board.size();
        int cols = board[0].size();
        // Use the comprehensive move generation function
        circle_pieces.clear();
        square_pieces.clear();
        for (int y = 0; y < rows; y++)
        {
            for (int x = 0; x < cols; x++)
            {
                if (!board[y][x].empty() && board[y][x].at("owner")[0] == 'c')
                {
                    circle_pieces.insert(y * 20 + x);
                }
                if (!board[y][x].empty() && board[y][x].at("owner")[0] == 's')
                {
                    square_pieces.insert(y * 20 + x);
                }
            }
        }

        Move m = single_move_to_score(board, row, col, score_cols);
        if(m.action[0]!='x'){
            prev_to_prev_move=prev_move;
            prev_move = play;
            play = m;
            last_move = reverse_prev_move(board,play, board[play.from[1]][play.from[0]].at("orientation"));
            return m;
        }

        // RANDOM
        // std::vector<Move> moves = generate_all_moves(board, rows, cols, score_cols,side);
        // std::uniform_int_distribution<>dist(0, moves.size() - 1);
        // std::cout<<"NIKUNJ"<<std::endl;
        // return moves[dist(gen)];

        // PLAY MINIMAX

        if(in_our_score_cells(play.to[0],play.to[1],side)){
            auto curcell=board[play.to[1]][play.to[0]];
            if(curcell.at("side")[0]=='r' && curcell.at("orientation")[0]=='v'){
                return {"rotate",{play.to[0],play.to[1]},{play.to[0],play.to[1]},{},"horizontal"};
            }
            else if(curcell.at("side")[0]=='s'){
                return {"flip",{play.to[0],play.to[1]},{play.to[0],play.to[1]},{},"horizontal"};
            }
        }

        std::vector<int> scorecols = {4, 5, 6, 7};
        prev_to_prev_move = prev_move;
        prev_move = play;
        play = alphabeta(board, SEARCH_DEPTH, -std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(), row, col, scorecols, true, side).second;
        last_move = reverse_prev_move(board,play, board[play.from[1]][play.from[0]].at("orientation"));
        return play;
    }

    Move single_move_to_score(std::vector<std::vector<std::map<std::string, std::string>>> &board, int rows, int cols, const std::vector<int> &score_cols)
    {
        // Check for pieces one step away from scoring area
        std::vector<std::pair<int, int>> dirs = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (auto &p : (side[0] == 'c' ? circle_pieces : square_pieces))
        {
            int y = p / 20;
            int x = p % 20;
            const auto &cell = board[y][x];
            if(board[y][x].empty()) continue;
            std::string piece_type = cell.at("side");
            if (x>=4 && x<=7){
                if (side[0]=='c' && y==2){
                    continue;
                }
                else if(side[0]=='s' && y==10){
                    continue;
                }
            }


            // ============ BASIC MOVES ============
            for (auto [dx, dy] : dirs)
            {
                int nx = x + dx, ny = y + dy;

                // Check bounds
                if (nx < 0 || nx >= cols || ny < 0 || ny >= rows)
                    continue;

                // Check if target is opponent's scoring area
                if (is_opponent_score_cell(nx, ny, rows, cols, score_cols, side))
                    continue;

                // Simple move to empty cell
                if (board[ny][nx].empty())
                {
                    if(nx>=4 && nx<=7){
                        if(side[0]=='c' && ny==2){
                            return {"move", {x, y}, {nx, ny}, {}, ""};
                        }
                        else if(side[0]=='s' && ny==10){
                            return {"move", {x, y}, {nx, ny}, {}, ""};
                        }
                    }
                }
                // River flow moves
                else if (!board[ny][nx].empty() && board[ny][nx].at("side")[0] == 'r')
                {
                    auto flow_destinations = get_river_flow_destinations(board, nx, ny, x, y, rows, cols, score_cols);
                    for (auto dest : flow_destinations)
                    {
                        if (!is_opponent_score_cell(dest[0], dest[1], rows, cols, score_cols, side))
                        {
                            if(dest[0]>=4 && dest[0]<=7){
                                if(side[0]=='c' && dest[1]==2){
                                    return {"move", {x, y}, dest, {}, ""};
                                }
                                else if(side[0]=='s' && dest[1]==10){
                                    return {"move", {x, y}, dest, {}, ""};
                                }
                            }
                        }
                       
                    }
                }
            }


            // ============ PUSH MOVES ============


            if (1)
            {
                for (auto [dx, dy] : dirs)
                {
                    int nx = x + dx, ny = y + dy;
                    int px = x + 2 * dx, py = y + 2 * dy;

                    // Check bounds for both target and push destination
                    if (nx < 0 || ny < 0 || nx >= cols || ny >= rows)
                        continue;
                    if (px < 0 || py < 0 || px >= cols || py >= rows)
                        continue;

                    // Target must be occupied by a piece (any owner)
                    if (board[ny][nx].empty())
                        continue;

                    // Push destination must be empty
                    if (!board[py][px].empty())
                        continue;

                    if (is_opponent_score_cell(nx, ny, rows, cols, score_cols, side))
                        continue;
                    // Cannot push into opponent's scoring area
                    if (is_opponent_score_cell(px, py, rows, cols, score_cols, side))
                        continue;

                    const auto &target_piece = board[ny][nx];

                    if (piece_type[0] == 's')
                    {
                        if (target_piece.at("side")[0] == 's' && !is_opponent_score_cell(nx, ny, rows, cols, score_cols, side) && !is_opponent_score_cell(px, py, rows, cols, score_cols, side))
                        {
                            if(nx>=4 && nx<=7 && px>=4 && px<=7){
                                if(side[0]=='c' && ny==2 && py==2){
                                    return {"push", {x, y}, {nx, ny}, {px,py}, ""};
                                }
                                else if(side[0]=='s' && ny==10 && py==10){
                                    return {"push", {x, y}, {nx, ny}, {px,py}, ""};
                                }
                            }
                        }
                    }
                    // Note: Rivers cannot push other rivers
                }
            }
        }
        return {"x", {-1, -1}, {-1, -1}, {-1, -1}, ""}; // No immediate scoring move found
    }

    Move reverse_prev_move(std::vector<std::vector<std::map<std::string, std::string>>> &board,Move move, std::string orientation)
    {
        int fx = move.from[0], fy = move.from[1];
        int tx = move.to[0], ty = move.to[1];
        if (move.action[0] == 'm')
        {
            return {"move", {tx, ty}, {fx, fy}, {}, ""};
        }
        else if (move.action[0] == 'p')
        {
            int px = move.pushed_to[0], py = move.pushed_to[1];
            return {"push", {px, py}, {tx, ty}, {fx, fy}, ""};
        }
        else if (move.action[0] == 'f')
        {
            if(board[fy][fx].at("side")[0]=='s'){
                return {"flip", {fx, fy}, {fx, fy}, {}, ""};
            }
            else{
                return {"flip", {fx, fy}, {fx, fy}, {}, orientation};
            }
        }
        else if (move.action[0] == 'r')
        {
            return {"rotate", {fx, fy}, {fx, fy}, {}, (orientation == "horizontal") ? "vertical" : "horizontal"};
        }
        return {"Mausam", {}, {}, {}, ""}; // Should not reach here
    }

    void apply_move(
    std::vector<std::vector<std::map<std::string, std::string>>> &board,
    const Move &move, int rows, int cols)
    {
        int fx = move.from[0], fy = move.from[1];
        int tx = move.to[0], ty = move.to[1];

        // defensive bounds check
        if (!in_bounds(fx, fy, rows, cols) || !in_bounds(tx, ty, rows, cols)) return;

        if (move.action[0] == 'm')
        {
            // copy source piece
            auto piece = board[fy][fx];
            if (piece.empty()) return; // nothing to move

            // clear destination, then assign the copy
            board[ty][tx].clear();
            board[ty][tx] = piece;
            board[fy][fx].clear();

            // update piece sets defensively
            if (board[ty][tx].find("owner") != board[ty][tx].end() && board[ty][tx]["owner"][0] == 'c')
            {
                circle_pieces.erase(fy * 20 + fx);
                circle_pieces.insert(ty * 20 + tx);
            }
            else
            {
                square_pieces.erase(fy * 20 + fx);
                square_pieces.insert(ty * 20 + tx);
            }
            return;
        }
        else if (move.action[0] == 'p')
        {
            int px = move.pushed_to[0], py = move.pushed_to[1];
            // bounds check
            if (!in_bounds(px, py, rows, cols)) return;

            // copy pieces first
            auto pushed_piece = board[ty][tx];
            auto pushing_piece = board[fy][fx];

            // sanity: both pieces must exist
            if (pushed_piece.empty() || pushing_piece.empty()) return;

            // clear the destination cells before writing (prevent partial overwrite)
            board[py][px].clear();
            board[ty][tx].clear();
            board[fy][fx].clear();

            // assign copies
            board[py][px] = pushed_piece;
            board[ty][tx] = pushing_piece;

            // If the pushing piece was a river, convert it to stone (as per rules)
            if (board[ty][tx].find("side") != board[ty][tx].end() && board[ty][tx]["side"][0] == 'r')
            {
                board[ty][tx]["side"] = "stone";
                board[ty][tx]["orientation"] = "";
            }

            // update piece sets (defensive checks)
            if (board[ty][tx].find("owner") != board[ty][tx].end() && board[ty][tx]["owner"][0] == 'c')
            {
                circle_pieces.erase(fy * 20 + fx);
                circle_pieces.insert(ty * 20 + tx);
            }
            else if (board[ty][tx].find("owner") != board[ty][tx].end())
            {
                square_pieces.erase(fy * 20 + fx);
                square_pieces.insert(ty * 20 + tx);
            }

            if (board[py][px].find("owner") != board[py][px].end() && board[py][px]["owner"][0] == 'c')
            {
                circle_pieces.erase(ty * 20 + tx);
                circle_pieces.insert(py * 20 + px);
            }
            else if (board[py][px].find("owner") != board[py][px].end())
            {
                square_pieces.erase(ty * 20 + tx);
                square_pieces.insert(py * 20 + px);
            }
            return;
        }
        else if (move.action[0] == 'f')
        {
            // Flip
            if (board[fy][fx].empty()) return;
            auto &cell = board[fy][fx];
            auto it_side = cell.find("side");
            if (it_side == cell.end()) return;

            if (it_side->second[0] == 's')
            {
                // stone -> river
                cell["side"] = "river";
                cell["orientation"] = move.orientation;
            }
            else
            {
                // river -> stone
                cell["side"] = "stone";
                cell["orientation"] = "";
            }
            return;
        }
        else if (move.action[0] == 'r') // rotate
        {
            if (board[fy][fx].empty()) return;
            auto it_ori = board[fy][fx].find("orientation");
            if (it_ori == board[fy][fx].end()) return;
            std::string current_orientation = it_ori->second;
            std::string new_orientation = (current_orientation[0] == 'h') ? "vertical" : "horizontal";
            board[fy][fx]["orientation"] = new_orientation;
            return;
        }

        // unknown action: do nothing
    }


    Move undo_move(
    std::vector<std::vector<std::map<std::string, std::string>>> &board,
    const Move &move, int rows, int cols, std::string original_orientation)
    {
        int fx = move.from[0], fy = move.from[1];
        int tx = move.to[0], ty = move.to[1];

        if (move.action[0] == 'm')
        {
            if (!in_bounds(fx, fy, rows, cols) || !in_bounds(tx, ty, rows, cols)) return {"x", {}, {}, {}, ""};
            auto piece = board[ty][tx];
            if (piece.empty()) return {"x", {}, {}, {}, ""};

            board[fy][fx].clear();
            board[fy][fx] = piece;
            board[ty][tx].clear();

            if (board[fy][fx].find("owner") != board[fy][fx].end() && board[fy][fx]["owner"][0] == 'c')
            {
                circle_pieces.erase(ty * 20 + tx);
                circle_pieces.insert(fy * 20 + fx);
            }
            else if (board[fy][fx].find("owner") != board[fy][fx].end())
            {
                square_pieces.erase(ty * 20 + tx);
                square_pieces.insert(fy * 20 + fx);
            }
            return {"move", {tx, ty}, {fx, fy}, {}, ""};
        }
        else if (move.action[0] == 'p')
        {
            int px = move.pushed_to[0], py = move.pushed_to[1];
            if (!in_bounds(fx, fy, rows, cols) || !in_bounds(tx, ty, rows, cols) || !in_bounds(px, py, rows, cols))
                return {"x", {}, {}, {}, ""};

            // copies for safety
            auto pusher_piece = board[ty][tx];
            auto pushed_piece = board[py][px];

            if (pusher_piece.empty() && pushed_piece.empty()) return {"x", {}, {}, {}, ""};

            // clear target cells then reassign (prevent partial overwrites)
            board[fy][fx].clear();
            board[ty][tx].clear();
            board[py][px].clear();

            // Move pushing piece back
            if (!pusher_piece.empty())
                board[fy][fx] = pusher_piece;

            // Move pushed piece back
            if (!pushed_piece.empty())
                board[ty][tx] = pushed_piece;

            // restore original pushed destination cleared
            // (py,px already cleared above)

            // revert river->stone if needed
            if (!board[fy][fx].empty() && board[fy][fx].find("side") != board[fy][fx].end() && board[fy][fx]["side"][0] == 's' && original_orientation != "")
            {
                board[fy][fx]["side"] = "river";
                board[fy][fx]["orientation"] = original_orientation;
            }

            // update sets defensively
            if (!board[fy][fx].empty() && board[fy][fx].find("owner") != board[fy][fx].end())
            {
                if (board[fy][fx]["owner"][0] == 'c')
                {
                    circle_pieces.insert(fy * 20 + fx);
                    circle_pieces.erase(ty * 20 + tx);
                }
                else
                {
                    square_pieces.insert(fy * 20 + fx);
                    square_pieces.erase(ty * 20 + tx);
                }
            }
            if (!board[ty][tx].empty() && board[ty][tx].find("owner") != board[ty][tx].end())
            {
                if (board[ty][tx]["owner"][0] == 'c')
                {
                    circle_pieces.erase(py * 20 + px);
                    circle_pieces.insert(ty * 20 + tx);
                }
                else
                {
                    square_pieces.erase(py * 20 + px);
                    square_pieces.insert(ty * 20 + tx);
                }
            }
            return {"push", {px, py}, {tx, ty}, {fx, fy}, ""};
        }
        else if (move.action[0] == 'f')
        {
            if (board[fy][fx].empty()) return {"x", {}, {}, {}, ""};
            // flip back
            if (board[fy][fx]["side"][0] == 's')
            {
                board[fy][fx]["side"] = "river";
                board[fy][fx]["orientation"] = original_orientation;
            }
            else
            {
                board[fy][fx]["side"] = "stone";
                board[fy][fx]["orientation"] = "";
            }
            return {"flip", {fx, fy}, {fx, fy}, {}, original_orientation};
        }
        else if (move.action[0] == 'r')
        {
            if (board[fy][fx].empty()) return {"x", {}, {}, {}, ""};
            board[fy][fx]["orientation"] = (board[fy][fx]["orientation"][0] == 'h') ? "vertical" : "horizontal";
            return {"rotate", {fx, fy}, {fx, fy}, {}, board[fy][fx]["orientation"]};
        }
        return {"x", {}, {}, {}, ""};
    }

    std::vector<Move> generate_all_moves(std::vector<std::vector<std::map<std::string, std::string>>> &board, int rows, int cols, const std::vector<int> &score_cols, std::string which_side)
    {
        std::vector<Move> moves;

        // Directions for movement
        std::vector<std::pair<int, int>> dirs = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

        // Iterate through all board positions
        for (auto &p : (which_side[0] == 'c' ? circle_pieces : square_pieces))
        {
            int y = p / 20;
            int x = p % 20;
            const auto &cell = board[y][x];
            if (cell.empty())
                continue;

            // Only consider pieces owned by this agent
            if (cell.at("owner")[0] != which_side[0])
                continue;

            std::string piece_type = cell.at("side");

            // dont generate moves for the two guarding cells
            if (which_side[0] == 'c' && y == 10 && (x == 3 || x == 8))
            {
                continue;
            }
            else if (which_side[0] == 's' && y == 2 && (x == 3 || x == 8))
            {
                continue;
            }

            if (x >= 4 && x <= 7)
            {
                if (which_side[0] == 's' && ((y == 3)||(y==10)))
                {
                    continue;
                }
                else if (which_side[0] == 'c' && ((y == 9) || (y==2)))
                {
                    continue;
                }
            }
            int use_river = 0;
         

            // ============ PUSH MOVES ============
            if (use_river == 0)
            {
                for (auto [dx, dy] : dirs)
                {

                    int nx = x + dx, ny = y + dy;
                    int px = x + 2 * dx, py = y + 2 * dy;

                    // Check bounds for both target and push destination
                    if (nx < 0 || ny < 0 || nx >= cols || ny >= rows)
                        continue;
                    if (px < 0 || py < 0 || px >= cols || py >= rows)
                        continue;

                    // Target must be occupied by a piece (any owner)
                    if (board[ny][nx].empty())
                        continue;

                    // Push destination must be empty
                    if (piece_type[0] == 's' && !board[py][px].empty())
                        continue;

                    if (is_opponent_score_cell(nx, ny, rows, cols, score_cols, which_side))
                        continue;
                    // Cannot push into opponent's scoring area
                    if (piece_type[0] == 's' && is_opponent_score_cell(px, py, rows, cols, score_cols, board[ny][nx].at("owner")))
                        continue;

                    const auto &target_piece = board[ny][nx];

                    if (piece_type[0] == 'r' && target_piece.at("side")[0] == 's')
                    {
                        // River can push stones, and pushed stone flows via river network
                        // RIVER FLOW DESTINATION PUSH RFDP
                        auto flow_destinations = get_river_flow_destinations_for_push(board, nx, ny, x, y, target_piece.at("owner"), rows, cols, score_cols);

                        for (auto dest : flow_destinations)
                        {
                            if (!is_opponent_score_cell(dest[0], dest[1], rows, cols, score_cols, which_side) && !is_opponent_score_cell(nx,ny,rows,cols,score_cols,which_side))
                            {
                                moves.push_back({"push", {x, y}, {nx, ny}, dest, ""});
                                // std::cout<<"push from "<<x<<" "<<y<<" , stone: "<<nx<<" "<<ny<<" to "<<dest[0]<<" "<<dest[1]<<std::endl<<std::endl;
                            }
                        }
                    }
                    else if (piece_type[0] == 's')
                    {
                        if (target_piece.at("side")[0] == 's' && !is_opponent_score_cell(nx, ny, rows, cols, score_cols, which_side) && !is_opponent_score_cell(px, py, rows, cols, score_cols, which_side))
                        {
                            // Stone can push any other stone
                            moves.push_back({"push", {x, y}, {nx, ny}, {px, py}, ""});
                            // std::cout<<"push from "<<x<<" "<<y<<" , stone: "<<nx<<" "<<ny<<" to "<<px<<" "<<py<<std::endl<<std::endl;
                        }
                    }
                    // Note: Rivers cannot push other rivers
                }
            }

            // ============ STONE FLIP MOVES ============
            if (use_river == 0)
            {
                if (piece_type[0] == 's')
                {
                    // Stone can flip to river with either orientation
                    // Need to check if resulting river flow is safe
                    for (const std::string &orientation : {"horizontal", "vertical"})
                    {
                        if (1)
                        {
                            moves.push_back({"flip", {x, y}, {x, y}, {}, orientation});
                            // std::cout<<"flip "<<x<<" "<<y<<std::endl<<std::endl;
                        }
                    }
                }
            }

            // ============ BASIC MOVES ============
            for (auto [dx, dy] : dirs)
            {
                int nx = x + dx, ny = y + dy;

                // Check bounds
                if (nx < 0 || nx >= cols || ny < 0 || ny >= rows)
                    continue;

                // Check if target is opponent's scoring area
                if (is_opponent_score_cell(nx, ny, rows, cols, score_cols, which_side))
                    continue;

                // Simple move to empty cell
                if (board[ny][nx].empty())
                {
                    moves.push_back({"move", {x, y}, {nx, ny}, {}, ""});
                    // std::cout<<std::endl<<"move "<<x<<' '<<y<<" to "<<nx<<" "<<ny<<std::endl<<std::endl;
                }
                // River flow moves
                else if (!board[ny][nx].empty() && board[ny][nx].at("side")[0] == 'r')
                {
                    auto flow_destinations = get_river_flow_destinations(board, nx, ny, x, y, rows, cols, score_cols);
                    for (auto dest : flow_destinations)
                    {
                        if (!is_opponent_score_cell(dest[0], dest[1], rows, cols, score_cols, which_side))
                        {
                            moves.push_back({"move", {x, y}, dest, {}, ""});
                            // std::cout<<"move "<<x<<' '<<y<<" to "<<dest[0]<<" "<<dest[1]<<std::endl<<std::endl;
                        }
                    }
                }
            }

            // ============ RIVER FLIP MOVES ============
            if (use_river == 0)
            {
                if (piece_type[0] == 'r')
                {
                    // River can always flip to stone
                    moves.push_back({"flip", {x, y}, {x, y}, {}, ""});
                    // std::cout<<"flip "<<x<<" "<<y<<std::endl<<std::endl;
                }

                // ============ ROTATE MOVES ============
                if (piece_type[0] == 'r')
                {
                    // Check if rotation is safe (doesn't allow flow into opponent score)
                    if (1)
                    {
                        moves.push_back({"rotate", {x, y}, {x, y}, {}, ""});
                        // std::cout<<"rotate "<<x<<" "<<y<<std::endl<<std::endl;
                    }
                }
            }
        }

        return moves;
    }

    double river_destinations_count(
        std::vector<std::vector<std::map<std::string, std::string>>> &board, int rx, int ry, std::string which_side)
    {
        int rows = board.size();
        int cols = board[0].size();

        double ans = 0.0;
        std::vector<std::vector<int>> visited(13, std::vector<int>(13, 0));
        std::queue<std::pair<int, int>> queue;
        std::vector<std::vector<int>> m(13, std::vector<int>(13, 0));
        if (which_side[0] == 's')
        {
            m[2][4] = 1;
            m[2][5] = 1;
            m[2][6] = 1;
            m[2][7] = 1;
        }
        else
        {
            m[10][4] = 1;
            m[10][5] = 1;
            m[10][6] = 1;
            m[10][7] = 1;
        }

        queue.push({rx, ry});

        while (!queue.empty())
        {
            auto [x, y] = queue.front();
            queue.pop();

            if (visited[x][y] == 1 || !in_bounds(x, y, rows, cols))
                continue;
            visited[x][y] = 1;

            if (board[y][x].empty() && m[y][x] == 0)
            {
                // Empty cell - potential destination
                if (which_side[0] == 'c' && y >= 1 && y <= 3)
                {
                    ans += 2.0;
                }
                else if (which_side[0] == 'c')
                {
                    ans += 1.0;
                }
                else if (which_side[0] == 's' && y >= 9 && y <= 11)
                {
                    ans += 2.0;
                }
                else
                {
                    ans += 1.0;
                }

                continue;
            }

            const auto &cell = board[y][x];
            if (cell.at("side")[0] != 'r')
                continue;

            // Get flow directions based on river orientation
            std::vector<std::pair<int, int>> flow_dirs;
            if (cell.at("orientation")[0] == 'h')
            {
                flow_dirs = {{1, 0}, {-1, 0}};
            }
            else
            {
                flow_dirs = {{0, 1}, {0, -1}};
            }

            // Follow river flow in both directions
            for (auto [dx, dy] : flow_dirs)
            {
                int nx = x + dx, ny = y + dy;
                while (in_bounds(nx, ny, rows, cols))
                {
                    if (board[ny][nx].empty() && m[ny][x] == 0)
                    {
                        if (which_side[0] == 'c' && y >= 1 && y <= 3)
                        {
                            ans += 2.0;
                        }
                        else if (which_side[0] == 'c')
                        {
                            ans += 1.0;
                        }
                        else if (which_side[0] == 's' && y >= 9 && y <= 11)
                        {
                            ans += 2.0;
                        }
                        else
                        {
                            ans += 1.0;
                        }

                        nx += dx;
                        ny += dy;
                        continue;
                    }

                    // If we hit another river, add it to queue for further exploration
                    if (board[ny][nx].at("side")[0] == 'r')
                    {
                        queue.push({nx, ny});
                        break;
                    }
                    break;
                }
            }
        }

        return ans;
    }

    double our_stones_in_scoring_area(std::vector<std::vector<std::map<std::string, std::string>>> &board, std::string which_side)
    {
        double ans = 0.0;

        if (which_side[0] == 'c')
        {
            std::vector<std::map<std::string, std::string>> pieces = {board[2][4], board[2][5], board[2][6], board[2][7]};
            for (auto &piece : pieces)
            {
                if (!piece.empty() && piece.at("owner")[0] == 'c')
                {
                    if (piece.at("side")[0] == 's')
                        ans += 2;
                    else if (piece.at("orientation")[0] == 'h')
                        ans += 2.5;
                    else
                        ans += 1;
                }
            }
        }
        else
        {
            std::vector<std::map<std::string, std::string>> pieces = {board[10][4], board[10][5], board[10][6], board[10][7]};
            for (auto &piece : pieces)
            {
                // WILL SEE WEIGHTS LATER

                if (!piece.empty() && piece.at("owner")[0] == 's')
                {
                    if (piece.at("side")[0] == 's')
                        ans += 2;
                    else if (piece.at("orientation")[0] == 'h')
                        ans += 2.5;
                    else
                        ans += 1;
                }
            }
        }

        return ans;
    }

    double our_stones_at_one_distance(std::vector<std::vector<std::map<std::string, std::string>>> &board, std::string which_side)
    {
        double ans = 0.0;

        if (which_side[0] == 'c')
        {
            std::vector<std::map<std::string, std::string>> pieces = {board[1][4], board[1][5], board[1][6], board[1][7], board[3][4], board[3][5], board[3][6], board[3][7], board[2][3], board[2][8]};
            for (auto &piece : pieces)
            {
                if (!piece.empty() && piece.at("owner")[0] == 'c')
                {
                    if (piece.at("side")[0] == 's')
                        ans += 2;
                    else
                        ans += 2.5;
                }
            }
        }

        else
        {
            std::vector<std::map<std::string, std::string>> pieces = {board[9][4], board[9][5], board[9][6], board[9][7], board[11][4], board[11][5], board[11][6], board[11][7], board[10][3], board[10][8]};
            for (auto &piece : pieces)
            {
                if (!piece.empty() && piece.at("owner")[0] == 's')
                {
                    if (piece.at("side")[0] == 's')
                        ans += 0.8;
                    else
                        ans += 1.0;
                }
            }
        }

        return ans;
    }

    double our_stones_at_two_distance(std::vector<std::vector<std::map<std::string, std::string>>> &board, std::string which_side)
    {
        double ans = 0;
        if (which_side[0] == 'c')
        {
            std::vector<std::map<std::string, std::string>> pieces = {board[0][4], board[0][5], board[0][6], board[0][7], board[4][4], board[4][5], board[4][6], board[4][7], board[2][2], board[2][9], board[1][3], board[1][8], board[3][3], board[3][8]};
            for (auto &piece : pieces)
            {
                if (!piece.empty() && piece.at("owner")[0] == 'c')
                {
                    if (piece.at("side")[0] == 's')
                        ans += 1.0;
                    else
                        ans += 0.8;
                }
            }
        }
        else
        {
            std::vector<std::map<std::string, std::string>> pieces = {board[8][4], board[8][5], board[8][6], board[8][7], board[12][4], board[12][5], board[12][6], board[12][7], board[10][2], board[10][9], board[9][3], board[9][8], board[11][3], board[11][8]};
            for (auto &piece : pieces)
            {
                if (!piece.empty() && piece.at("owner")[0] == 's')
                {
                    if (piece.at("side")[0] == 's')
                        ans += 1.0;
                    else
                        ans += 0.8;
                }
            }
        }
        return ans;
    }

    double is_stone_adjacent_to_river(std::vector<std::vector<std::map<std::string, std::string>>> &board, int x, int y, std::string which_side)
    {
        int rows = board.size();
        int cols = board[0].size();
        if (!board[x][y].empty() && board[x][y].at("owner") == which_side && board[x][y].at("side")[0] == 's')
        {
            if (x + 1 <= rows - 1 && !board[x + 1][y].empty() && board[x + 1][y].at("side")[0] == 'r')
                return 1;
            if (x - 1 >= 0 && !board[x - 1][y].empty() && board[x - 1][y].at("side")[0] == 'r')
                return 1;
            if (y + 1 <= cols - 1 && !board[x][y + 1].empty() && board[x][y + 1].at("side")[0] == 'r')
                return 1;
            if (y - 1 >= 0 && !board[x][y - 1].empty() && board[x][y - 1].at("side")[0] == 'r')
                return 1;
        }
        return 0;
    }

    double left_right_defense(std::vector<std::vector<std::map<std::string, std::string>>> &board, std::string which_side)
    {
        double ans = 0.0;
        if (which_side[0] == 'c')
        {
            auto &piece1 = board[10][3];
            if (!piece1.empty() && piece1.at("owner")[0] == 'c')
            {
                if (piece1.at("side")[0] == 's')
                {
                    ans += 1.0;
                }
                else if (piece1.at("side")[0] == 'r')
                {
                    if (piece1.at("orientation")[0] == 'v')
                    {
                        ans += 2.0;
                    }
                    else if (piece1.at("orientation")[0] == 'h')
                    {
                        ans += 0.5;
                    }
                }
            }
            auto &piece2 = board[10][8];
            if (!piece2.empty() && piece2.at("owner")[0] == 'c')
            {
                if (piece2.at("side")[0] == 's')
                {
                    ans += 1.0;
                }
                else if (piece2.at("side")[0] == 'r')
                {
                    if (piece2.at("orientation")[0] == 'v')
                    {
                        ans += 2.0;
                    }
                    else if (piece2.at("orientation")[0] == 'h')
                    {
                        ans += 0.5;
                    }
                }
            }
        }

        else if (which_side[0] == 's')
        {
            auto &piece1 = board[2][3];
            if (!piece1.empty() && piece1.at("owner")[0] == 's')
            {
                if (piece1.at("side")[0] == 's')
                {
                    ans += 1.0;
                }
                else if (piece1.at("side")[0] == 'r')
                {
                    if (piece1.at("orientation")[0] == 'v')
                    {
                        ans += 2.0;
                    }
                    else if (piece1.at("orientation")[0] == 'h')
                    {
                        ans += 0.5;
                    }
                }
            }
            auto &piece2 = board[2][8];
            if (!piece2.empty() && piece2.at("owner")[0] == 's')
            {
                if (piece2.at("side")[0] == 's')
                {
                    ans += 1.0;
                }
                else if (piece2.at("side")[0] == 'r')
                {
                    if (piece2.at("orientation")[0] == 'v')
                    {
                        ans += 2.0;
                    }
                    else if (piece2.at("orientation")[0] == 'h')
                    {
                        ans += 0.5;
                    }
                }
            }
        }
        return ans;
    }

    double up_down_defense(std::vector<std::vector<std::map<std::string, std::string>>> &board, std::string which_side)
    {
        double ans = 0.0;
        if (which_side[0] == 'c')
        {
            std::vector<std::map<std::string, std::string>> pieces = {board[9][4], board[9][5], board[9][6], board[9][7], board[11][4], board[11][5], board[11][6], board[11][7]};
            for (auto &piece : pieces)
            {
                if (!piece.empty() && piece.at("owner")[0] == 'c' && piece.at("side")[0] == 's')
                    ans += 1.0;
                if (!piece.empty() && piece.at("owner")[0] == 'c' && piece.at("side")[0] == 'r')
                {
                    if (piece.at("orientation")[0] == 'h')
                        ans += 2.0;
                    else
                        ans += 0.5;
                }
            }
        }
        else
        {
            std::vector<std::map<std::string, std::string>> pieces = {board[1][4], board[1][5], board[1][6], board[1][7], board[3][4], board[3][5], board[3][6], board[3][7]};
            for (auto &piece : pieces)
            {
                if (!piece.empty() && piece.at("owner")[0] == 's' && piece.at("side")[0] == 's')
                    ans += 1.0;
                if (!piece.empty() && piece.at("owner")[0] == 's' && piece.at("side")[0] == 'r')
                {
                    if (piece.at("orientation")[0] == 'h')
                        ans += 2.0;
                    else
                        ans += 0.5;
                }
            }
        }
        return ans;
    }

    double river_path(const std::vector<std::vector<std::map<std::string, std::string>>> &board, int x, int y, std::string which_side)
    {
        if (board[x][y].empty())
            return 0;
        double ans = 0.0;

        if (board[x][y].at("side")[0] == 'r')
        {
            if (board[x][y].at("orientation")[0] == 'h')
            {
                for (int j = std::min(y + 1, (int)board[0].size() - 1); j < (int)board[0].size(); j++)
                {
                    if (board[x][j].empty())
                        continue;
                    else
                    {
                        if (board[x][j].at("owner")[0] == 's')
                            break;
                        else if (board[x][j].at("orientation")[0] == 'h')
                            ans += 0.2;
                        else
                            ans += 1.0;
                    }
                }
                for (int j = std::max(y - 1, 0); j >= 0; j--)
                {
                    if (board[x][j].empty())
                        continue;
                    else
                    {
                        if (board[x][j].at("owner")[0] == 's')
                            break;
                        else if (board[x][j].at("orientation")[0] == 'h')
                            ans += 0.2;
                        else
                            ans += 1.0;
                    }
                }
            }

            else
            {
                for (int i = std::min(x + 1, (int)board.size() - 1); i < (int)board.size(); i++)
                {
                    if (board[i][y].empty())
                        continue;
                    else
                    {
                        if (board[i][y].at("side")[0] == 's')
                            break;
                        else if (board[i][y].at("orientation")[0] == 'v')
                            ans += 0.2;
                        else
                            ans += 1.0;
                    }
                }
                for (int i = std::max(x - 1, 0); i >= 0; i--)
                {
                    if (board[i][y].empty())
                        continue;
                    else  
                    {
                        if (board[i][y].at("side")[0] == 's')
                            break;
                        else if (board[i][y].at("orientation")[0] == 'v')
                            ans += 0.2;
                        else
                            ans += 1.0;
                    }
                }
            }
        }
        return ans;
    }


    double vertical_river_prohibit(std::vector<std::vector<std::map<std::string, std::string>>> &board,std::string which_side){
        double ans=0.0;
        if(which_side[0]=='c'){
            std::vector<std::map<std::string, std::string>> pieces={board[9][3],board[9][4],board[9][5],board[9][6],board[9][7],board[9][8]};
            for(int i=0;i<6;i++){
                auto curcell=board[9][3+i];
                if(!board[9][3+i].empty() && board[9][3+i].at("owner")[0]=='c'){
                    auto left=board[9][2+i];
                    auto up=board[8][3+i];
                    auto right=board[9][4+i];
                    if((left.empty() || right.empty()) && (!up.empty()) && (!(up.at("owner")[0]=='c'))){
                        if(curcell.at("side")[0]=='r' && curcell.at("orientation")[0]=='v')ans-=0.7;
                        if(curcell.at("side")[0]=='r' && curcell.at("orientation")[0]=='h')ans+=0.0;
                    }
                    else if((!left.empty()) && (!right.empty()) && (!up.empty()) && left.at("owner")[0]=='c' && right.at("owner")[0]=='c' && up.at("owner")[0]=='c'){
                        if(curcell.at("side")[0]=='r' && curcell.at("orientation")[0]=='h')ans+=0.0;
                        if(curcell.at("side")[0]=='r' && curcell.at("orientation")[0]=='v')ans-=0.5;
                    }
                    else if(left.empty() && right.empty() && up.empty()){
                        if(curcell.at("side")[0]=='r' && curcell.at("orientation")[0]=='v')ans-=1;
                        if(curcell.at("side")[0]=='r' && curcell.at("orientation")[0]=='h')ans+=0;
                    }
                    else if(up.empty() && (((!left.empty()) && left.at("owner")[0]=='c')||((!right.empty()) && right.at("owner")[0]=='c'))){
                        if(curcell.at("side")[0]=='r' && curcell.at("orientation")[0]=='v')ans-=1;
                        if(curcell.at("side")[0]=='r' && curcell.at("orientation")[0]=='h')ans+=0.0;
                    }

                }
            }


        }

        else{
            std::vector<std::map<std::string, std::string>> pieces={board[3][3],board[3][4],board[3][5],board[3][6],board[3][7],board[3][8]};
            for(int i=0;i<6;i++){
                auto curcell=board[3][3+i];
                if(!board[3][3+i].empty() && board[3][3+i].at("owner")[0]=='c'){
                    auto left=board[3][2+i];
                    auto up=board[4][3+i];
                    auto right=board[3][4+i];
                    if((left.empty() || right.empty()) && (!up.empty()) && (!(up.at("owner")[0]=='c'))){
                        if(curcell.at("side")[0]=='r' && curcell.at("orientation")[0]=='v')ans-=0.7;
                        if(curcell.at("side")[0]=='r' && curcell.at("orientation")[0]=='h')ans+=0.0;
                    }
                    else if((!left.empty()) && (!right.empty()) && (!up.empty()) && left.at("owner")[0]=='c' && right.at("owner")[0]=='c' && up.at("owner")[0]=='c'){
                        if(curcell.at("side")[0]=='r' && curcell.at("orientation")[0]=='h')ans+=0.0;
                        if(curcell.at("side")[0]=='r' && curcell.at("orientation")[0]=='v')ans-=0.5;
                    }
                    else if(left.empty() && right.empty() && up.empty()){
                        if(curcell.at("side")[0]=='r' && curcell.at("orientation")[0]=='v')ans-=1;
                        if(curcell.at("side")[0]=='r' && curcell.at("orientation")[0]=='h')ans+=0.0;
                    }
                    else if(up.empty() && (((!left.empty()) && left.at("owner")[0]=='c')||((!right.empty()) && right.at("owner")[0]=='c'))){
                        if(curcell.at("side")[0]=='r' && curcell.at("orientation")[0]=='v')ans-=1;
                        if(curcell.at("side")[0]=='r' && curcell.at("orientation")[0]=='h')ans+=0.0;
                    }

                }
            }

        }
        return ans;
    }


    double eval(std::vector<std::vector<std::map<std::string, std::string>>> &board, std::string which_side)
    {
        double w1 = 50000; // for our stones in scoring area
        double w2 = 9000; // for our stones at one distance from scoring area
        double w3 = 3000; // for our stones at two distance from scoring area
        double w4 = 450;  // for stone adjacent to river
        double w5 = 450;  // for left right defense
        double w6 = 440;  // for up down defense
        double w7 = 200;  // for two rivers in one line without barrier
        double w8 = 350;  // river destinations count in board;

        double ans = 0;
        ans += w1 * our_stones_in_scoring_area(board, which_side);
        ans += w2 * our_stones_at_one_distance(board, which_side);
        ans += w3 * our_stones_at_two_distance(board, which_side);
        ans += w7 * vertical_river_prohibit(board, which_side);
        // ans+=w5*left_right_defense(board,which_side);
        // ans+=w6*up_down_defense(board,which_side);

        //// use map here also
        for (auto p : (which_side[0] == 'c' ? circle_pieces : square_pieces))
        {
            int i = p % 20;
            int j = p / 20;
            // ans+= w4*is_stone_adjacent_to_river(board,j,i,which_side);
            // ans+= w7*(board,j,i,which_side);

            // check
            if (which_side[0] == 'c')
            {
                ans += position_weight[j][std::min(i, 11 - i)];
            }
            else
            {
                ans += position_weight[12 - j][std::min(i, 11 - i)];
            }
        }

        return ans;
    }

    std::pair<double, Move> alphabeta(
        std::vector<std::vector<std::map<std::string, std::string>>> &board,
        int depth,
        double alpha = -std::numeric_limits<double>::infinity(),
        double beta = std::numeric_limits<double>::infinity(), int rows = 0, int cols = 0, const std::vector<int> &score_cols = {},
        bool maximise = true, std::string which_side = "square")
    {
        bool circle_check_in_score_cell = (!board[2][4].empty() && board[2][4].at("owner")[0] == 'c' && board[2][4].at("side")[0] == 's') &&
                                          (!board[2][5].empty() && board[2][5].at("owner")[0] == 'c' && board[2][5].at("side")[0] == 's') &&
                                          (!board[2][6].empty() && board[2][6].at("owner")[0] == 'c' && board[2][6].at("side")[0] == 's') &&
                                          (!board[2][7].empty() && board[2][7].at("owner")[0] == 'c' && board[2][7].at("side")[0] == 's');
        bool square_check_in_score_cell = (!board[10][4].empty() && board[10][4].at("owner")[0] == 's' && board[10][4].at("side")[0] == 's') &&
                                          (!board[10][5].empty() && board[10][5].at("owner")[0] == 's' && board[10][5].at("side")[0] == 's') &&
                                          (!board[10][6].empty() && board[10][6].at("owner")[0] == 's' && board[10][6].at("side")[0] == 's') &&
                                          (!board[10][7].empty() && board[10][7].at("owner")[0] == 's' && board[10][7].at("side")[0] == 's');
        if (depth == 0 || (circle_check_in_score_cell) || (square_check_in_score_cell))
        {
            return {eval(board, side), Move()};
        }

        std::string opposite_side = (which_side[0] == 'c') ? "square" : "circle";

        std::vector<Move> moves = generate_all_moves(board, rows, cols, score_cols, which_side);
        if(depth==SEARCH_DEPTH){
            std::cout<<"Generated "<<moves.size()<<" moves for side "<<which_side<<std::endl;
        }
        if (maximise)
        {
            double best_val = -std::numeric_limits<double>::infinity();
            Move best_move;
            for (const auto &m : moves)
            {
                if (depth == 3 && m.action == last_move.action && m.from == last_move.from && m.to == last_move.to && m.pushed_to == last_move.pushed_to && m.orientation == last_move.orientation)
                {
                    continue;
                }
                if(depth == 3 && m.action == play.action && m.from == play.from && m.to == play.to && m.pushed_to == play.pushed_to && m.orientation == play.orientation)
                {
                    continue;
                }
                if(depth == 3 && m.from == prev_move.from && m.to == prev_move.to && m.pushed_to == prev_move.pushed_to && prev_move.action == "flip" && m.action[0] == 'r')
                {
                    continue;
                }
                std::string original_orientation = "";
                if (!board[m.from[1]][m.from[0]].empty() && board[m.from[1]][m.from[0]].at("side")[0] == 'r')
                {
                    original_orientation = board[m.from[1]][m.from[0]].at("orientation");
                }
                apply_move(board, m, rows, cols);
                double val = alphabeta(board, depth - 1, alpha, beta, rows, cols, score_cols, false, opposite_side).first;
                undo_move(board, m, rows, cols, original_orientation);
                if (val > best_val)
                {
                    best_val = val;
                    best_move = m;
                }
                alpha = std::max(alpha, best_val);
                if (alpha >= beta)
                    break;
            }
            return {best_val, best_move};
        }
        else
        {
            double best_val = std::numeric_limits<double>::infinity();
            Move best_move;
            for (const auto &m : moves)
            {
                std::string original_orientation = "";
                if (!board[m.from[1]][m.from[0]].empty() && board[m.from[1]][m.from[0]].at("side")[0] == 'r')
                {
                    original_orientation = board[m.from[1]][m.from[0]].at("orientation");
                }
                apply_move(board, m, rows, cols);
                double val = alphabeta(board, depth - 1, alpha, beta, rows, cols, score_cols, true, opposite_side).first;
                undo_move(board, m, rows, cols, original_orientation);
                if (val < best_val)
                {
                    best_val = val;
                    best_move = m;
                }
                beta = std::min(beta, best_val);
                if (alpha >= beta)
                    break;
            }
            return {best_val, best_move};
        }
    }

private:
    std::string side;
    std::random_device rd;
    std::mt19937 gen;
    Move last_move;
    Move prev_move;
    Move prev_to_prev_move;
    std::unordered_set<int> circle_pieces;
    std::unordered_set<int> square_pieces;
    int moves;
    int SEARCH_DEPTH = 3;
    Move play;
    std::vector<std::vector<double>> position_weight;
};

// ---- PyBind11 bindings ----
PYBIND11_MODULE(student_agent_module, m)
{
    py::class_<Move>(m, "Move", py::module_local())
        .def(py::init<>())
        .def_readonly("action", &Move::action)
        .def_readonly("from_pos", &Move::from)
        .def_readonly("to_pos", &Move::to)
        .def_readonly("pushed_to", &Move::pushed_to)
        .def_readonly("orientation", &Move::orientation);

    py::class_<StudentAgent>(m, "StudentAgent", py::module_local())
        .def(py::init<std::string>())
        .def("choose", &StudentAgent::choose);
}