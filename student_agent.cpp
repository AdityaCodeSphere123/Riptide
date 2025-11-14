#include "student_agent.hpp"


std::vector<std::pair<int, int>> get_opponent_scoring_coordinates(
    OWNER perspective_player, 
    int board_height, 
    int board_width, // Unused, but kept for API consistency
    const std::vector<int>& scoring_column_indices
) {
    // Determine the opponent's scoring row Y-coordinate
    std::vector<std::pair<int, int>> coordinate_list;

    const int target_row_y = (perspective_player == OWNER::CIRCLE) ? bottom_score_row(board_height) : top_score_row();

    coordinate_list.reserve(scoring_column_indices.size());

    auto it = scoring_column_indices.begin();
    while (it != scoring_column_indices.end()) {
        const int column_x = *it;
        
        coordinate_list.emplace_back(column_x, target_row_y);
        ++it;
    }
    
    return coordinate_list;
}

bool is_opponent_scoring_cell(
    OWNER perspective_player,
    int check_x, 
    int check_y,  
    int board_height, 
    int board_width, 
    const std::vector<int>& scoring_column_indices
) {
    const int opponent_row_y = (perspective_player == OWNER::SQUARE) ? 
                               top_score_row() : bottom_score_row(board_height);

    if (check_y != opponent_row_y) {
        return false;
    }

    bool column_found = false;
    auto it = scoring_column_indices.begin();
    while (it != scoring_column_indices.end()) {
        if (*it == check_x) {
            column_found = true;
            break; // Found a match, no need to search further
        }
        ++it;
    }
    
    return column_found;
}

int tally_scored_stones(
    const CellMap& current_board_state, 
    OWNER target_player, 
    int board_height, 
    int board_width, // Unused, but kept for API consistency
    const std::vector<int>& scoring_column_indices
) {
    int stone_tally = 0;
    
    // Determine the Y-range for this player's scoring area
    // (Square scores at Bottom, Circle scores at Top)
    const int scan_row_start = (target_player == OWNER::SQUARE) ? bottom_score_row(board_height) : 0;
    const int scan_row_end = (target_player == OWNER::SQUARE) ? board_height - 1 : top_score_row();

    // Replaced outer 'for' loop with a 'while' loop
    int current_row = scan_row_start;
    while (current_row <= scan_row_end) {
        
        // Replaced inner range-based 'for' loop with an iterator-based 'while' loop
        auto col_it = scoring_column_indices.begin();
        while (col_it != scoring_column_indices.end()) {
            const int current_col = *col_it;
            
            const auto& current_cell = current_board_state[current_row][current_col];
            
            // Check if the cell contains the target player's stone
            if (!current_cell.isEmpty() && current_cell.player == target_player && current_cell.side == FACE::STONE) {
                stone_tally++;
            }
            ++col_it;
        }
        ++current_row;
    }
    
    return stone_tally;
}


CellMap convert_pyboard_to_fastboard(const Board& source_board_data, int board_height, int board_width) {
    // Initialize the native C++ board representation with default (empty) Pieces.
    CellMap converted_board(board_height, std::vector<Piece>(board_width));
    
    int row_idx = 0;
    while (row_idx < board_height) {
        int col_idx = 0;
        while (col_idx < board_width) {
            // Get the map<string, string> for the current cell from the Python board
            const auto& py_cell_map = source_board_data[row_idx][col_idx];
            
            // If the map is empty, the cell is empty. Skip it.
            if (py_cell_map.empty()) {
                ++col_idx; // Move to the next column
                continue; 
            }
            
            // Get a direct reference to the Piece we are about to modify
            Piece& native_piece = converted_board[row_idx][col_idx];
            
            // Extract data from the map. Using .at() will throw an exception
            // if the key is missing, which is good for debugging.
            const auto& owner_str = py_cell_map.at("owner");
            const auto& side_str = py_cell_map.at("side");
            
            native_piece.player = playerFromStr(owner_str);
            
            if (side_str == "river") {
                const auto& orientation_str = py_cell_map.at("orientation");
                native_piece.side = FACE::RIVER;
                native_piece.orientation = (orientation_str == "horizontal") ? 
                                           ORIENTATION::HORIZONTAL : ORIENTATION::VERTICAL;
            } else {
                native_piece.side = FACE::STONE;
                native_piece.orientation = ORIENTATION::NONE;
            }
            
            ++col_idx; // Move to the next column
        }
        ++row_idx; // Move to the next row
    }
    return converted_board;
}

static const std::array<int, 11> distancePowerMap = {
    1,    // Index 0
    3,    // Index 1
    8,    // Index 2
    20,   // Index 3
    50,   // Index 4
    250,  // Index 5
    500,  // Index 6
    2000, // Index 7
    4000, // Index 8
    6000, // Index 9
    12900 // Index 10
};


int FrontWay::eval_front_piece(const CellMap& current_board_state, OWNER evaluating_player, int board_height, int board_width, const std::vector<int>& scoring_column_indices, double weight_friendly, double weight_opponent) const {
    std::vector<int> friendly_proximity_scores;
    friendly_proximity_scores.reserve(32); // Reserve space to avoid reallocations
    std::vector<int> opponent_proximity_scores;
    opponent_proximity_scores.reserve(32); // Reserve space to avoid reallocations

    // --- : Calculate board-size-dependent variables ONCE ---
    // This value is constant for the entire loop.
    int max_distance_cap = 6; // Default for small (13x12)
    if (board_height >= 17) {
        max_distance_cap = 10; // for large (17x16)
    } else if (board_height >= 15) {
        max_distance_cap = 8; //  for medium (15x14)
    }
    // --- End Optimization ---

    int row_idx = 0;
    while (row_idx < board_height) {
        int col_idx = 0;
        while (col_idx < board_width) {
            const auto& current_piece = current_board_state[row_idx][col_idx];
            
            // Skip empty cells
            if (current_piece.isEmpty()) {
                ++col_idx;
                continue;
            }
            
            const OWNER current_piece_owner = current_piece.player;
            
            // Calculate distance and clamp it to the [0, max_distance_cap] range
            const int clamped_distance = std::clamp(
                distance_to_own_scoring_area(col_idx, row_idx, current_piece_owner, board_height, board_width, scoring_column_indices), 
                0, 
                max_distance_cap
            );
            
            // The proximity score is the inverse of the clamped distance
            const int proximity_score = max_distance_cap - clamped_distance;
            
            // Add the score to the correct vector
            if (current_piece_owner == evaluating_player) {
                friendly_proximity_scores.push_back(proximity_score);
            } else {
                opponent_proximity_scores.push_back(proximity_score);
            }
            ++col_idx;
        }
        ++row_idx;
    }
    
    // The number of pieces to sum up is based on the scoring area width
    const int piece_count_to_sum = scoring_column_indices.size();
   
    
    const int friendly_sort_limit = std::min((int)friendly_proximity_scores.size(), piece_count_to_sum);
    if (friendly_sort_limit > 0) {
        std::partial_sort(friendly_proximity_scores.begin(), 
                          friendly_proximity_scores.begin() + friendly_sort_limit, 
                          friendly_proximity_scores.end(), 
                          std::greater<int>());
    }
    
    const int opponent_sort_limit = std::min((int)opponent_proximity_scores.size(), piece_count_to_sum);
    if (opponent_sort_limit > 0) {
        std::partial_sort(opponent_proximity_scores.begin(), 
                          opponent_proximity_scores.begin() + opponent_sort_limit, 
                          opponent_proximity_scores.end(), 
                          std::greater<int>());
    }
    // --- End Optimization ---
    
    int total_friendly_score = 0;
    int total_opponent_score = 0;
    
    // Sum the scores for the friendly player, using the faster std::array for lookup
    int idx = 0;
    while (idx < friendly_sort_limit) {
        // Use O(1) array lookup
        total_friendly_score += distancePowerMap[friendly_proximity_scores[idx]];
        ++idx;
    }
    
    idx = 0; // Reset index for the next loop
    
    // Sum the scores for the opponent player
    while (idx < opponent_sort_limit) {
        // Use O(1) array lookup
        total_opponent_score += distancePowerMap[opponent_proximity_scores[idx]];
        ++idx;
    }
    
    // Return the final weighted score
    return static_cast<int>(weight_friendly * total_friendly_score + weight_opponent * total_opponent_score);
}


// ---- [REFACTORED] IMPLEMENTATION of Distance Histogram ----
std::array<int, 9> FrontWay::get_distance_histogram(const CellMap& current_board_state, OWNER target_player, int board_height, int board_width, const std::vector<int>& scoring_column_indices) const {
    std::array<int, 9> distance_buckets{}; // Zero-initialized
    
    int row_idx = 0;
    while (row_idx < board_height) {
        int col_idx = 0;
        while (col_idx < board_width) {
            const auto& current_piece = current_board_state[row_idx][col_idx];
            
            // Only count *this player's* stones
            if (current_piece.isEmpty() || current_piece.player != target_player || current_piece.side != FACE::STONE) {
                ++col_idx;
                continue;
            }

            // Get distance to this player's scoring area
            int distance_from_score_area = distance_to_own_scoring_area(col_idx, row_idx, target_player, board_height, board_width, scoring_column_indices);
            
            // --- Optimization: Use std::clamp ---
            // Clamp distance to fit in the 0-8 buckets
            distance_from_score_area = std::clamp(distance_from_score_area, 0, 8);
            
            distance_buckets[distance_from_score_area]++;

            ++col_idx;
        }
        ++row_idx;
    }
    return distance_buckets;
}

// ---- [REFACTORED] IMPLEMENTATION OF BackWay ----

int BackWay::penalty_for_blocked_score_zone(const CellMap& current_board_state, OWNER current_player, int board_height, int board_width, const std::vector<int>& scoring_column_indices) const {
    int total_penalty = 0;
    
    // Get the coordinates for the current player's own scoring area
    auto own_scoring_cells = get_opponent_scoring_coordinates(opponent(current_player), board_height, board_width, scoring_column_indices);

    // Replaced range-based 'for' with iterator 'while' loop
    auto coord_iterator = own_scoring_cells.begin();
    while (coord_iterator != own_scoring_cells.end()) {
        const auto& coordinate_pair = *coord_iterator;
        const int col_x = coordinate_pair.first;
        const int row_y = coordinate_pair.second;
        
        const auto& piece_in_scoring_cell = current_board_state[row_y][col_x];
        
        // Penalize if the player has a RIVER in their own scoring area
        if (!piece_in_scoring_cell.isEmpty() && piece_in_scoring_cell.player == current_player && piece_in_scoring_cell.side == FACE::RIVER) {
            total_penalty -= 10000;
        }
        
        ++coord_iterator;
    }
    return total_penalty;
}

// ---- [REFACTORED] IMPLEMENTATION of Doorstep Threat ----
int BackWay::evaluate_opponent_doorstep_threat(const CellMap& current_board_state, OWNER current_player, int board_height, int board_width, const std::vector<int>& scoring_column_indices) const {
    const OWNER opp_player_id = opponent(current_player);
    
    // 1. Find the opponent's scoring row and the "threat" row right in front of it
    const int opponent_scoring_row_y = (opp_player_id == OWNER::SQUARE) ? bottom_score_row(board_height) : top_score_row();
    const int threat_row_y = (opp_player_id == OWNER::SQUARE) ? opponent_scoring_row_y - 1 : opponent_scoring_row_y + 1;

    // Ensure threat_row is valid
    if (!within_board_limits(0, threat_row_y, board_height, board_width)) {
        return 0; // Threat row is off the board, no threat possible
    }

    double cumulative_penalty = 0.0;
    const double THREAT_WEIGHT = -30000.0; 

    // 2. Check every column in the scoring area
    // Replaced range-based 'for' with iterator 'while' loop
    auto col_iterator = scoring_column_indices.begin();
    while (col_iterator != scoring_column_indices.end()) {
        const int column_x = *col_iterator;
        
        // 3. Is there an opponent stone in the threat row?
        const auto& piece_on_threat_row = current_board_state[threat_row_y][column_x];
        if (piece_on_threat_row.isEmpty() || piece_on_threat_row.player != opp_player_id || piece_on_threat_row.side != FACE::STONE) {
            ++col_iterator;
            continue; // Not an opponent stone, no threat from this cell
        }

        // 4. OK, there's an opponent stone. Can it score next turn?
        // It can score if the destination cell (on the score line) is
        // either (A) Empty, or (B) Occupied by *our* stone (which it can push).
        const auto& piece_on_scoring_row = current_board_state[opponent_scoring_row_y][column_x];

        if (piece_on_scoring_row.isEmpty() || (piece_on_scoring_row.player == current_player && piece_on_scoring_row.side == FACE::STONE)) {
            // THREAT DETECTED. Apply penalty.
            cumulative_penalty += THREAT_WEIGHT;
        }
        
        ++col_iterator;
    }
    
    return static_cast<int>(cumulative_penalty);
}

// ---- [REFACTORED & OPTIMIZED] IMPLEMENTATION of River Network Scoring Threat ----
int BackWay::evaluate_river_network_scoring_threat(const CellMap& current_board_state, OWNER current_player, int board_height, int board_width, const std::vector<int>& scoring_column_indices) const {
    const OWNER opp_player_id = opponent(current_player);
    const int opponent_scoring_row_y = (opp_player_id == OWNER::SQUARE) ? bottom_score_row(board_height) : top_score_row();
    
    double cumulative_penalty = 0.0;
    const double THREAT_WEIGHT = -100000.0; // MASSIVE penalty
    
    // --- Optimization: Create a set for O(1) average lookup ---
    // Replaces std::find (O(N)) inside the loop
    const std::unordered_set<int> scoring_column_set(scoring_column_indices.begin(), scoring_column_indices.end());
    // --- End Optimization ---

    // Define adjacent directions
    static const std::array<std::pair<int, int>, 4> ADJACENT_OFFSETS = {{{0, 1}, {0, -1}, {1, 0}, {-1, 0}}};
    
    // Check all opponent stones on the board
    int row_idx = 0;
    while (row_idx < board_height) {
        int col_idx = 0;
        while (col_idx < board_width) {
            const auto& current_piece = current_board_state[row_idx][col_idx];
            
            // Only check opponent stones
            if (current_piece.isEmpty() || current_piece.player != opp_player_id || current_piece.side != FACE::STONE) {
                ++col_idx;
                continue;
            }
            
            // Check if there's a river adjacent to this stone
            bool threat_found_for_this_stone = false;
            
            // Replaced range-based 'for' with iterator 'while' loop
            auto offset_iterator = ADJACENT_OFFSETS.begin();
            while (offset_iterator != ADJACENT_OFFSETS.end()) {
                const int offset_x = offset_iterator->first;
                const int offset_y = offset_iterator->second;
                
                int adj_cell_x = col_idx + offset_x;
                int adj_cell_y = row_idx + offset_y;
                
                if (!within_board_limits(adj_cell_x, adj_cell_y, board_height, board_width)) {
                    ++offset_iterator;
                    continue;
                }
                
                const auto& adjacent_piece = current_board_state[adj_cell_y][adj_cell_x];
                
                // Found an adjacent river - check if it can flow to opponent's scoring area
                if (!adjacent_piece.isEmpty() && adjacent_piece.side == FACE::RIVER) {
                    // Simulate river flow from this position
                    auto reachable_cells = MoveGenerator::explore_river_network(
                        current_board_state, adj_cell_x, adj_cell_y, col_idx, row_idx, opp_player_id, board_height, board_width, scoring_column_indices, false
                    );
                    
                    // Check if any destination is in the opponent's scoring area
                    // Replaced range-based 'for' with iterator 'while' loop
                    auto dest_iterator = reachable_cells.begin();
                    while (dest_iterator != reachable_cells.end()) {
                        const auto& destination_coord = *dest_iterator;
                        int dest_col = destination_coord[0];
                        int dest_row = destination_coord[1];
                        
                        // Is this destination in the opponent's scoring row?
                        if (dest_row == opponent_scoring_row_y) {
                            
                            // --- Optimization: Use O(1) set lookup ---
                            bool is_valid_scoring_column = (scoring_column_set.count(dest_col) > 0);
                            
                            if (is_valid_scoring_column) {
                                // Check if the scoring cell is empty or occupied by our stone (can be pushed)
                                const auto& piece_in_scoring_cell = current_board_state[dest_row][dest_col];
                                if (piece_in_scoring_cell.isEmpty() || (piece_in_scoring_cell.player == current_player && piece_in_scoring_cell.side == FACE::STONE)) {
                                    // CRITICAL THREAT: Opponent can score via river network!
                                    cumulative_penalty += THREAT_WEIGHT;
                                    threat_found_for_this_stone = true; // Set flag
                                    break; // Break from destination_coord loop
                                }
                            }
                        }
                        ++dest_iterator;
                    }
                }
                
                if (threat_found_for_this_stone) {
                    break; // Break from offset_iterator loop
                }
                
                ++offset_iterator;
            }
            // The 'goto' is no longer needed
            
            ++col_idx;
        }
        ++row_idx;
    }
    
    return static_cast<int>(cumulative_penalty);
}

// ---- IMPLEMENTATION OF RiverNetworkManager ----
std::array<int, 3> RiverNetworkManager::count_vertical_feeder_obstacles(const CellMap& board, OWNER player, int rows, int cols) const {
    std::array<int, 3> cnt{0, 0, 0};
    
    // 1. Get the target scoring row for this player
    // (Square scores at bottom, Circle scores at top)
    const int targetRow = (player == OWNER::SQUARE) ? bottom_score_row(rows) : top_score_row();

    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            const auto& p = board[y][x];
            
            // 2. Find one of our vertical rivers
            if (p.isEmpty() || p.player != player || p.side != FACE::RIVER || p.orientation != ORIENTATION::VERTICAL) {
                continue;
            }

            // 3. Count obstacles between here and the target row
            int ob = 0;
            int y0 = std::min(y, targetRow);
            int y1 = std::max(y, targetRow);

            for (int yy = y0; yy <= y1; ++yy) {
                if (yy == y) continue; // Skip the river's own square
                
                const auto& cell = board[yy][x];
                if (cell.isEmpty()) continue;

                // An obstacle is ANY stone or ANY horizontal river
                if (cell.side == FACE::STONE || cell.orientation == ORIENTATION::HORIZONTAL) {
                    ob++;
                }
            }

            // 4. Bucket the result
            if (ob >= 2) {
                cnt[2]++;
            } else {
                cnt[ob]++;
            }
        }
    }
    return cnt;
}


// int RiverNetworkManager::evaluate_river_system_potential(const CellMap& board, OWNER player, int rows, int cols, const std::vector<int>& score_cols, double friendly_weight, double opponent_weight) const {
//     int friendly_score_component = 0;
//     int opponent_score_component = 0;
//     const OWNER opponent_player = opponent(player);

//     for (int y = 0; y < rows; ++y) {
//         for (int x = 0; x < cols; ++x) {
//             const auto& cell = board[y][x];
//             if (cell.isEmpty() || cell.side != FACE::RIVER) continue;

//             int friendly_stones_near = 0;
//             int opponent_stones_near = 0;
//             std::pair<int, int> friendly_stone_pos = {-1, -1};
//             std::pair<int, int> opponent_stone_pos = {-1, -1};
            
//             for (const auto& [dx, dy] : {std::pair{1,0}, {-1,0}, {0,1}, {0,-1}}) {
//                 const int adj_x = x + dx;
//                 const int adj_y = y + dy;
                
//                 if (!within_board_limits(adj_x, adj_y, rows, cols)) continue;
//                 if (is_player_scoring_slot(x, y, player, rows, cols, score_cols) || is_opponent_scoring_cell(player,x, y, rows, cols, score_cols)) continue;
                
//                 const auto& adj_cell = board[adj_y][adj_x];
//                 if (adj_cell.isEmpty() || is_player_scoring_slot(adj_x, adj_y, player, rows, cols, score_cols) || is_opponent_scoring_cell(player, adj_x, adj_y, rows, cols, score_cols)) continue;
                
//                 if (adj_cell.player == player) {
//                     friendly_stones_near++;
//                     if (friendly_stone_pos.first == -1) friendly_stone_pos = {adj_x, adj_y};
//                 } else {
//                     opponent_stones_near++;
//                     if (opponent_stone_pos.first == -1) opponent_stone_pos = {adj_x, adj_y};
//                 }
//             }
            
//             int max_river_distance = 4; // Default for small
//             if (rows >= 17) {
//                 max_river_distance = 10; // e.g., for large
//             } else if (rows >= 15) {
//                 max_river_distance = 8; // e.g., for medium
//             }
//             if (friendly_stones_near > 0) {
//                 const auto destinations = try_river_flow_path(board, x, y, friendly_stone_pos.first, friendly_stone_pos.second, player, rows, cols, score_cols);
//                 int best_potential_score = 0;
//                 for (const auto& dest : destinations) {
//                     const int distance = std::clamp(distance_to_own_scoring_area(dest[0], dest[1], player, rows, cols, score_cols), 0, max_river_distance);
//                     best_potential_score = std::max(best_potential_score, max_river_distance - distance);
//                 }
//                 friendly_score_component += best_potential_score * friendly_stones_near;
//             }
            
//             if (opponent_stones_near > 0) {
//                 const auto opp_destinations = try_river_flow_path(board, x, y, opponent_stone_pos.first, opponent_stone_pos.second, opponent_player, rows, cols, score_cols);
//                 int best_opp_potential_score = 0;
//                 for (const auto& dest : opp_destinations) {
//                     const int distance = std::clamp(distance_to_own_scoring_area(dest[0], dest[1], opponent_player, rows, cols, score_cols), 0, max_river_distance);
//                     best_opp_potential_score = std::max(best_opp_potential_score, max_river_distance - distance);
//                 }
//                 opponent_score_component += best_opp_potential_score * opponent_stones_near;
//             }
//         }
//     }
//     return static_cast<int>(friendly_weight * friendly_score_component + opponent_weight * opponent_score_component);
// }

int RiverNetworkManager::evaluate_river_system_potential(
    const CellMap& current_board_state, 
    OWNER evaluating_player, 
    int board_height, 
    int board_width, 
    const std::vector<int>& scoring_column_indices, 
    double weight_friendly, 
    double weight_opponent) const {
    
    int total_friendly_potential = 0;
    int total_opponent_potential = 0;
    const OWNER rival_player = opponent(evaluating_player);
    
    // Pre-calculate board-size-dependent maximum distance once
    int max_proximity_distance = 4; // Default for small boards (13x12)
    if (board_height >= 17) {
        max_proximity_distance = 10; // Large boards (17x16)
    } else if (board_height >= 15) {
        max_proximity_distance = 8; // Medium boards (15x14)
    }
    
    // Direction offsets for adjacent cells
    static constexpr std::array<std::pair<int, int>, 4> ADJACENCY_OFFSETS = {{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
    
    int current_row = 0;
    while (current_row < board_height) {
        int current_col = 0;
        while (current_col < board_width) {
            const auto& examined_cell = current_board_state[current_row][current_col];
            
            // Only process river pieces
            if (examined_cell.isEmpty() || examined_cell.side != FACE::RIVER) {
                ++current_col;
                continue;
            }
            
            // Count adjacent stones for both players
            int adjacent_friendly_stones_count = 0;
            int adjacent_opponent_stones_count = 0;
            std::pair<int, int> friendly_stone_location = {-1, -1};
            std::pair<int, int> opponent_stone_location = {-1, -1};
            
            // Check all 4 adjacent cells
            auto offset_it = ADJACENCY_OFFSETS.begin();
            while (offset_it != ADJACENCY_OFFSETS.end()) {
                const int neighbor_col = current_col + offset_it->first;
                const int neighbor_row = current_row + offset_it->second;
                
                // Skip if out of bounds
                if (!within_board_limits(neighbor_col, neighbor_row, board_height, board_width)) {
                    ++offset_it;
                    continue;
                }
                
                // Skip if river itself is in scoring zone
                if (is_player_scoring_slot(current_col, current_row, evaluating_player, board_height, board_width, scoring_column_indices) || 
                    is_opponent_scoring_cell(evaluating_player, current_col, current_row, board_height, board_width, scoring_column_indices)) {
                    ++offset_it;
                    continue;
                }
                
                const auto& adjacent_cell = current_board_state[neighbor_row][neighbor_col];
                
                // Skip empty cells or cells in scoring zones
                if (adjacent_cell.isEmpty() || 
                    is_player_scoring_slot(neighbor_col, neighbor_row, evaluating_player, board_height, board_width, scoring_column_indices) || 
                    is_opponent_scoring_cell(evaluating_player, neighbor_col, neighbor_row, board_height, board_width, scoring_column_indices)) {
                    ++offset_it;
                    continue;
                }
                
                // Count stones by owner
                if (adjacent_cell.player == evaluating_player) {
                    ++adjacent_friendly_stones_count;
                    if (friendly_stone_location.first == -1) {
                        friendly_stone_location = {neighbor_col, neighbor_row};
                    }
                } else {
                    ++adjacent_opponent_stones_count;
                    if (opponent_stone_location.first == -1) {
                        opponent_stone_location = {neighbor_col, neighbor_row};
                    }
                }
                
                ++offset_it;
            }
            
            // Evaluate friendly stone potential via this river
            if (adjacent_friendly_stones_count > 0) {
                const auto reachable_destinations = try_river_flow_path(
                    current_board_state, 
                    current_col, 
                    current_row, 
                    friendly_stone_location.first, 
                    friendly_stone_location.second, 
                    evaluating_player, 
                    board_height, 
                    board_width, 
                    scoring_column_indices
                );
                
                int best_destination_score = 0;
                
                auto dest_it = reachable_destinations.begin();
                while (dest_it != reachable_destinations.end()) {
                    const auto& destination_coords = *dest_it;
                    const int dest_col = destination_coords[0];
                    const int dest_row = destination_coords[1];
                    
                    const int distance_to_goal = std::clamp(
                        distance_to_own_scoring_area(dest_col, dest_row, evaluating_player, board_height, board_width, scoring_column_indices), 
                        0, 
                        max_proximity_distance
                    );
                    
                    // Proximity score: closer is better
                    const int destination_proximity_score = max_proximity_distance - distance_to_goal;
                    best_destination_score = std::max(best_destination_score, destination_proximity_score);
                    
                    ++dest_it;
                }
                
                // Multiply by number of friendly stones to amplify value
                total_friendly_potential += best_destination_score * adjacent_friendly_stones_count;
            }
            
            // Evaluate opponent stone potential via this river (threat assessment)
            if (adjacent_opponent_stones_count > 0) {
                const auto opponent_reachable_destinations = try_river_flow_path(
                    current_board_state, 
                    current_col, 
                    current_row, 
                    opponent_stone_location.first, 
                    opponent_stone_location.second, 
                    rival_player, 
                    board_height, 
                    board_width, 
                    scoring_column_indices
                );
                
                int best_opponent_destination_score = 0;
                
                auto opp_dest_it = opponent_reachable_destinations.begin();
                while (opp_dest_it != opponent_reachable_destinations.end()) {
                    const auto& opp_destination_coords = *opp_dest_it;
                    const int opp_dest_col = opp_destination_coords[0];
                    const int opp_dest_row = opp_destination_coords[1];
                    
                    const int opponent_distance_to_goal = std::clamp(
                        distance_to_own_scoring_area(opp_dest_col, opp_dest_row, rival_player, board_height, board_width, scoring_column_indices), 
                        0, 
                        max_proximity_distance
                    );
                    
                    const int opp_destination_proximity_score = max_proximity_distance - opponent_distance_to_goal;
                    best_opponent_destination_score = std::max(best_opponent_destination_score, opp_destination_proximity_score);
                    
                    ++opp_dest_it;
                }
                
                total_opponent_potential += best_opponent_destination_score * adjacent_opponent_stones_count;
            }
            
            ++current_col;
        }
        ++current_row;
    }
    
    // Return weighted differential score
    return static_cast<int>(
        weight_friendly * total_friendly_potential + 
        weight_opponent * total_opponent_potential
    );
}



std::vector<std::vector<int>> RiverNetworkManager::try_river_flow_path(const CellMap& board,
    int start_x, int start_y,
    int prev_x, int prev_y,
    OWNER player,
    int rows, int cols,
    const std::vector<int>& scoring_cols
) const {
    std::vector<std::vector<int>> reachable;
    reachable.reserve(rows * cols / 4); 

    std::vector<bool> visited(rows * cols, false);
    
    constexpr std::array<std::pair<int,int>,4> directions = {{
        {1,0}, {-1,0}, {0,1}, {0,-1}
    }};

    std::queue<std::pair<int,int>> frontier;
    frontier.emplace(start_x, start_y);
    visited[start_y * cols + start_x] = true;


    while (!frontier.empty()) {
        auto [cx, cy] = frontier.front();
        frontier.pop();

        for (auto [dx, dy] : directions) {
            int nx = cx + dx;
            int ny = cy + dy;

            if (!within_board_limits(nx, ny, rows, cols)) continue;
            
            const int flat_idx = ny * cols + nx;
            if (visited[flat_idx]) continue;

            const auto& cell = board[ny][nx];

            if (cell.isEmpty()) {
                if (!is_opponent_scoring_cell(player, nx, ny, rows, cols, scoring_cols)) {
                    reachable.push_back({nx, ny});
                }
            } else if (cell.side != FACE::STONE) { // i.e., is a River
                frontier.emplace(nx, ny);
                visited[flat_idx] = true;
            }
        }
    }
    return reachable;
}


// BeamStats RiverNetworkManager::calculate_beam_statistics(const CellMap& board, OWNER player, int rows, int cols) const {
//     BeamStats bs;
    
//     // 1. Get OPPONENT's score row (for the "near_band" check)
//     const OWNER opp_player = opponent(player);
//     const int opp_score_row = (opp_player == OWNER::SQUARE) ? bottom_score_row(rows) : top_score_row();

//     // 2. Define the "attacking half" of the board for the *current* player
//     // (Circle scores top, so its attacking half is the bottom)
//     const int yStart = (player == OWNER::CIRCLE) ? (rows / 2) + 1 : 0;
//     const int yEnd = (player == OWNER::CIRCLE) ? rows - 1 : (rows / 2) - 1;
    
//     // Helper lambda to check for specific "edge" columns (from Hilaan's code)
//     // These are adjacent to the central scoring columns
//     auto is_side_edge_col = [&](int x) { return (x == 3 || x == 4 || x == 7 || x == 8); };

//     for (int y = 0; y < rows; ++y) {
//         for (int x = 0; x < cols; ++x) {
//             const auto& p = board[y][x];

//             // 3. Find one of our horizontal rivers
//             if (p.isEmpty() || p.player != player || p.side != FACE::RIVER || p.orientation != ORIENTATION::HORIZONTAL) {
//                 continue;
//             }

//             // 4. Calculate stats for this piece

//             // (Stat: total) Is it in our attacking half?
//             if (y >= yStart && y <= yEnd) {
//                 bs.total++;
//             }

//             // (Stat: near_band_edges) Is it on a row adjacent to the *opponent's*
//             // score band AND on a "side edge" column?
//             if ((y == opp_score_row - 1 || y == opp_score_row + 1) && is_side_edge_col(x)) {
//                 bs.near_band_edges++;
//             }

//             // (Stat: run2plus) Check the piece to the right
//             if (x + 1 < cols) {
//                 const auto& next_p = board[y][x + 1];
//                 if (!next_p.isEmpty() && next_p.player == player && 
//                     next_p.side == FACE::RIVER && next_p.orientation == ORIENTATION::HORIZONTAL) 
//                 {
//                     bs.run2plus++;
//                 }
//             }
//         }
//     }
//     return bs;
// }

BeamStats RiverNetworkManager::calculate_beam_statistics(const CellMap& current_board_state, OWNER evaluating_player, int board_height, int board_width) const {
    BeamStats statistics_accumulator;
    
    // Determine opponent's scoring row for proximity analysis
    const OWNER rival_player = opponent(evaluating_player);
    const int opponent_scoring_row = (rival_player == OWNER::SQUARE) ? bottom_score_row(board_height) : top_score_row();

    // Define attacking half boundaries based on player orientation
    // Circle attacks from bottom (scores at top), Square attacks from top (scores at bottom)
    const int attacking_zone_start = (evaluating_player == OWNER::CIRCLE) ? (board_height / 2) + 1 : 0;
    const int attacking_zone_end = (evaluating_player == OWNER::CIRCLE) ? board_height - 1 : (board_height / 2) - 1;
    
    // Lambda: Check if column is adjacent to central scoring columns
    // These edge columns (3, 4, 7, 8) are strategically important for blocking
    auto is_strategic_edge_column = [](int column_index) constexpr -> bool { 
        return (column_index == 3 || column_index == 4 || column_index == 7 || column_index == 8); 
    };

    // Scan entire board for horizontal river beams
    int current_row = 0;
    while (current_row < board_height) {
        int current_col = 0;
        while (current_col < board_width) {
            const auto& examined_piece = current_board_state[current_row][current_col];

            // Filter: Only process our horizontal rivers
            if (examined_piece.isEmpty() || 
                examined_piece.player != evaluating_player || 
                examined_piece.side != FACE::RIVER || 
                examined_piece.orientation != ORIENTATION::HORIZONTAL) {
                ++current_col;
                continue;
            }

            // --- Statistic 1: Total horizontal rivers in attacking zone ---
            if (current_row >= attacking_zone_start && current_row <= attacking_zone_end) {
                ++statistics_accumulator.total;
            }

            // --- Statistic 2: Rivers near opponent's scoring band on strategic edges ---
            // These are particularly valuable for blocking opponent's scoring attempts
            const bool is_adjacent_to_opponent_scoring = (current_row == opponent_scoring_row - 1 || 
                                                          current_row == opponent_scoring_row + 1);
            const bool is_on_strategic_column = is_strategic_edge_column(current_col);
            
            if (is_adjacent_to_opponent_scoring && is_on_strategic_column) {
                ++statistics_accumulator.near_band_edges;
            }

            // --- Statistic 3: Consecutive horizontal rivers (run length ≥ 2) ---
            // Check if the next piece to the right is also our horizontal river
            const int next_col = current_col + 1;
            if (next_col < board_width) {
                const auto& adjacent_piece = current_board_state[current_row][next_col];
                
                const bool forms_beam_sequence = !adjacent_piece.isEmpty() && 
                                                 adjacent_piece.player == evaluating_player && 
                                                 adjacent_piece.side == FACE::RIVER && 
                                                 adjacent_piece.orientation == ORIENTATION::HORIZONTAL;
                
                if (forms_beam_sequence) {
                    ++statistics_accumulator.run2plus;
                }
            }

            ++current_col;
        }
        ++current_row;
    }
    
    return statistics_accumulator;
}

// ---- IMPLEMENTATION OF TacticalEvaluator ----

TacticalEvaluator::TacticalEvaluator(double friendly_weight, double opponent_weight) 
    : friendly_component_weight(friendly_weight), opponent_component_weight(opponent_weight) {
    
    attack_manager = std::make_unique<FrontWay>();
    defense_manager = std::make_unique<BackWay>();
    river_manager = std::make_unique<RiverNetworkManager>();

    heuristic_methods["Final_Evaluation"] = [this](const CellMap& board, OWNER player, int rows, int cols, const std::vector<int>& score_cols) {

    // Dynamic weights based on board size
    double attack_weight = 10.0;
    double river_weight = 1.0;

    if (rows >= 17) { // Large board
        attack_weight = 5.0; // Proximity is less important
        river_weight = 3.0;  // River networks are critical
    } else if (rows >= 15) { // Medium board
        attack_weight = 8.0;
        river_weight = 2.0;
    }
    // Small board (default) uses 10.0 and 1.0

    int compaction_penalty = 0;
    int entry_y = (player == OWNER::SQUARE) ? bottom_score_row(rows) : top_score_row();
    int back_y  = (player == OWNER::SQUARE) ? entry_y - 1 : entry_y + 1;

    // Ensure back_y is valid (SA has depth)
    if (back_y >= 0 && back_y < rows) {
        for (int c : score_cols) {
            const auto& entry_cell = board[entry_y][c];
            const auto& back_cell  = board[back_y][c];

            // If Entry is blocked by US, but Back is EMPTY -> Bad State (Blockage)
            if (!entry_cell.isEmpty() && entry_cell.player == player && entry_cell.side == FACE::STONE) {
                if (back_cell.isEmpty()) {
                    compaction_penalty -= 5000; // Heavy penalty to force a push/move
                }
            }
        }
    }
    // --- [NEW] Vertical Feeder Logic ---
    const double FEED_CLEAR_WEIGHT = 26.0;    // <- NEEDS TUNING
    const double FEED_ONE_BLOCK_WEIGHT = 10.0;    // <- NEEDS TUNING
    const double FEED_BLOCKED_WEIGHT = -8.0;     // <- NEEDS TUNING
    std::array<int, 3> my_feeders = river_manager->count_vertical_feeder_obstacles(board, player, rows, cols);
    std::array<int, 3> opp_feeders = river_manager->count_vertical_feeder_obstacles(board, opponent(player), rows, cols);
    double feeder_term = 
        ((double)my_feeders[0] - (double)opp_feeders[0]) * FEED_CLEAR_WEIGHT +
        ((double)my_feeders[1] - (double)opp_feeders[1]) * FEED_ONE_BLOCK_WEIGHT +
        ((double)my_feeders[2] - (double)opp_feeders[2]) * FEED_BLOCKED_WEIGHT;
    // --- End of feeder logic ---

    // --- [NEW] Horizontal "Beam" Logic --- Good blocking features from NEEDS TUNING
    const double BEAM_TOTAL_WEIGHT = 28.0;
    const double BEAM_NEAR_EDGES_WEIGHT = 85.0;
    const double BEAM_RUN2_WEIGHT = 55.0;

    BeamStats my_beams = river_manager->calculate_beam_statistics(board, player, rows, cols);
    BeamStats opp_beams = river_manager->calculate_beam_statistics(board, opponent(player), rows, cols);

    double beam_term =
        ((double)my_beams.total - (double)opp_beams.total) * BEAM_TOTAL_WEIGHT +
        ((double)my_beams.near_band_edges - (double)opp_beams.near_band_edges) * BEAM_NEAR_EDGES_WEIGHT +
        ((double)my_beams.run2plus - (double)opp_beams.run2plus) * BEAM_RUN2_WEIGHT;
    // --- End of new logic ---
    // --- [NEW] Distance Histogram ("Stage") Logic ---
    // This REPLACES the old eval_front_piece
    const double BUCKET1_WEIGHT = 9.0;
    const double BUCKET2_WEIGHT = 8.0;
    const double BUCKET3_WEIGHT = 6.0;
    const double BUCKET4_WEIGHT = 4.0;
    // Note: We only score buckets 1-4, matching Hilaan's code.
    // Bucket 0 is "in scoring area" (handled by win checks)
    // Buckets 5+ are "too far" to be weighted heavily.

    std::array<int, 9> my_hist = attack_manager->get_distance_histogram(board, player, rows, cols, score_cols);
    std::array<int, 9> opp_hist = attack_manager->get_distance_histogram(board, opponent(player), rows, cols, score_cols);
    
    // This score is a differential. We *reward* having more pieces in
    // close-proximity buckets (1-4) than the opponent.
    double stage_term =
        ((double)my_hist[1] - (double)opp_hist[1]) * BUCKET1_WEIGHT +
        ((double)my_hist[2] - (double)opp_hist[2]) * BUCKET2_WEIGHT +
        ((double)my_hist[3] - (double)opp_hist[3]) * BUCKET3_WEIGHT +
        ((double)my_hist[4] - (double)opp_hist[4]) * BUCKET4_WEIGHT;
    // --- End of new logic ---
    return static_cast<int>(
        attack_weight * attack_manager->eval_front_piece(board, player, rows, cols, score_cols, friendly_component_weight, opponent_component_weight) 
            // stage_term
                + river_manager->evaluate_river_system_potential(board, player, rows, cols, score_cols, friendly_component_weight, opponent_component_weight) 
                + defense_manager->penalty_for_blocked_score_zone(board, player, rows, cols, score_cols)
                + defense_manager->evaluate_opponent_doorstep_threat(board, player, rows, cols, score_cols)
                + defense_manager->evaluate_river_network_scoring_threat(board, player, rows, cols, score_cols)
                // + feeder_term      <- NEEDS TUNING
                // + beam_term        <- NEEDS TUNING very good blocking features set weights optimally
            );
    };
}

void TacticalEvaluator::update_evaluation_weights(double friendly_weight, double opponent_weight) {
    friendly_component_weight = friendly_weight;
    opponent_component_weight = opponent_weight;
}

int TacticalEvaluator::evaluate_board_state(const CellMap& board, OWNER player, int rows, int cols, const std::vector<int>& score_cols, std::string_view method) const {
    auto it = heuristic_methods.find(std::string(method));
    if (it != heuristic_methods.end()) { 
        return it->second(board, player, rows, cols, score_cols);
    }
    throw std::invalid_argument("Unknown evaluation method: " + std::string(method));
    return 0; 
}

// ---- IMPLEMENTATION OF MoveGenerator ----

std::vector<Move> MoveGenerator::calculate_possible_actions(const CellMap& board, OWNER player, int rows, int cols, const std::vector<int>& score_cols) {
    std::vector<Move> all_moves;
    all_moves.reserve(150);
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            const auto& piece = board[y][x];
            if (!piece.isEmpty() && piece.player == player) {
                get_actions_for_piece(board, x, y, player, rows, cols, score_cols, all_moves);
            }
        }
    }
    return all_moves;
}

void MoveGenerator::get_actions_for_piece(const CellMap& board, int x, int y, OWNER player, int rows, int cols, const std::vector<int>& score_cols, std::vector<Move>& moves_list) {
    const auto& piece = board[y][x];
    
    // Transformation moves (flip/rotate)
    if (piece.side == FACE::STONE) {
        // Check horizontal flip
        CellMap temp_board_h = board;
        temp_board_h[y][x].side = FACE::RIVER;
        temp_board_h[y][x].orientation = ORIENTATION::HORIZONTAL;
        auto flow_h = explore_river_network(temp_board_h, x, y, x, y, player, rows, cols, score_cols, false);
        bool safe_h = true;
        for (const auto& dest : flow_h) {
            if (is_opponent_scoring_cell(player, dest[0], dest[1], rows, cols, score_cols)) {
                safe_h = false;
                break;
            }
        }
        if (safe_h) {
            moves_list.emplace_back("flip", std::vector<int>{x, y}, std::vector<int>{x, y}, std::vector<int>{}, "horizontal");
        }

        // Check vertical flip
        CellMap temp_board_v = board;
        temp_board_v[y][x].side = FACE::RIVER;
        temp_board_v[y][x].orientation = ORIENTATION::VERTICAL;
        auto flow_v = explore_river_network(temp_board_v, x, y, x, y, player, rows, cols, score_cols, false);
        bool safe_v = true;
        for (const auto& dest : flow_v) {
            if (is_opponent_scoring_cell(player,dest[0], dest[1], rows, cols, score_cols)) {
                safe_v = false;
                break;
            }
        }
        if (safe_v) {
            moves_list.emplace_back("flip", std::vector<int>{x, y}, std::vector<int>{x, y}, std::vector<int>{}, "vertical");
        }

    } else { // River
        // Flip river->stone is always valid
        moves_list.emplace_back("flip", std::vector<int>{x, y}, std::vector<int>{x, y});

        // Validate river rotations
        ORIENTATION new_orientation = (piece.orientation == ORIENTATION::HORIZONTAL) ? ORIENTATION::VERTICAL : ORIENTATION::HORIZONTAL;
        CellMap temp_board_r = board;
        temp_board_r[y][x].orientation = new_orientation;
        auto flow_r = explore_river_network(temp_board_r, x, y, x, y, player, rows, cols, score_cols, false);
        bool safe_r = true;
        for (const auto& dest : flow_r) {
            if (is_opponent_scoring_cell(player, dest[0], dest[1],  rows, cols, score_cols)) {
                safe_r = false;
                break;
            }
        }
        if (safe_r) {
            moves_list.emplace_back("rotate", std::vector<int>{x, y}, std::vector<int>{x, y});
        }
    }

    // Displacement moves (move/push)
    constexpr std::array<std::pair<int, int>, 4> DIRECTIONS = {{{0, 1}, {0, -1}, {1, 0}, {-1, 0}}};
    for (const auto& [dx, dy] : DIRECTIONS) {
        int next_x = x + dx;
        int next_y = y + dy;

        if (!within_board_limits(next_x, next_y, rows, cols) || is_opponent_scoring_cell(player, next_x, next_y,  rows, cols, score_cols)) continue;

        const auto& target_cell = board[next_y][next_x];
        
        if (target_cell.isEmpty()) {
            moves_list.emplace_back("move", std::vector<int>{x, y}, std::vector<int>{next_x, next_y});
        
        } else if (target_cell.side == FACE::RIVER) {
            // Call with river_push=false
            auto flow_dests = explore_river_network(board, next_x, next_y, x, y, player, rows, cols, score_cols, false);
            for (const auto& dest : flow_dests) {
                moves_list.emplace_back("move", std::vector<int>{x, y}, dest);
            }
        
        } else if (target_cell.side == FACE::STONE) { // Pushing a stone
            if (piece.side == FACE::STONE) { // Stone-on-Stone push
                int push_dest_x = next_x + dx;
                int push_dest_y = next_y + dy;
                OWNER target_owner = target_cell.player;
                if (within_board_limits(push_dest_x, push_dest_y, rows, cols) && 
                    board[push_dest_y][push_dest_x].isEmpty() &&
                    !is_opponent_scoring_cell(target_owner, push_dest_x, push_dest_y, rows, cols, score_cols)) {
                    moves_list.emplace_back("push", std::vector<int>{x, y}, std::vector<int>{next_x, next_y}, std::vector<int>{push_dest_x, push_dest_y});
                }
            } else { // River-on-Stone push
                auto push_dests = calculate_river_push_paths(board, x, y, next_x, next_y, target_cell.player, rows, cols, score_cols);
                for (const auto& dest : push_dests) {
                    moves_list.emplace_back("push", std::vector<int>{x, y}, std::vector<int>{next_x, next_y}, dest);
                }
            }
        }
    }
}

std::vector<std::vector<int>> MoveGenerator::explore_river_network(
    const CellMap& board, 
    int start_rx, int start_ry, 
    int moving_sx, int moving_sy, 
    OWNER player, 
    int rows, int cols, 
    const std::vector<int>& score_cols,
    bool river_push
) {
    std::vector<std::vector<int>> result;
    result.reserve(32); 
    std::vector<bool> visited_river(rows * cols, false);
    std::vector<bool> visited_dest(rows * cols, false);
    std::queue<std::pair<int, int>> to_visit;
    
    to_visit.push({start_rx, start_ry});
    visited_river[start_ry * cols + start_rx] = true;

    while (!to_visit.empty()) {
        auto [x, y] = to_visit.front();
        to_visit.pop();
        
        Piece cell = board[y][x]; 
        if (river_push && x == start_rx && y == start_ry) {
            cell = board[moving_sy][moving_sx];
        }

        if (cell.isEmpty() || cell.side != FACE::RIVER) continue;
        const bool is_horizontal = (cell.orientation == ORIENTATION::HORIZONTAL);
        const auto& directions = is_horizontal ? std::array<std::pair<int, int>, 2>{{{1, 0}, {-1, 0}}} : std::array<std::pair<int, int>, 2>{{{0, 1}, {0, -1}}};

        for (const auto& [dx, dy] : directions) {
            int nx = x + dx;
            int ny = y + dy;
            while (within_board_limits(nx, ny, rows, cols)) {
                if (is_opponent_scoring_cell(player,nx, ny,  rows, cols, score_cols)) break;
                
                if (nx == moving_sx && ny == moving_sy) {
                    nx += dx; ny += dy; continue;
                }
                
                const auto& next_cell = board[ny][nx];
                const int flat_idx = ny * cols + nx;
                
                if (next_cell.isEmpty()) {
                    if (!visited_dest[flat_idx]) {
                        result.push_back({nx, ny});
                        visited_dest[flat_idx] = true;
                    }
                } else if (next_cell.side == FACE::RIVER) {
                    if (!visited_river[flat_idx]) {
                        to_visit.push({nx, ny});
                        visited_river[flat_idx] = true;
                    }
                    break; 
                } else { // Stone
                    break;
                }
                nx += dx; ny += dy;
            }
        }
    }
    return result;
}

std::vector<std::vector<int>> MoveGenerator::calculate_river_push_paths(
    const CellMap& board, 
    int river_x, int river_y, 
    int stone_x, int stone_y, 
    OWNER stone_owner, 
    int rows, int cols, 
    const std::vector<int>& score_cols
) {
    return explore_river_network(
        board, 
        stone_x, stone_y, 
        river_x, river_y, 
        stone_owner, 
        rows, cols, score_cols, 
        true                
    );
}

// ---- IMPLEMENTATION OF BoardSimulator ----

CellMap BoardSimulator::get_next_board_state(const CellMap& board, const Move& move) {
    CellMap next_state = board;
    const int fx = move.from[0], fy = move.from[1];
    if (move.action == "move") {
        next_state[move.to[1]][move.to[0]] = std::move(next_state[fy][fx]);
    } else if (move.action == "push") {
        next_state[move.pushed_to[1]][move.pushed_to[0]] = std::move(next_state[move.to[1]][move.to[0]]);
        next_state[move.to[1]][move.to[0]] = std::move(next_state[fy][fx]);
    } else if (move.action == "flip") {
        if (next_state[fy][fx].side == FACE::STONE) {
            next_state[fy][fx].side = FACE::RIVER;
            if (move.orientation) {
                next_state[fy][fx].orientation = (*move.orientation == "horizontal") ? ORIENTATION::HORIZONTAL : ORIENTATION::VERTICAL;
            } else {
                next_state[fy][fx].orientation = ORIENTATION::HORIZONTAL; // Default
            }
        } else {
            next_state[fy][fx].side = FACE::STONE;
            next_state[fy][fx].orientation = ORIENTATION::NONE; // Stone has no orientation
        }
        return next_state;
    } else if (move.action == "rotate") {
        next_state[fy][fx].orientation = (next_state[fy][fx].orientation == ORIENTATION::HORIZONTAL) ? ORIENTATION::VERTICAL : ORIENTATION::HORIZONTAL;
        return next_state;
    }
    next_state[fy][fx] = Piece{}; 
    return next_state;
}

bool BoardSimulator::is_win_state(const CellMap& board, int rows, int cols, const std::vector<int>& score_cols) {
    int circle_score = 0, square_score = 0;
    const int top_row = top_score_row(), bottom_row = bottom_score_row(rows);
    for (int x : score_cols) {
        const auto& top_cell = board[top_row][x];
        if (!top_cell.isEmpty() && top_cell.player == OWNER::CIRCLE && top_cell.side == FACE::STONE) {
            if (++circle_score >= score_cols.size()) return true;
        }
        const auto& bottom_cell = board[bottom_row][x];
        if (!bottom_cell.isEmpty() && bottom_cell.player == OWNER::SQUARE && bottom_cell.side == FACE::STONE) {
            if (++square_score >= score_cols.size()) return true;
        }
    }
    return false;
}

// ---- IMPLEMENTATION OF SearchManager ----

SearchManager::SearchManager(const StudentAgent& agent_ref) : agent(agent_ref) {
    init_zobrist(); 
}

void SearchManager::init_zobrist() {
    std::mt19937_64 prng(std::random_device{}()); // 64-bit Mersenne Twister
    std::uniform_int_distribution<uint64_t> dist(0, std::numeric_limits<uint64_t>::max());

    for (int i = 0; i < 17; ++i) { // Max rows
        for (int j = 0; j < 16; ++j) { // Max cols
            for (int k = 0; k < 7; ++k) { // Piece types
                zobrist_table[i][j][k] = dist(prng);
            }
        }
    }
    zobrist_turn_key = dist(prng);
}

int SearchManager::get_piece_index(const Piece& piece) const {
    if (piece.isEmpty()) return 0;
    if (piece.player == OWNER::SQUARE) {
        if (piece.side == FACE::STONE) return 1;
        if (piece.orientation == ORIENTATION::HORIZONTAL) return 2;
        return 3; // Vertical
    } else { // OWNER::CIRCLE
        if (piece.side == FACE::STONE) return 4;
        if (piece.orientation == ORIENTATION::HORIZONTAL) return 5;
        return 6; // Vertical
    }
}

uint64_t SearchManager::compute_hash(const CellMap& board, OWNER player, int rows, int cols) const {
    uint64_t hash = 0;
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            hash ^= zobrist_table[y][x][get_piece_index(board[y][x])];
        }
    }
    if (player == agent.opp_side_) {
        hash ^= zobrist_turn_key;
    }
    return hash;
}

Move SearchManager::find_best_move(const CellMap& board, int rows, int cols, const std::vector<int>& score_cols, float current_player_time, const std::set<uint64_t>& position_history) {
    const auto start_time = std::chrono::steady_clock::now();
    const double time_allowance = std::min(0.6,current_player_time * 0.85);
    const OWNER opponent_player = agent.opp_side_; 
    const int max_search_depth = 3;
    Move best_action;
    auto legal_moves = MoveGenerator::calculate_possible_actions(board, agent.side_, rows, cols, score_cols);
    
    // 2. ---- NEW: GREEDY PRIORITY CHECK (Score Now) ----
    // If any move increases our score immediately (1 move away), take it instantly. This bypasses the expensive Alpha-Beta search.
    int current_score = tally_scored_stones(board, agent.side_, rows, cols, score_cols);
    
    for (const auto& move : legal_moves) {
        // Optimization: Only simulate if the move touches the scoring rows
        bool affects_scoring_zone = false;
        int entry_y = (agent.side_ == OWNER::SQUARE) ? bottom_score_row(rows) : top_score_row();
        
        // Check if destination is in or near SA
        if (std::abs(move.to[1] - entry_y) <= 1) {
             affects_scoring_zone = true;
        }

        if (affects_scoring_zone) {
            CellMap next_board = BoardSimulator::get_next_board_state(board, move);
            int new_score = tally_scored_stones(next_board, agent.side_, rows, cols, score_cols);
            
            if (new_score > current_score) {
                // We found a move that increases score immediately.
                // Check if it causes an instant loss (optional safety, but greedy usually assumes scoring is best)
                // For pure greedy requested:
                return move; 
            }
        }
    }
    transposition_table.clear(); 

    std::vector<ScoredMove> evaluated_moves;

    for (int depth = 1; depth <= max_search_depth; ++depth) {
        if (std::chrono::duration<double>(std::chrono::steady_clock::now() - start_time).count() > time_allowance) break;

        double top_score = -std::numeric_limits<double>::infinity();
        auto legal_moves = MoveGenerator::calculate_possible_actions(board, agent.side_, rows, cols, score_cols);

        if (!evaluated_moves.empty() && depth > 1) {
             std::sort(legal_moves.begin(), legal_moves.end(), [&](const Move& a, const Move& b) {
                auto find_score = [&](const Move& m) {
                    for(const auto& em : evaluated_moves) if(em.move.from == m.from && em.move.to == m.to && em.move.action == m.action) return em.score;
                    return -std::numeric_limits<double>::infinity();
                };
                return find_score(a) > find_score(b);
            });
        }

        evaluated_moves.clear();
        Move current_depth_best_move;
        for (const auto& move : legal_moves) {
            CellMap next_board = BoardSimulator::get_next_board_state(board, move);
            double move_score = alpha_beta_search(next_board, depth - 1, top_score, std::numeric_limits<double>::infinity(), opponent_player, rows, cols, score_cols, position_history);
            evaluated_moves.emplace_back(move, move_score);
            if (move_score > top_score) {
                top_score = move_score;
                current_depth_best_move = move;
            }
            if (std::chrono::duration<double>(std::chrono::steady_clock::now() - start_time).count() > time_allowance) break;
        }
        if (current_depth_best_move.action != "none") {
            best_action = current_depth_best_move;
        }
    }
    return best_action;
}

double SearchManager::alpha_beta_search(const CellMap& board_state, int depth, double alpha, double beta, OWNER current_player, int rows, int cols, const std::vector<int>& score_cols, const std::set<uint64_t>& position_history) const {
    
    // ---- TT LOOKUP ----
    double original_alpha = alpha;
    uint64_t hash = compute_hash(board_state, current_player, rows, cols);

    if (position_history.count(hash)) {
        return -1000000.0; // This is a repeated state, avoid it.
    }
    
    auto it = transposition_table.find(hash);
    if (it != transposition_table.end()) {
        const TTEntry& entry = it->second;
        if (entry.depth >= depth) { 
            if (entry.flag == TTFlag::EXACT) {
                return entry.score; 
            }
            if (entry.flag == TTFlag::LOWER_BOUND) {
                alpha = std::max(alpha, entry.score); 
            } else if (entry.flag == TTFlag::UPPER_BOUND) {
                beta = std::min(beta, entry.score); 
            }
            
            if (alpha >= beta) {
                return entry.score; 
            }
        }
    }

    if (BoardSimulator::is_win_state(board_state, rows, cols, score_cols) || depth == 0) {
        double score = agent.heuristic_evaluator.evaluate_board_state(board_state, agent.side_, rows, cols, score_cols);
        
        TTEntry entry;
        entry.score = score;
        entry.depth = depth; 
        entry.flag = TTFlag::EXACT;
        transposition_table[hash] = entry;
        
        return score;
    }

    auto possible_moves = MoveGenerator::calculate_possible_actions(board_state, current_player, rows, cols, score_cols);
    if (possible_moves.empty()) {
        double score = agent.heuristic_evaluator.evaluate_board_state(board_state, agent.side_, rows, cols, score_cols);
        
        TTEntry entry;
        entry.score = score;
        entry.depth = depth;
        entry.flag = TTFlag::EXACT;
        transposition_table[hash] = entry;
        
        return score;
    }

    const bool is_maximizing_player = (current_player == agent.side_);

    if (depth > 1 && possible_moves.size() > 1) {
        std::vector<ScoredMove> quickly_scored_moves;
        quickly_scored_moves.reserve(possible_moves.size());
        for (const auto& move : possible_moves) {
            CellMap next_board = BoardSimulator::get_next_board_state(board_state, move);
            double quick_score = agent.heuristic_evaluator.evaluate_board_state(next_board, agent.side_, rows, cols, score_cols);
            quickly_scored_moves.emplace_back(move, quick_score);
        }
        std::sort(quickly_scored_moves.begin(), quickly_scored_moves.end(), [is_maximizing_player](const ScoredMove& a, const ScoredMove& b) {
            return is_maximizing_player ? a.score > b.score : a.score < b.score;
        });
        possible_moves.clear();
        for (const auto& scored_move : quickly_scored_moves) {
            possible_moves.push_back(scored_move.move);
        }
    }
    
    OWNER next_player = opponent(current_player); 
    double score_to_store; 

    if (is_maximizing_player) {
        double max_score = -std::numeric_limits<double>::infinity();
        for (const auto& move : possible_moves) {
            CellMap next_board = BoardSimulator::get_next_board_state(board_state, move);
            double score = alpha_beta_search(next_board, depth - 1, alpha, beta, next_player, rows, cols, score_cols, position_history);
            max_score = std::max(max_score, score);
            alpha = std::max(alpha, max_score);
            if (alpha >= beta) break;
        }
        score_to_store = max_score;
    } else {
        double min_score = std::numeric_limits<double>::infinity();
        for (const auto& move : possible_moves) {
            CellMap next_board = BoardSimulator::get_next_board_state(board_state, move);
            double score = alpha_beta_search(next_board, depth - 1, alpha, beta, next_player, rows, cols, score_cols, position_history);
            min_score = std::min(min_score, score);
            beta = std::min(beta, min_score);
            if (beta <= alpha) break;
        }
        score_to_store = min_score;
    }

    TTEntry entry;
    entry.score = score_to_store;
    entry.depth = depth; 
    if (score_to_store <= original_alpha) {
        entry.flag = TTFlag::UPPER_BOUND;
    } else if (score_to_store >= beta) {
        entry.flag = TTFlag::LOWER_BOUND;
    } else {
        entry.flag = TTFlag::EXACT;
    }
    transposition_table[hash] = entry;

    return score_to_store;
}

// ---- IMPLEMENTATION OF StudentAgent ----

StudentAgent::StudentAgent(std::string player_side) 
    : side_str_(std::move(player_side)), 
      prng(rd()), 
      heuristic_evaluator(1.0, -2.3) {
    side_ = playerFromStr(side_str_);
    opp_side_ = opponent(side_);
}

void StudentAgent::set_heuristic_weights(double weight_a, double weight_b) {
    heuristic_evaluator.update_evaluation_weights(weight_a, weight_b);
}

double StudentAgent::evaluate_with_method(const Board& py_board, int rows, int cols, const std::vector<int>& score_cols, std::string_view method) const {
    CellMap board = convert_pyboard_to_fastboard(py_board, rows, cols);
    return heuristic_evaluator.evaluate_board_state(board, side_, rows, cols, score_cols, method);
}

Move StudentAgent::choose(const Board& py_board, int rows, int cols, const std::vector<int>& score_cols, float current_player_time, float opponent_time) {
    CellMap board = convert_pyboard_to_fastboard(py_board, rows, cols);
    
    SearchManager search_manager(*this);

    uint64_t current_hash = search_manager.compute_hash(board, side_, rows, cols);
    position_history.insert(current_hash);

    Move best_action = search_manager.find_best_move(board, rows, cols, score_cols, current_player_time, position_history);
    
    return best_action;
}

PYBIND11_MODULE(student_agent_module, m) {
    py::class_<Move>(m, "Move")
        .def_readonly("action", &Move::action)
        .def_readonly("from_pos", &Move::from)
        .def_readonly("to_pos", &Move::to)
        .def_readonly("pushed_to", &Move::pushed_to)
        .def_readonly("orientation", &Move::orientation);

    py::class_<StudentAgent>(m, "StudentAgent")
        .def(py::init<std::string>())
        .def("choose", &StudentAgent::choose)
        .def("set_heuristic_weights", &StudentAgent::set_heuristic_weights)
        .def("evaluate_with_method", &StudentAgent::evaluate_with_method);
}