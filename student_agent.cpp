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


static Move find_one_move_score(
    const CellMap& board,
    OWNER my_side,
    int rows,
    int cols,
    const std::vector<int>& score_cols
) {
    // First pass: check for simple direct moves to scoring position
    int y = 0;
    while (y < rows) {
        int x = 0;
        while (x < cols) {
            const auto& piece = board[y][x];
            
            // Skip if empty or not our stone
            if (piece.isEmpty() || piece.player != my_side || piece.side != FACE::STONE) {
                ++x;
                continue;
            }
            
            // Skip if already in scoring position
            if (is_player_scoring_slot(x, y, my_side, rows, cols, score_cols)) {
                ++x;
                continue;
            }
            
            // Check all 4 directions for direct move to scoring position
            const std::array<std::pair<int, int>, 4> directions = {{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
            
            int dir_idx = 0;
            while (dir_idx < 4) {
                const auto& dir = directions[dir_idx];
                int nx = x + dir.first;
                int ny = y + dir.second;
                
                if (board_size(nx, ny, rows, cols) && 
                    board[ny][nx].isEmpty() && 
                    is_player_scoring_slot(nx, ny, my_side, rows, cols, score_cols)) {
                    return Move{"move", {x, y}, {nx, ny}, {}, ""};
                }
                ++dir_idx;
            }
            ++x;
        }
        ++y;
    }
    
    // Second pass: check for river network moves to scoring position
    y = 0;
    while (y < rows) {
        int x = 0;
        while (x < cols) {
            const auto& piece = board[y][x];
            
            // Skip if empty or not our stone
            if (piece.isEmpty() || piece.player != my_side || piece.side != FACE::STONE) {
                ++x;
                continue;
            }
            
            // Skip if already in scoring position
            if (is_player_scoring_slot(x, y, my_side, rows, cols, score_cols)) {
                ++x;
                continue;
            }
            
            // Check all 4 directions for adjacent rivers
            const std::array<std::pair<int, int>, 4> directions = {{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
            
            int dir_idx = 0;
            while (dir_idx < 4) {
                const auto& dir = directions[dir_idx];
                int rx = x + dir.first;
                int ry = y + dir.second;
                
                if (board_size(rx, ry, rows, cols)) {
                    const auto& river_cell = board[ry][rx];
                    
                    if (!river_cell.isEmpty() && river_cell.side == FACE::RIVER) {
                        // Explore river network to find landings
                        auto landings = MoveGenerator::explore_river_network(
                            board, rx, ry, x, y, my_side, rows, cols, score_cols, false
                        );
                        
                        // Check if any landing is in scoring position
                        int landing_idx = 0;
                        while (landing_idx < static_cast<int>(landings.size())) {
                            int lx = landings[landing_idx][0];
                            int ly = landings[landing_idx][1];
                            
                            if (is_player_scoring_slot(lx, ly, my_side, rows, cols, score_cols)) {
                                return Move{"move", {x, y}, {lx, ly}, {}, ""};
                            }
                            ++landing_idx;
                        }
                    }
                }
                ++dir_idx;
            }
            ++x;
        }
        ++y;
    }
    
    // No immediate scoring move found
    return Move{};
}


static Move optimize_zone_layout(
    const CellMap& grid,
    OWNER owner,
    OWNER rival,
    int h, int w,
    const std::vector<int>& zone_cols
) {
    std::cerr << "  [REARRANGE] Starting scoring rearrangement check...\n";
    const int target_row = (owner == OWNER::CIRCLE) ? top_score_row() : bottom_score_row(h);
    std::cerr << "  [REARRANGE] Scoring row: " << target_row << "\n";
    
    // Early abort: check for rival contamination
    int col_check = 0;
    while (col_check < 4) {
        const auto& cell = grid[target_row][zone_cols[col_check]];
        if (!cell.isEmpty() && cell.player == rival) {
            std::cerr << "  [REARRANGE] ABORT: Opponent contamination in scoring row at column " << zone_cols[col_check] << "\n";
            return Move{};
        }
        ++col_check;
    }
    std::cerr << "  [REARRANGE] No opponent contamination detected.\n";
    std::cerr << "  [REARRANGE] No opponent contamination detected.\n";
    
    // Build slot occupancy bitmap (4 slots max)
    bool slot_has_stone[4] = {false, false, false, false};
    int slot_idx = 0;
    while (slot_idx < 4) {
        const auto& cell = grid[target_row][zone_cols[slot_idx]];
        slot_has_stone[slot_idx] = (!cell.isEmpty() && cell.player == owner && cell.side == FACE::STONE);
        ++slot_idx;
    }
    std::cerr << "  [REARRANGE] Occupancy map: [" << slot_has_stone[0] << ", " << slot_has_stone[1] << ", " << slot_has_stone[2] << ", " << slot_has_stone[3] << "]\n";
    
    // Scan each slot for rearrangement opportunity
    static constexpr std::array<std::pair<int, int>, 4> deltas = {{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
    
    int current_slot = 0;
    while (current_slot < 4) {
        const int target_col = zone_cols[current_slot];
        
        std::cerr << "  [REARRANGE] Checking slot " << current_slot << " (column " << target_col << ")...\n";
        
        // Check if external stone wants this slot
        bool has_demand = false;
        int dir_idx = 0;
        while (dir_idx < 4) {
            const int check_col = target_col + deltas[dir_idx].first;
            const int check_row = target_row + deltas[dir_idx].second;
            
            if (board_size(check_col, check_row, h, w) && 
                !is_player_scoring_slot(check_col, check_row, owner, h, w, zone_cols)) {
                const auto& cell = grid[check_row][check_col];
                if (!cell.isEmpty() && cell.player == owner && cell.side == FACE::STONE) {
                    has_demand = true;
                    break;
                }
            }
            ++dir_idx;
        }
        
        if (!has_demand) {
            std::cerr << "  [REARRANGE]   No demand for this slot\n";
            ++current_slot;
            continue;
        }
        std::cerr << "  [REARRANGE]   ✓ Demand detected for slot " << current_slot << "!\n";
        
        // If slot is empty, immediate scorer handles it
        if (!slot_has_stone[current_slot]) {
            std::cerr << "  [REARRANGE]   ABORT: Slot is already empty - let immediate scoring handle it\n";
            return Move{};
        }
        std::cerr << "  [REARRANGE]   Slot is occupied and demanded - need rearrangement\n";
        std::cerr << "  [REARRANGE]   Slot is occupied and demanded - need rearrangement\n";
        
        // Find vacant slots (avoid vector allocation if possible)
        int vacant_slots[4];
        int vacant_count = 0;
        int scan = 0;
        while (scan < 4) {
            if (!slot_has_stone[scan]) {
                vacant_slots[vacant_count++] = scan;
            }
            ++scan;
        }
        
        std::cerr << "  [REARRANGE]   Found " << vacant_count << " empty slots: ";
        int print_idx = 0;
        while (print_idx < vacant_count) {
            std::cerr << vacant_slots[print_idx] << " ";
            ++print_idx;
        }
        std::cerr << "\n";
        
        if (vacant_count == 0) {
            std::cerr << "  [REARRANGE]   Row is full - cannot rearrange\n";
            return Move{};
        }
        
        // Find optimal shift: minimize distance
        int optimal_vacant = -1;
        int min_dist = 1000000;
        int src_idx = -1;
        int dst_idx = -1;
        
        int vac_idx = 0;
        while (vac_idx < vacant_count) {
            const int vacant_pos = vacant_slots[vac_idx];
            
            if (vacant_pos != current_slot) {
                // Calculate cascade source
                const int candidate_src = (vacant_pos < current_slot) ? (vacant_pos + 1) : (vacant_pos - 1);
                
                if (candidate_src >= 0 && candidate_src < 4 && slot_has_stone[candidate_src]) {
                    const int distance = std::abs(vacant_pos - current_slot);
                    if (distance < min_dist || (distance == min_dist && vacant_pos < optimal_vacant)) {
                        min_dist = distance;
                        optimal_vacant = vacant_pos;
                        src_idx = candidate_src;
                        dst_idx = vacant_pos;
                    }
                }
            }
            ++vac_idx;
        }
        
        if (src_idx != -1) {
            return Move{"move", {zone_cols[src_idx], target_row}, {zone_cols[dst_idx], target_row}, {}, ""};
        }
        
        ++current_slot;
    }
    
    return Move{};
}

// ============= THREAT DETECTION SYSTEM =============

// Struct to hold threat information
// Verify if adversary can achieve direct scoring move from coordinates (c, r)
static bool adversary_direct_score_check(
    const CellMap& grid,
    int c, int r,
    OWNER adversary,
    int h, int w,
    const std::vector<int>& target_cols
) {
    static constexpr std::array<std::pair<int, int>, 4> offsets = {{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
    
    int offset_idx = 0;
    while (offset_idx < 4) {
        const auto& delta = offsets[offset_idx];
        int next_c = c + delta.first;
        int next_r = r + delta.second;
        
        if (board_size(next_c, next_r, h, w) && 
            grid[next_r][next_c].isEmpty() && 
            is_player_scoring_slot(next_c, next_r, adversary, h, w, target_cols)) {
            return true;
        }
        ++offset_idx;
    }
    
    return false;
}

// Verify if adversary can achieve scoring via river pathway from coordinates (c, r)
static bool adversary_river_score_check(
    const CellMap& grid,
    int c, int r,
    OWNER adversary,
    int h, int w,
    const std::vector<int>& target_cols,
    Defend& defense_data
) {
    static constexpr std::array<std::pair<int, int>, 4> offsets = {{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
    
    int offset_idx = 0;
    while (offset_idx < 4) {
        const auto& delta = offsets[offset_idx];
        int river_c = c + delta.first;
        int river_r = r + delta.second;
        
        if (board_size(river_c, river_r, h, w)) {
            const auto& river_tile = grid[river_r][river_c];
            
            if (!river_tile.isEmpty() && river_tile.side == FACE::RIVER) {
                // Analyze river pathway to locate exit points
                auto exits = MoveGenerator::explore_river_network(
                    grid, river_c, river_r, c, r, adversary, h, w, target_cols, false
                );
                
                // Determine if any exit leads to adversary's target zone
                int exit_idx = 0;
                while (exit_idx < static_cast<int>(exits.size())) {
                    int exit_c = exits[exit_idx][0];
                    int exit_r = exits[exit_idx][1];
                    
                    if (is_player_scoring_slot(exit_c, exit_r, adversary, h, w, target_cols)) {
                        // Discovered river route to target zone
                        // Trace the pathway to document all river segments
                        std::set<std::pair<int, int>> explored;
                        std::queue<std::pair<int, int>> pending;
                        pending.push({river_c, river_r});
                        explored.insert({river_c, river_r});
                        
                        std::vector<std::pair<int, int>> pathway_segments;
                        
                        while (!pending.empty()) {
                            auto [current_c, current_r] = pending.front();
                            pending.pop();
                            
                            const auto& tile = grid[current_r][current_c];
                            if (tile.isEmpty() || tile.side != FACE::RIVER) continue;
                            
                            pathway_segments.emplace_back(current_c, current_r);
                            
                            // Determine flow directions according to river alignment
                            const std::array<std::pair<int, int>, 2> flow_offsets = 
                                (tile.orientation == ORIENTATION::HORIZONTAL) 
                                ? std::array<std::pair<int, int>, 2>{{{1, 0}, {-1, 0}}}
                                : std::array<std::pair<int, int>, 2>{{{0, 1}, {0, -1}}};
                            
                            int flow_idx = 0;
                            while (flow_idx < 2) {
                                const auto& flow_delta = flow_offsets[flow_idx];
                                int next_c = current_c + flow_delta.first;
                                int next_r = current_r + flow_delta.second;
                                
                                if (board_size(next_c, next_r, h, w)) {
                                    // Avoid exploring into our own target zone (would be obstructed)
                                    OWNER our_side = opponent(adversary);
                                    if (!is_opponent_scoring_cell(our_side, next_c, next_r, h, target_cols)) {
                                        const auto& adjacent_tile = grid[next_r][next_c];
                                        if (!adjacent_tile.isEmpty() && 
                                            adjacent_tile.side == FACE::RIVER && 
                                            explored.find({next_c, next_r}) == explored.end()) {
                                            explored.insert({next_c, next_r});
                                            pending.push({next_c, next_r});
                                        }
                                    }
                                }
                                ++flow_idx;
                            }
                        }
                        
                        defense_data.river_access_col = river_c;
                        defense_data.river_access_row = river_r;
                        defense_data.river_route_nodes = pathway_segments;
                        return true;
                    }
                    ++exit_idx;
                }
            }
        }
        ++offset_idx;
    }
    
    return false;
}

// Find one-move threat: opponent can score in their next move
static bool locate_single_move_danger(
    const CellMap& grid,
    OWNER adversary,
    int h, int w,
    const std::vector<int>& target_cols,
    Defend& defense_data
) {
    // Scan grid for adversary pieces
    int r = 0;
    while (r < h) {
        int c = 0;
        while (c < w) {
            const auto& tile = grid[r][c];
            
            // Verify if this is an adversary stone
            if (!tile.isEmpty() && tile.player == adversary && tile.side == FACE::STONE) {
                // CRITICAL: Exclude stones already in target zone - they've scored!
                bool already_in_zone = is_player_scoring_slot(c, r, adversary, h, w, target_cols);
                
                std::cerr << "  [DANGER DEBUG] Stone at [" << c << "," << r << "] already_in_zone=" << already_in_zone << "\n";
                
                if (already_in_zone) {
                    std::cerr << "  [DANGER DEBUG] Skipping stone at [" << c << "," << r << "] - already in target zone\n";
                    ++c;
                    continue;
                }
                
                // Verify for direct scoring danger
                if (adversary_direct_score_check(grid, c, r, adversary, h, w, target_cols)) {
                    defense_data.target_col = c;
                    defense_data.target_row = r;
                    defense_data.is_direct_attack = true;
                    std::cerr << "  [DANGER DEBUG] Found SINGLE-MOVE danger at [" << c << "," << r << "]\n";
                    return true;
                }
                
                // Verify for river pathway scoring danger
                if (adversary_river_score_check(grid, c, r, adversary, h, w, target_cols, defense_data)) {
                    defense_data.target_col = c;
                    defense_data.target_row = r;
                    defense_data.is_direct_attack = false;
                    std::cerr << "  [DANGER DEBUG] Found SINGLE-MOVE river danger at [" << c << "," << r << "]\n";
                    return true;
                }
            }
            ++c;
        }
        ++r;
    }
    
    return false;
}

// Construct a defensive move to neutralize the identified danger
// Helper: Try to displace danger stone using our stones
static Move try_stone_push_displacement(
    const CellMap& grid,
    int danger_c, int danger_r,
    OWNER our_side, OWNER adversary,
    int h, int w,
    const std::vector<int>& target_cols
) {
    static constexpr std::array<std::pair<int, int>, 4> offsets = {{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
    
    std::cerr << "  [BLOCK] Attempting to displace danger stone...\n";
    
    int offset_idx = 0;
    while (offset_idx < 4) {
        const auto& delta = offsets[offset_idx];
        int origin_c = danger_c - delta.first;
        int origin_r = danger_r - delta.second;
        int dest_c = danger_c + delta.first;
        int dest_r = danger_r + delta.second;
        
        if (board_size(origin_c, origin_r, h, w) && 
            board_size(dest_c, dest_r, h, w)) {
            
            const auto& origin_tile = grid[origin_r][origin_c];
            const auto& dest_tile = grid[dest_r][dest_c];
            
            // Can displacement occur using our stone?
            if (!origin_tile.isEmpty() && 
                origin_tile.side == FACE::STONE && 
                origin_tile.player == our_side &&
                dest_tile.isEmpty() &&
                !is_player_scoring_slot(dest_c, dest_r, adversary, h, w, target_cols)) {
                std::cerr << "  [BLOCK] ✓ Located stone displacement: [" << origin_c << "," << origin_r 
                          << "] -> [" << danger_c << "," << danger_r << "] -> [" << dest_c << "," << dest_r << "]\n";
                return Move{"push", {origin_c, origin_r}, {danger_c, danger_r}, {dest_c, dest_r}, ""};
            }
        }
        ++offset_idx;
    }
    
    return Move{};
}

// Helper: Try to displace danger stone using our rivers
static Move try_river_push_displacement(
    const CellMap& grid,
    int danger_c, int danger_r,
    OWNER our_side, OWNER adversary,
    int h, int w,
    const std::vector<int>& target_cols
) {
    static constexpr std::array<std::pair<int, int>, 4> offsets = {{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
    
    std::cerr << "  [BLOCK] Attempting to displace danger with our river pathways...\n";
    
    int offset_idx = 0;
    while (offset_idx < 4) {
        const auto& delta = offsets[offset_idx];
        int river_c = danger_c - delta.first;
        int river_r = danger_r - delta.second;
        
        if (board_size(river_c, river_r, h, w)) {
            const auto& river_tile = grid[river_r][river_c];
            
            if (!river_tile.isEmpty() && 
                river_tile.side == FACE::RIVER && 
                river_tile.player == our_side) {
                
                std::cerr << "  [BLOCK] Located our river at [" << river_c << "," << river_r << "], analyzing displacement destinations...\n";
                
                // Identify where danger stone can be displaced via river
                auto displacement_targets = MoveGenerator::explore_river_network(
                    grid, river_c, river_r, danger_c, danger_r, adversary, h, w, target_cols, true
                );
                
                std::cerr << "  [BLOCK] Located " << displacement_targets.size() << " displacement targets\n";
                
                int target_idx = 0;
                while (target_idx < static_cast<int>(displacement_targets.size())) {
                    int target_c = displacement_targets[target_idx][0];
                    int target_r = displacement_targets[target_idx][1];
                    
                    std::cerr << "  [BLOCK] Evaluating target [" << target_c << "," << target_r << "]\n";
                    
                    // Displace to any location excluding adversary's target zone
                    if (!is_player_scoring_slot(target_c, target_r, adversary, h, w, target_cols)) {
                        std::cerr << "  [BLOCK] ✓ Located river displacement: [" << river_c << "," << river_r 
                                  << "] -> [" << danger_c << "," << danger_r << "] -> [" << target_c << "," << target_r << "]\n";
                        return Move{"push", {river_c, river_r}, {danger_c, danger_r}, {target_c, target_r}, ""};
                    } else {
                        std::cerr << "  [BLOCK] Target is adversary's scoring zone, bypassing\n";
                    }
                    ++target_idx;
                }
            }
        }
        ++offset_idx;
    }
    
    return Move{};
}

// Helper: Try to rotate our rivers in the pathway to disrupt
static Move try_river_rotation_disruption(
    const CellMap& grid,
    const Defend& defense,
    OWNER our_side,
    int h, int w
) {
    int segment_idx = 0;
    while (segment_idx < static_cast<int>(defense.river_route_nodes.size())) {
        int river_c = defense.river_route_nodes[segment_idx].first;
        int river_r = defense.river_route_nodes[segment_idx].second;
        
        if (board_size(river_c, river_r, h, w)) {
            const auto& river_tile = grid[river_r][river_c];
            
            if (!river_tile.isEmpty() && 
                river_tile.side == FACE::RIVER && 
                river_tile.player == our_side) {
                // Rotate this river to disrupt the pathway
                return Move{"rotate", {river_c, river_r}, {river_c, river_r}, {}, ""};
            }
        }
        ++segment_idx;
    }
    
    return Move{};
}

static Move construct_blocking_action(
    const CellMap& grid,
    const Defend& defense,
    OWNER our_side,
    OWNER adversary,
    int h, int w,
    const std::vector<int>& target_cols
) {
    int danger_c = defense.target_col;
    int danger_r = defense.target_row;
    
    std::cerr << "  [BLOCK] Attempting to neutralize danger at [" << danger_c << "," << danger_r << "]\n";
    
    // If danger piece is not already in adversary's target zone, attempt to displace it
    if (!is_player_scoring_slot(danger_c, danger_r, adversary, h, w, target_cols)) {
        // Try displacing with our stones
        Move stone_push = try_stone_push_displacement(grid, danger_c, danger_r, our_side, adversary, h, w, target_cols);
        if (stone_push.action != "none") {
            return stone_push;
        }
        
        // Try displacing with our rivers
        Move river_push = try_river_push_displacement(grid, danger_c, danger_r, our_side, adversary, h, w, target_cols);
        if (river_push.action != "none") {
            return river_push;
        }
    } else {
        std::cerr << "  [BLOCK] Danger is already in scoring zone, cannot displace\n";
    }
    
    // Try rotating rivers in the pathway to disrupt
    Move river_rotation = try_river_rotation_disruption(grid, defense, our_side, h, w);
    if (river_rotation.action != "none") {
        return river_rotation;
    }
    
    return Move{};
}

// Identify two-move danger: adversary can establish scoring position in two moves
static bool locate_dual_move_danger(
    const CellMap& grid,
    OWNER adversary,
    int h, int w,
    const std::vector<int>& target_cols,
    Defend& defense_data
) {
    // Examine each adversary stone to determine if it can advance to a position
    // from which scoring becomes achievable in the subsequent move
    
    int r = 0;
    while (r < h) {
        int c = 0;
        while (c < w) {
            const auto& tile = grid[r][c];
            
            if (!tile.isEmpty() && tile.player == adversary && tile.side == FACE::STONE) {
                // CRITICAL: Exclude stones already in target zone - they've scored!
                if (is_player_scoring_slot(c, r, adversary, h, w, target_cols)) {
                    ++c;
                    continue;
                }
                
                // Evaluate all potential moves for this stone
                static constexpr std::array<std::pair<int, int>, 4> offsets = {{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
                
                // Verify direct adjacency moves
                int offset_idx = 0;
                while (offset_idx < 4) {
                    const auto& delta = offsets[offset_idx];
                    int next_c = c + delta.first;
                    int next_r = r + delta.second;
                    
                    if (board_size(next_c, next_r, h, w) && grid[next_r][next_c].isEmpty()) {
                        // Simulate relocation to this position
                        CellMap test_grid = grid;
                        test_grid[next_r][next_c] = test_grid[r][c];
                        test_grid[r][c] = Piece{};
                        
                        // Verify if scoring is achievable from new position
                        Defend temp_defense;
                        if (adversary_direct_score_check(test_grid, next_c, next_r, adversary, h, w, target_cols) ||
                            adversary_river_score_check(test_grid, next_c, next_r, adversary, h, w, target_cols, temp_defense)) {
                            defense_data.target_col = c;
                            defense_data.target_row = r;
                            return true;
                        }
                    }
                    ++offset_idx;
                }
                
                // Verify river pathway traversal moves
                offset_idx = 0;
                while (offset_idx < 4) {
                    const auto& delta = offsets[offset_idx];
                    int river_c = c + delta.first;
                    int river_r = r + delta.second;
                    
                    if (board_size(river_c, river_r, h, w)) {
                        const auto& river_tile = grid[river_r][river_c];
                        
                        if (!river_tile.isEmpty() && river_tile.side == FACE::RIVER) {
                            auto destinations = MoveGenerator::explore_river_network(
                                grid, river_c, river_r, c, r, adversary, h, w, target_cols, false
                            );
                            
                            int dest_idx = 0;
                            while (dest_idx < static_cast<int>(destinations.size())) {
                                int land_c = destinations[dest_idx][0];
                                int land_r = destinations[dest_idx][1];
                                
                                // Simulate arrival at this destination
                                CellMap test_grid = grid;
                                test_grid[land_r][land_c] = test_grid[r][c];
                                test_grid[r][c] = Piece{};
                                
                                // Verify if next-move scoring is achievable from here
                                Defend temp_defense;
                                if (adversary_direct_score_check(test_grid, land_c, land_r, adversary, h, w, target_cols) ||
                                    adversary_river_score_check(test_grid, land_c, land_r, adversary, h, w, target_cols, temp_defense)) {
                                    defense_data.target_col = c;
                                    defense_data.target_row = r;
                                    return true;
                                }
                                ++dest_idx;
                            }
                        }
                    }
                    ++offset_idx;
                }
            }
            ++c;
        }
        ++r;
    }
    
    return false;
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

// Gradient-based positional advantage matrix
// Rows represent vertical position (0 = top, 12 = bottom)
// Columns represent horizontal position (0 = leftmost, 11 = rightmost)
// Higher values = more strategic positions
static const std::vector<std::vector<double>> territorial_gradient_map = {
    {50,  60,  70,  80,  90,  90,  90,  90,  80,  70,  60,  50},   // Row 0 - Top edge
    {60,  80,  100, 150, 200, 200, 200, 200, 150, 100, 80,  60},   // Row 1
    {70,  100, 200, 500, 800, 800, 800, 800, 500, 200, 100, 70},   // Row 2 - Circle scoring zone (key area)
    {80,  120, 300, 1200, 2500, 2500, 2500, 2500, 1200, 300, 120, 80},   // Row 3 - Just below Circle scoring
    {90,  140, 500, 1800, 3500, 3500, 3500, 3500, 1800, 500, 140, 90},   // Row 4 - Mid-upper strategic zone
    {100, 160, 700, 2200, 5000, 5500, 5500, 5000, 2200, 700, 160, 100},  // Row 5 - Upper center
    {100, 180, 900, 2800, 6500, 7000, 7000, 6500, 2800, 900, 180, 100},  // Row 6 - True center (highest)
    {100, 160, 700, 2200, 5000, 5500, 5500, 5000, 2200, 700, 160, 100},  // Row 7 - Lower center
    {90,  140, 500, 1800, 3500, 3500, 3500, 3500, 1800, 500, 140, 90},   // Row 8 - Mid-lower strategic zone
    {80,  120, 300, 1200, 2500, 2500, 2500, 2500, 1200, 300, 120, 80},   // Row 9 - Just above Square scoring
    {70,  100, 200, 500, 800, 800, 800, 800, 500, 200, 100, 70},   // Row 10 - Square scoring zone (key area)
    {60,  80,  100, 150, 200, 200, 200, 200, 150, 100, 80,  60},   // Row 11
    {50,  60,  70,  80,  90,  90,  90,  90,  80,  70,  60,  50}    // Row 12 - Bottom edge
};

// Helper function to extract positional advantage from gradient map
inline double extract_territorial_weight(int row_position, int col_position, int board_height, int board_width) {
    // Normalize positions for different board sizes
    // Map to 13x12 gradient (standard size)
    const int normalized_row = (row_position * 12) / (board_height - 1);
    const int normalized_col = (col_position * 11) / (board_width - 1);
    
    // Clamp to valid indices
    const int safe_row = std::clamp(normalized_row, 0, 12);
    const int safe_col = std::clamp(normalized_col, 0, 11);
    
    return territorial_gradient_map[safe_row][safe_col];
}


int OffensiveAnalyzer::calculate_piece_advancement_score(const CellMap& current_board_state, OWNER evaluating_player, int board_height, int board_width, const std::vector<int>& scoring_column_indices, double weight_friendly, double weight_opponent) const {
    std::vector<int> friendly_proximity_scores;
    friendly_proximity_scores.reserve(32); // Reserve space to avoid reallocations
    std::vector<int> opponent_proximity_scores;
    opponent_proximity_scores.reserve(32); // Reserve space to avoid reallocations
    
    // Track positional advantage separately
    double friendly_positional_advantage = 0.0;
    double opponent_positional_advantage = 0.0;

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
                compute_manhattan_to_goal_zone(col_idx, row_idx, current_piece_owner, board_height, board_width, scoring_column_indices), 
                0, 
                max_distance_cap
            );
            
            // The proximity score is the inverse of the clamped distance
            const int proximity_score = max_distance_cap - clamped_distance;
            
            // Extract positional weight from gradient map
            const double positional_weight = extract_territorial_weight(row_idx, col_idx, board_height, board_width);
            
            // Add the score to the correct vector
            if (current_piece_owner == evaluating_player) {
                friendly_proximity_scores.push_back(proximity_score);
                friendly_positional_advantage += positional_weight;
            } else {
                opponent_proximity_scores.push_back(proximity_score);
                opponent_positional_advantage += positional_weight;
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
    
    // Incorporate gradient-based positional advantage
    // Distance score has higher weight (60%), positional advantage has lower weight (40%)
    const double distance_component = weight_friendly * total_friendly_score + weight_opponent * total_opponent_score;
    const double position_component = 0.4 * (weight_friendly * friendly_positional_advantage + weight_opponent * opponent_positional_advantage);
    
    // Return the final combined score
    return static_cast<int>(distance_component + position_component);
}

// ---- [REFACTORED] IMPLEMENTATION OF DefensiveAnalyzer ----

int DefensiveAnalyzer::compute_scoring_zone_blockage_cost(const CellMap& current_board_state, OWNER current_player, int board_height, int board_width, const std::vector<int>& scoring_column_indices) const {
    int total_score = 0;
    
    // Get the coordinates for the current player's own scoring area
    auto own_scoring_cells = get_opponent_scoring_coordinates(opponent(current_player), board_height, board_width, scoring_column_indices);

    // Replaced range-based 'for' with iterator 'while' loop
    auto coord_iterator = own_scoring_cells.begin();
    while (coord_iterator != own_scoring_cells.end()) {
        const auto& coordinate_pair = *coord_iterator;
        const int col_x = coordinate_pair.first;
        const int row_y = coordinate_pair.second;
        
        const auto& piece_in_scoring_cell = current_board_state[row_y][col_x];
        
        if (!piece_in_scoring_cell.isEmpty()) {
            if (piece_in_scoring_cell.player == current_player) {
                // Our pieces in our scoring zone
                if (piece_in_scoring_cell.side == FACE::RIVER) {
                    // HIGH BONUS: Our river is in the scoring zone (ready to convert)
                    total_score += 10000;
                } else if (piece_in_scoring_cell.side == FACE::STONE) {
                    // HEFTY BONUS: Our stone is in the scoring zone (already scored!)
                    total_score += 18000;
                }
            } else {
                // OPPONENT pieces in OUR scoring zone - MASSIVE PENALTY!
                const OWNER opp_player = opponent(current_player);
                if (piece_in_scoring_cell.player == opp_player) {
                    if (piece_in_scoring_cell.side == FACE::STONE) {
                        // CRITICAL: Opponent stone in our scoring zone (blocks us!)
                        total_score -= 40000;
                    } else if (piece_in_scoring_cell.side == FACE::RIVER) {
                        // WARNING: Opponent river in our scoring zone
                        total_score -= 40000;
                    }
                }
            }
        }
        
        ++coord_iterator;
    }
    return total_score;
}

// ---- [REFACTORED] IMPLEMENTATION of Doorstep Threat ----
int DefensiveAnalyzer::assess_immediate_threat_level(const CellMap& current_board_state, OWNER current_player, int board_height, int board_width, const std::vector<int>& scoring_column_indices) const {
    const OWNER opp_player_id = opponent(current_player);
    
    // 1. Find the opponent's scoring row and the "threat" row right in front of it
    const int opponent_scoring_row_y = (opp_player_id == OWNER::SQUARE) ? bottom_score_row(board_height) : top_score_row();
    const int threat_row_y = (opp_player_id == OWNER::SQUARE) ? opponent_scoring_row_y - 1 : opponent_scoring_row_y + 1;

    // Ensure threat_row is valid
    if (!board_size(0, threat_row_y, board_height, board_width)) {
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
int DefensiveAnalyzer::measure_river_scoring_vulnerability(const CellMap& current_board_state, OWNER current_player, int board_height, int board_width, const std::vector<int>& scoring_column_indices) const {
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
                
                if (!board_size(adj_cell_x, adj_cell_y, board_height, board_width)) {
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

// Helper: Calculate best score for ally stones using a river
int FlowPathAnalyzer::calculate_friendly_river_benefit(
    const CellMap& grid, 
    int river_col, int river_row, 
    int stone_col, int stone_row, 
    OWNER active_player, 
    int max_distance, 
    int h, int w, 
    const std::vector<int>& target_cols) const {
    
    const auto reachable_positions = find_river_exit_positions(
        grid, river_col, river_row, stone_col, stone_row, 
        active_player, h, w, target_cols
    );
    
    int optimal_score = 0;
    
    auto position_iter = reachable_positions.begin();
    while (position_iter != reachable_positions.end()) {
        const auto& coords = *position_iter;
        const int exit_col = coords[0];
        const int exit_row = coords[1];
        
        const int gap_to_target = std::clamp(
            compute_manhattan_to_goal_zone(exit_col, exit_row, active_player, h, w, target_cols), 
            0, max_distance
        );
        
        const int proximity_value = max_distance - gap_to_target;
        optimal_score = std::max(optimal_score, proximity_value);
        
        ++position_iter;
    }
    
    return optimal_score;
}

// Helper: Calculate threat score for rival stones using a river
int FlowPathAnalyzer::calculate_enemy_river_danger(
    const CellMap& grid, 
    int river_col, int river_row, 
    int stone_col, int stone_row, 
    OWNER rival_side, 
    int max_distance, 
    int h, int w, 
    const std::vector<int>& target_cols) const {
    
    const auto rival_exits = find_river_exit_positions(
        grid, river_col, river_row, stone_col, stone_row, 
        rival_side, h, w, target_cols
    );
    
    int worst_threat = 0;
    
    auto exit_iter = rival_exits.begin();
    while (exit_iter != rival_exits.end()) {
        const auto& exit_coords = *exit_iter;
        const int threat_col = exit_coords[0];
        const int threat_row = exit_coords[1];
        
        const int threat_distance = std::clamp(
            compute_manhattan_to_goal_zone(threat_col, threat_row, rival_side, h, w, target_cols), 
            0, max_distance
        );
        
        const int threat_severity = max_distance - threat_distance;
        worst_threat = std::max(worst_threat, threat_severity);
        
        ++exit_iter;
    }
    
    return worst_threat;
}

int FlowPathAnalyzer::evaluate_river_pathway_strength(
    const CellMap& grid, 
    OWNER active_player, 
    int h, int w, 
    const std::vector<int>& target_cols, 
    double ally_multiplier, 
    double rival_multiplier) const {
    
    int ally_total_value = 0;
    int rival_total_value = 0;
    const OWNER rival_side = opponent(active_player);
    
    // Calculate max distance based on board size
    int distance_cap = 4; // Small boards (13x12)
    if (h >= 17) {
        distance_cap = 10; // Large boards (17x16)
    } else if (h >= 15) {
        distance_cap = 8; // Medium boards (15x14)
    }
    
    // Direction vectors for adjacent cells
    static constexpr std::array<std::pair<int, int>, 4> neighbor_offsets = {{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
    
    int row_idx = 0;
    while (row_idx < h) {
        int col_idx = 0;
        while (col_idx < w) {
            const auto& current_cell = grid[row_idx][col_idx];
            
            // Only process river tiles
            if (current_cell.isEmpty() || current_cell.side != FACE::RIVER) {
                ++col_idx;
                continue;
            }
            
            // Track adjacent stones
            int ally_stone_count = 0;
            int rival_stone_count = 0;
            std::pair<int, int> ally_stone_pos = {-1, -1};
            std::pair<int, int> rival_stone_pos = {-1, -1};
            
            // Scan all 4 neighbors
            auto neighbor_iter = neighbor_offsets.begin();
            while (neighbor_iter != neighbor_offsets.end()) {
                const int adj_col = col_idx + neighbor_iter->first;
                const int adj_row = row_idx + neighbor_iter->second;
                
                // Boundary check
                if (!board_size(adj_col, adj_row, h, w)) {
                    ++neighbor_iter;
                    continue;
                }
                
                // Skip if river is in scoring zone
                if (is_player_scoring_slot(col_idx, row_idx, active_player, h, w, target_cols) || 
                    is_opponent_scoring_cell(active_player, col_idx, row_idx, h, target_cols)) {
                    ++neighbor_iter;
                    continue;
                }
                
                const auto& neighbor_cell = grid[adj_row][adj_col];
                
                // Skip empty or scoring zone cells
                if (neighbor_cell.isEmpty() || 
                    is_player_scoring_slot(adj_col, adj_row, active_player, h, w, target_cols) || 
                    is_opponent_scoring_cell(active_player, adj_col, adj_row, h, target_cols)) {
                    ++neighbor_iter;
                    continue;
                }
                
                // Count stones by owner
                if (neighbor_cell.player == active_player) {
                    ++ally_stone_count;
                    if (ally_stone_pos.first == -1) {
                        ally_stone_pos = {adj_col, adj_row};
                    }
                } else {
                    ++rival_stone_count;
                    if (rival_stone_pos.first == -1) {
                        rival_stone_pos = {adj_col, adj_row};
                    }
                }
                
                ++neighbor_iter;
            }
            
            // Process ally stones
            if (ally_stone_count > 0) {
                int best_ally_score = calculate_friendly_river_benefit(
                    grid, col_idx, row_idx, ally_stone_pos.first, ally_stone_pos.second, 
                    active_player, distance_cap, h, w, target_cols
                );
                
                ally_total_value += best_ally_score * ally_stone_count;
            }
            
            // Process rival stones (threats)
            if (rival_stone_count > 0) {
                int best_rival_score = calculate_enemy_river_danger(
                    grid, col_idx, row_idx, rival_stone_pos.first, rival_stone_pos.second, 
                    rival_side, distance_cap, h, w, target_cols
                );
                
                rival_total_value += best_rival_score * rival_stone_count;
            }
            
            ++col_idx;
        }
        ++row_idx;
    }
    
    // Return weighted combination
    return static_cast<int>(
        ally_multiplier * ally_total_value + 
        rival_multiplier * rival_total_value
    );
}



std::vector<std::vector<int>> FlowPathAnalyzer::find_river_exit_positions(const CellMap& board,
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

            if (!board_size(nx, ny, rows, cols)) continue;
            
            const int flat_idx = ny * cols + nx;
            if (visited[flat_idx]) continue;

            const auto& cell = board[ny][nx];

            if (cell.isEmpty()) {
                if (!is_opponent_scoring_cell(player, nx, ny, rows, scoring_cols)) {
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

PositionEvaluator::PositionEvaluator(double ally_coefficient, double enemy_coefficient) 
    : ally_score_multiplier(ally_coefficient), enemy_score_multiplier(enemy_coefficient) {
    
    advancement_evaluator = std::make_unique<OffensiveAnalyzer>();
    blocking_evaluator = std::make_unique<DefensiveAnalyzer>();
    waterway_evaluator = std::make_unique<FlowPathAnalyzer>();

    evaluation_strategies["Final_Evaluation"] = [this](const CellMap& board, OWNER player, int rows, int cols, const std::vector<int>& score_cols) {

    // Dynamic weights based on board size
    double attack_weight = 10.0;
    double river_weight = 2.0;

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
    // --- End of new logic ---
    // return static_cast<int>(
    //     attack_weight * advancement_evaluator->calculate_piece_advancement_score(board, player, rows, cols, score_cols, ally_score_multiplier, enemy_score_multiplier) 
    //         // stage_term
    //             + waterway_evaluator->evaluate_river_system_potential(board, player, rows, cols, score_cols, ally_score_multiplier, enemy_score_multiplier) 
    //             + blocking_evaluator->compute_scoring_zone_blockage_cost(board, player, rows, cols, score_cols)
    //             + blocking_evaluator->assess_immediate_threat_level(board, player, rows, cols, score_cols)
    //             + blocking_evaluator->measure_river_scoring_vulnerability(board, player, rows, cols, score_cols)
    //             // + feeder_term      <- NEEDS TUNING
    //             // + beam_term        <- NEEDS TUNING very good blocking features set weights optimally
    //         );
    return static_cast<int>(
            attack_weight * advancement_evaluator->calculate_piece_advancement_score(board, player, rows, cols, score_cols, ally_score_multiplier, enemy_score_multiplier) 
                   + waterway_evaluator->evaluate_river_pathway_strength(board, player, rows, cols, score_cols, ally_score_multiplier, enemy_score_multiplier) 
                   + blocking_evaluator->compute_scoring_zone_blockage_cost(board, player, rows, cols, score_cols)
                );
    };
}

void PositionEvaluator::adjust_weighting_factors(double ally_coefficient, double enemy_coefficient) {
    ally_score_multiplier = ally_coefficient;
    enemy_score_multiplier = enemy_coefficient;
}

int PositionEvaluator::compute_position_value(const CellMap& board, OWNER player, int rows, int cols, const std::vector<int>& score_cols, std::string_view method) const {
    auto it = evaluation_strategies.find(std::string(method));
    if (it != evaluation_strategies.end()) { 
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
        // Check horizontal flip (stone->river)
        // Allow placing rivers in our own scoring area, just check they don't flow to opponent's area
        CellMap temp_board_h = board;
        temp_board_h[y][x].side = FACE::RIVER;
        temp_board_h[y][x].orientation = ORIENTATION::HORIZONTAL;
        auto flow_h = explore_river_network(temp_board_h, x, y, x, y, player, rows, cols, score_cols, false);
        bool safe_h = true;
        for (const auto& dest : flow_h) {
            if (is_opponent_scoring_cell(player, dest[0], dest[1], rows, score_cols)) {
                safe_h = false;
                break;
            }
        }
        if (safe_h) {
            moves_list.emplace_back("flip", std::vector<int>{x, y}, std::vector<int>{x, y}, std::vector<int>{}, "horizontal");
        }

        // Check vertical flip (stone->river)
        CellMap temp_board_v = board;
        temp_board_v[y][x].side = FACE::RIVER;
        temp_board_v[y][x].orientation = ORIENTATION::VERTICAL;
        auto flow_v = explore_river_network(temp_board_v, x, y, x, y, player, rows, cols, score_cols, false);
        bool safe_v = true;
        for (const auto& dest : flow_v) {
            if (is_opponent_scoring_cell(player,dest[0], dest[1], rows, score_cols)) {
                safe_v = false;
                break;
            }
        }
        if (safe_v) {
            moves_list.emplace_back("flip", std::vector<int>{x, y}, std::vector<int>{x, y}, std::vector<int>{}, "vertical");
        }

    } else { // River
        // Flip river->stone is always valid (even in scoring areas!)
        moves_list.emplace_back("flip", std::vector<int>{x, y}, std::vector<int>{x, y});

        // Validate river rotations
        ORIENTATION new_orientation = (piece.orientation == ORIENTATION::HORIZONTAL) ? ORIENTATION::VERTICAL : ORIENTATION::HORIZONTAL;
        CellMap temp_board_r = board;
        temp_board_r[y][x].orientation = new_orientation;
        auto flow_r = explore_river_network(temp_board_r, x, y, x, y, player, rows, cols, score_cols, false);
        bool safe_r = true;
        for (const auto& dest : flow_r) {
            if (is_opponent_scoring_cell(player, dest[0], dest[1], rows, score_cols)) {
                safe_r = false;
                break;
            }
        }
        if (safe_r) {
            moves_list.emplace_back("rotate", std::vector<int>{x, y}, std::vector<int>{x, y});
        }
        
        // River-to-river travel: rivers can move through connected rivers of the same player
        // Get flow directions based on current river orientation
        const std::array<std::pair<int, int>, 2> flow_dirs = 
            (piece.orientation == ORIENTATION::HORIZONTAL) 
            ? std::array<std::pair<int, int>, 2>{{{1, 0}, {-1, 0}}}
            : std::array<std::pair<int, int>, 2>{{{0, 1}, {0, -1}}};
        
        for (const auto& [dx, dy] : flow_dirs) {
            int next_x = x + dx;
            int next_y = y + dy;
            
            if (!board_size(next_x, next_y, rows, cols) || 
                is_opponent_scoring_cell(player, next_x, next_y, rows, score_cols)) continue;
            
            const auto& target_cell = board[next_y][next_x];
            
            // River can travel through another river of the same player
            if (!target_cell.isEmpty() && target_cell.side == FACE::RIVER && target_cell.player == player) {
                // Explore where this river can exit
                auto flow_dests = explore_river_network(board, next_x, next_y, x, y, player, rows, cols, score_cols, false);
                for (const auto& dest : flow_dests) {
                    moves_list.emplace_back("move", std::vector<int>{x, y}, dest);
                }
            }
        }
    }

    // Displacement moves (move/push)
    constexpr std::array<std::pair<int, int>, 4> DIRECTIONS = {{{0, 1}, {0, -1}, {1, 0}, {-1, 0}}};
    for (const auto& [dx, dy] : DIRECTIONS) {
        int next_x = x + dx;
        int next_y = y + dy;

        if (!board_size(next_x, next_y, rows, cols) || is_opponent_scoring_cell(player, next_x, next_y, rows, score_cols)) continue;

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
                if (board_size(push_dest_x, push_dest_y, rows, cols) && 
                    board[push_dest_y][push_dest_x].isEmpty() &&
                    !is_opponent_scoring_cell(target_owner, push_dest_x, push_dest_y, rows, score_cols)) {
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
            while (board_size(nx, ny, rows, cols)) {
                if (is_opponent_scoring_cell(player,nx, ny, rows, score_cols)) break;
                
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



GameTreeExplorer::GameTreeExplorer(const StudentAgent& agent_ref) : agent(agent_ref) {
    init_hash(); 
}

void GameTreeExplorer::init_hash() {
    std::mt19937_64 prng(std::random_device{}()); 
    std::uniform_int_distribution<uint64_t> dist(0, std::numeric_limits<uint64_t>::max());

    int size_i = 17; // Max rows
    int i = 0;
    while (i < size_i) {
        int size_j = 16; // Max cols
        int j = 0;
        while (j < size_j) {
            int size_k = 7; // Piece types
            int k = 0;
            while (k < size_k) {
                hash_table[i][j][k] = dist(prng);
                ++k;
            }
            ++j;
        }
        ++i;
    }
    hash_turn_key = dist(prng);
}

int GameTreeExplorer::get_piece_index(const Piece& piece) const {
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

uint64_t GameTreeExplorer::compute_board_hash(const CellMap& board, int rows, int cols) const {
    uint64_t hash = 0;
    int y = 0;
    while (y < rows) {
        int x = 0;
        while (x < cols) {
            hash ^= hash_table[y][x][get_piece_index(board[y][x])];
            ++x;
        }
        ++y;
    }
    return hash;
}
uint64_t SearchManager::compute_state_hash(const CellMap& board, OWNER player, int rows, int cols) const {
    uint64_t hash = compute_board_hash(board, rows, cols);
    if (player == agent.opp_side_) {
        hash ^= hash_turn_key;
    }
    return hash;
}
// return true if opponent has a legal move (from next_board) that makes the board equal to original board
bool SearchManager::opponent_can_revert_to(const CellMap& original_board, const Move& candidate_move, OWNER opponent, int rows, int cols, const std::vector<int>& score_cols) const
{
    // simulate our candidate move
    CellMap next_board = BoardSimulator::get_next_board_state(original_board, candidate_move);

    // compute original board-only hash once
    const uint64_t orig_hash = compute_board_hash(original_board, rows, cols);

    // enumerate opponent's legal moves on next_board
    auto opp_moves = MoveGenerator::calculate_possible_actions(next_board, opponent, rows, cols, score_cols);

    for (const auto &om : opp_moves) {
        CellMap opp_board = BoardSimulator::get_next_board_state(next_board, om);
        if (compute_board_hash(opp_board, rows, cols) == orig_hash) {
            // opponent can revert us in one reply
            return true;
        }
    }
    return false;
}

Move GameTreeExplorer::find_best_move(const CellMap& board, int rows, int cols, const std::vector<int>& score_cols, float current_player_time) {
    const auto start_time = std::chrono::steady_clock::now();
    double time_allowance = std::min(1.5,current_player_time * 0.85);
    const OWNER opponent_player = agent.opp_side_; 

    int max_search_depth = 3;
    if (current_player_time > 60.0) { max_search_depth = 4; time_allowance = 3.0; }
    else if (current_player_time > 30.0) { max_search_depth = 3; time_allowance = 2.0; }
    else { max_search_depth = 2; time_allowance = 1.0; }
    if(rows >= 17) { 
        if (current_player_time > 90.0) { max_search_depth = 4; time_allowance = 3.0; }
        else if (current_player_time > 30.0) { max_search_depth = 3; time_allowance = 2.0; }
        else { max_search_depth = 2; time_allowance = 1.0; } 
    }
    else if(rows >= 15) { 
        if (current_player_time > 60.0) { max_search_depth = 4; time_allowance = 3.0; }
        else if (current_player_time > 30.0) { max_search_depth = 3; time_allowance = 2.0; }
        else { max_search_depth = 2; time_allowance = 1.0; }
    }
    if(current_player_time < 4.0) {
        max_search_depth = 1;
    }

    Move best_action;
    // --- Simple repetition detection (board-only, per player) ---
    static std::deque<uint64_t> recent_board_hashes; // persists across calls for this agent
    const uint64_t board_only_hash = compute_board_hash(board, rows, cols);

    // push current board hash
    recent_board_hashes.push_back(board_only_hash);
    // keep only last 3
    if (recent_board_hashes.size() > 3) {
        recent_board_hashes.pop_front();
    }

    // detect same board on 3 consecutive turns for THIS player
    bool repetition_detected = false;
    if (recent_board_hashes.size() == 3 &&
        recent_board_hashes[0] == recent_board_hashes[1] &&
        recent_board_hashes[1] == recent_board_hashes[2]) {
        repetition_detected = true;
        std::cerr << "[STALEMATE] Same board on 3 consecutive turns for this player."
                << " Disabling auto-defense / greedy shortcuts this turn.\n";
        recent_board_hashes.clear(); // avoid immediate re-trigger
    }
    std::cerr << "\n========== MOVE SELECTION START ==========\n";
    std::cerr << "Player: " << (agent.side_ == OWNER::CIRCLE ? "CIRCLE" : "SQUARE") << "\n";
    std::cerr << "Time allowance: " << time_allowance << "s\n";
    
    // 1. ---- IMMEDIATE SCORING MOVE CHECK ----
    // Check if we have a one-move score available
    Move immediate_score = find_one_move_score(board, agent.side_, rows, cols, score_cols);
    if (!repetition_detected && immediate_score.action != "none") {
        std::cerr << "✓ IMMEDIATE SCORING MOVE FOUND!\n";
        std::cerr << "  Action: " << immediate_score.action 
                    << " From: [" << immediate_score.from[0] << "," << immediate_score.from[1] << "]"
                    << " To: [" << immediate_score.to[0] << "," << immediate_score.to[1] << "]\n";
        std::cerr << "========================================\n\n";
        return immediate_score; // Correctly placed inside else

    }
    
    // 1.5 ---- THREAT DETECTION & BLOCKING ----
    std::cerr << "\n--- THREAT DETECTION ---\n";
    
    // Check for one-move threats
    Defend single_move_defense;
    if (locate_single_move_danger(board, opponent_player, rows, cols, score_cols, single_move_defense)) {
        std::cerr << "⚠ ONE-MOVE THREAT DETECTED!\n";
        std::cerr << "  Opponent stone at: [" << single_move_defense.target_col << "," << single_move_defense.target_row << "]\n";
        std::cerr << "  Threat type: " << (single_move_defense.is_direct_attack ? "Simple (direct move)" : "River network") << "\n";
        
        if (!single_move_defense.is_direct_attack) {
            std::cerr << "  River entry point: [" << single_move_defense.river_access_col << "," << single_move_defense.river_access_row << "]\n";
            std::cerr << "  River path nodes: " << single_move_defense.river_route_nodes.size() << "\n";
        }
        
        Move blocking_move = construct_blocking_action(board, single_move_defense, agent.side_, opponent_player, rows, cols, score_cols);
        if (blocking_move.action != "none") {
            if(!repetition_detected) {
                if (opponent_can_revert_to(board, blocking_move, opponent_player, rows, cols, score_cols)) {
                    std::cerr << "[REVERSAL] Blocking move would be immediately reverted by opponent. Skipping auto-return.\n";
                    // optionally: remember blocking_move as a candidate (best_action = blocking_move;), but do not return.
                } else {
                    std::cerr << "✓ BLOCKING MOVE FOUND!\n";
                    std::cerr << "  Action: " << blocking_move.action 
                                << " From: [" << blocking_move.from[0] << "," << blocking_move.from[1] << "]"
                                << " To: [" << blocking_move.to[0] << "," << blocking_move.to[1] << "]\n";
                    if (!blocking_move.pushed_to.empty()) {
                        std::cerr << "  Pushed to: [" << blocking_move.pushed_to[0] << "," << blocking_move.pushed_to[1] << "]\n";
                    }
                    std::cerr << "========================================\n\n";
                    return blocking_move; // Correctly placed inside else
                }
            } else {
                std::cerr << "⚠ STALEMATE, skipping auto-defense this turn.\n";
            }
            
        } else {
            std::cerr << "⚠ WARNING: One-move threat detected but no blocking move found!\n";
        }
    } else {
        std::cerr << "No one-move threats detected.\n";
    }
    
    // Check for two-move threats
    Defend dual_move_defense;
    if (locate_dual_move_danger(board, opponent_player, rows, cols, score_cols, dual_move_defense)) {
        std::cerr << "⚠ TWO-MOVE THREAT DETECTED!\n";
        std::cerr << "  Opponent stone at: [" << dual_move_defense.target_col << "," << dual_move_defense.target_row << "]\n";
        std::cerr << "  This stone can reach a winning position in 2 moves.\n";
        
        Move preventive_move = construct_blocking_action(board, dual_move_defense, agent.side_, opponent_player, rows, cols, score_cols);
        if (preventive_move.action != "none") {
            CellMap next_board = BoardSimulator::get_next_board_state(board, preventive_move);
            uint64_t next_hash = compute_state_hash(next_board, opponent_player, rows, cols);

            std::cerr << "✓ PREVENTIVE BLOCKING MOVE FOUND!\n";
            std::cerr << "  Action: " << preventive_move.action 
                        << " From: [" << preventive_move.from[0] << "," << preventive_move.from[1] << "]"
                        << " To: [" << preventive_move.to[0] << "," << preventive_move.to[1] << "]\n";
            std::cerr << "  (Prioritizing immediate defense over this)\n";

        } else {
            std::cerr << "⚠ WARNING: Two-move threat detected but no blocking move found.\n";
        }
    } else {
        std::cerr << "No two-move threats detected.\n";
    }
    
    // 1.75 ---- SCORING AREA REARRANGEMENT ----
    // Check if we need to rearrange stones in our scoring row to make room for incoming stones
    std::cerr << "\n--- SCORING AREA REARRANGEMENT ---\n";
    Move rearrangement_move = optimize_zone_layout(board, agent.side_, opponent_player, rows, cols, score_cols);
    if (!repetition_detected && rearrangement_move.action != "none") {
            std::cerr << "✓ REARRANGEMENT MOVE FOUND!\n";
            std::cerr << "  Moving stone within scoring row to make room for incoming piece\n";
            std::cerr << "  Action: " << rearrangement_move.action 
                      << " From: [" << rearrangement_move.from[0] << "," << rearrangement_move.from[1] << "]"
                      << " To: [" << rearrangement_move.to[0] << "," << rearrangement_move.to[1] << "]\n";
            std::cerr << "========================================\n\n";
            return rearrangement_move; // Correctly placed inside else

    } else {
        std::cerr << "No rearrangement needed.\n";
    }
    
    auto legal_moves = MoveGenerator::calculate_possible_actions(board, agent.side_, rows, cols, score_cols);
    std::cerr << "Total legal moves: " << legal_moves.size() << "\n";
    
    // 2. ---- NEW: GREEDY PRIORITY CHECK (Score Now) ----
    // If any move increases our score immediately (1 move away), take it instantly. This bypasses the expensive Alpha-Beta search.
    int current_score = tally_scored_stones(board, agent.side_, rows, cols, score_cols);
    std::cerr << "Current score: " << current_score << "\n";
    
    std::cerr << "\n--- GREEDY EVALUATION (Immediate Score Gains) ---\n";
    std::vector<ScoredMove> greedy_moves;
    
    for (const auto& move : legal_moves) {
        // Optimization: Only simulate if the move touches the scoring rows
        bool affects_scoring_zone = false;
        int entry_y = (agent.side_ == OWNER::SQUARE) ? bottom_score_row(rows) : top_score_row();
        
        // Check if destination is in or near SA, OR if it's a flip action in scoring area
        if (std::abs(move.to[1] - entry_y) <= 1) {
             affects_scoring_zone = true;
        }
        
        // Also check flips in scoring area (river->stone in our scoring area gets immediate score)
        if (move.action == "flip" && move.from[1] == entry_y && 
            std::find(score_cols.begin(), score_cols.end(), move.from[0]) != score_cols.end()) {
            affects_scoring_zone = true;
        }

        if (affects_scoring_zone) {
            CellMap next_board = BoardSimulator::get_next_board_state(board, move);
            int new_score = tally_scored_stones(next_board, agent.side_, rows, cols, score_cols);
            int score_gain = new_score - current_score;
            
            if (score_gain > 0) {
                double bonus = static_cast<double>(score_gain);
                
                // HEFTY BONUS: River->stone flip in scoring area that scores a point
                if (move.action == "flip" && move.from[1] == entry_y && 
                    std::find(score_cols.begin(), score_cols.end(), move.from[0]) != score_cols.end()) {
                    const auto& piece = board[move.from[1]][move.from[0]];
                    if (!piece.isEmpty() && piece.side == FACE::RIVER && piece.player == agent.side_) {
                        bonus += 10000.0; // Massive bonus for scoring via river->stone flip
                        std::cerr << "  🌟 HUGE BONUS: River->stone flip in scoring area! Bonus: +10000\n";
                    }
                }
                
                greedy_moves.emplace_back(move, bonus);
            }
        }
    }
    
    // Sort greedy moves by score gain
    std::sort(greedy_moves.begin(), greedy_moves.end(), 
              [](const ScoredMove& a, const ScoredMove& b) { return a.score > b.score; });
    
    // Log top 10 greedy moves
    int greedy_count = std::min(10, static_cast<int>(greedy_moves.size()));
    if (!repetition_detected && greedy_count > 0) {
        Move chosen = greedy_moves[0].move;
        int chosen_index = 0;
        for (int i = 0; i < greedy_count; ++i) {
            if (!opponent_can_revert_to(board, greedy_moves[i].move, opponent_player, rows, cols, score_cols)) {
                chosen = greedy_moves[i].move;
                chosen_index = i;
                break;
            }
        }
        if (opponent_can_revert_to(board, chosen, opponent_player, rows, cols, score_cols)) {
            std::cerr << "[REVERSAL] All top greedy moves allow immediate opponent reversion. Falling back to full search.\n";
            // skip returning greedy and fall through to minimax
        } else {
            std::cerr << "Top " << greedy_count << " greedy moves (immediate score gains):\n";
            for (int i = 0; i < greedy_count; ++i) {
                const auto& sm = greedy_moves[i];
                std::cerr << "  " << (i+1) << ". [" << sm.move.action << "] "
                        << "From: [" << sm.move.from[0] << "," << sm.move.from[1] << "] "
                        << "To: [" << sm.move.to[0] << "," << sm.move.to[1] << "] "
                        << "Score Gain: +" << static_cast<int>(sm.score) << "\n";
            }
            // Take the best greedy move immediately
            std::cerr << "✓ GREEDY MOVE SELECTED (best score gain)\n";
            std::cerr << "========================================\n\n";
            return greedy_moves[0].move;
        }
    } else {
        std::cerr << "No immediate score-gaining moves found.\n";
    }
    
    transposition_table.clear(); 

    std::vector<ScoredMove> evaluated_moves;

    std::cerr << "\n--- MINIMAX SEARCH (Alpha-Beta Pruning) ---\n";
    
    for (int depth = 1; depth <= max_search_depth; ++depth) {
        if (std::chrono::duration<double>(std::chrono::steady_clock::now() - start_time).count() > time_allowance) {
            std::cerr << "Time limit reached at depth " << depth << "\n";
            break;
        }

        std::cerr << "\nDepth " << depth << " search:\n";
        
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
            double move_score = alpha_beta_search(next_board, depth - 1, top_score, std::numeric_limits<double>::infinity(), opponent_player, rows, cols, score_cols);
            evaluated_moves.emplace_back(move, move_score);
            
            if (move_score > top_score) {
                top_score = move_score;
                current_depth_best_move = move;
            }
            if (std::chrono::duration<double>(std::chrono::steady_clock::now() - start_time).count() > time_allowance) break;
        }
        
        // Sort evaluated moves by score for logging
        std::sort(evaluated_moves.begin(), evaluated_moves.end(), 
                  [](const ScoredMove& a, const ScoredMove& b) { return a.score > b.score; });
        
        // Log top 10 moves at this depth
        int log_count = std::min(10, static_cast<int>(evaluated_moves.size()));
        std::cerr << "  Top " << log_count << " moves at depth " << depth << ":\n";
        for (int i = 0; i < log_count; ++i) {
            const auto& sm = evaluated_moves[i];
            std::cerr << "    " << (i+1) << ". [" << sm.move.action << "] "
                      << "From: [" << sm.move.from[0] << "," << sm.move.from[1] << "] "
                      << "To: [" << sm.move.to[0] << "," << sm.move.to[1] << "] ";
            
            if (!sm.move.pushed_to.empty()) {
                std::cerr << "Pushed: [" << sm.move.pushed_to[0] << "," << sm.move.pushed_to[1] << "] ";
            }
            if (sm.move.orientation) {
                std::cerr << "Orient: " << *sm.move.orientation << " ";
            }
            
            std::cerr << "Eval: " << std::fixed << std::setprecision(2) << sm.score << "\n";
        }
        
        if (current_depth_best_move.action != "none") {
            best_action = current_depth_best_move;
            std::cerr << "  ✓ Best move updated: [" << best_action.action << "] "
                      << "From: [" << best_action.from[0] << "," << best_action.from[1] << "] "
                      << "To: [" << best_action.to[0] << "," << best_action.to[1] << "] "
                      << "Score: " << std::fixed << std::setprecision(2) << top_score << "\n";
        }
    }

        // --- STALEMATE DETECTION & BREAKER (4-ply repetition detection) ---
    // Detect exactly: "board configuration remains same after 2 moves from each player for 3 consecutive instances"
    // i.e., board(t) == board(t-4) == board(t-8)
    {
        static std::deque<uint64_t> recent_board_hashes; // board-only history (ignores side-to-move)
        // Keep modest history (we only need 9 entries to check 3 instances spaced by 4)
        constexpr size_t MAX_HISTORY = 16;

        // push current board-only hash
        uint64_t board_only_hash = compute_board_hash(board, rows, cols);
        recent_board_hashes.push_back(board_only_hash);
        if (recent_board_hashes.size() > MAX_HISTORY) recent_board_hashes.pop_front();

        // We need at least 9 entries so indices (n-1),(n-5),(n-9) are valid:
        // e.g. n = 9 -> indices 8,4,0
        if (recent_board_hashes.size() >= 9) {
            size_t n = recent_board_hashes.size();
            uint64_t h0 = recent_board_hashes[n - 1];
            uint64_t h1 = recent_board_hashes[n - 5];
            uint64_t h2 = recent_board_hashes[n - 9];

            if (h0 == h1 && h0 == h2) {
                std::cerr << "[STALEMATE] Detected 4-ply repetition (board == board-4 == board-8). Invoking breaker: selecting second-best evaluated move if available.\n";

                bool breaker_applied = false;

                // evaluated_moves was populated by the last search; try to use it (it is sorted descending)
                if (!evaluated_moves.empty()) {
                    // ensure evaluated_moves is sorted descending by score (it is sorted earlier in code)
                    if (evaluated_moves.size() >= 2) {
                        best_action = evaluated_moves[1].move; // second-best
                        std::cerr << "[STALEMATE] Selected second-best evaluated move.\n";
                        breaker_applied = true;
                    } else {
                        // Only one evaluated move — try to find a different legal move
                        auto legal_moves_all = MoveGenerator::calculate_possible_actions(board, agent.side_, rows, cols, score_cols);
                        for (const auto &lm : legal_moves_all) {
                            if (!(lm.action == best_action.action && lm.from == best_action.from && lm.to == best_action.to && lm.pushed_to == best_action.pushed_to)) {
                                best_action = lm;
                                std::cerr << "[STALEMATE] Only one evaluated move earlier; selected alternate legal move.\n";
                                breaker_applied = true;
                                break;
                            }
                        }
                    }
                } else {
                    // No evaluated_moves available (e.g. timeout very early). Use legal_moves collected earlier.
                    if (legal_moves.size() >= 2) {
                        // prefer a legal move different from current best_action (if best_action is default/none this picks legal_moves[1])
                        if (legal_moves[0].action == best_action.action && legal_moves[0].from == best_action.from && legal_moves[0].to == best_action.to && legal_moves[0].pushed_to == best_action.pushed_to) {
                            best_action = legal_moves[1];
                        } else {
                            best_action = legal_moves[0];
                        }
                        std::cerr << "[STALEMATE] No evaluated moves; picked alternate legal move as breaker.\n";
                        breaker_applied = true;
                    } else if (legal_moves.size() == 1) {
                        best_action = legal_moves[0];
                        std::cerr << "[STALEMATE] Only one legal move available; cannot find alternate.\n";
                        breaker_applied = true;
                    }
                }

                if (!breaker_applied) {
                    std::cerr << "[STALEMATE] Breaker could not find an alternate move; keeping selected best_action.\n";
                }

                // clear history to avoid immediate re-detection / oscillation
                recent_board_hashes.clear();
            }
        }
    }
    // --- end stalemate handling ---

    std::cerr << "\n========== FINAL SELECTION ==========\n";
    std::cerr << "Selected move: [" << best_action.action << "] "
              << "From: [" << best_action.from[0] << "," << best_action.from[1] << "] "
              << "To: [" << best_action.to[0] << "," << best_action.to[1] << "]\n";
    std::cerr << "=====================================\n\n";
    if (best_action.action != "none" && opponent_can_revert_to(board, best_action, opponent_player, rows, cols, score_cols)) {
        // try to pick second-best evaluated move that doesn't revert
        bool found = false;
        for (const auto &em : evaluated_moves) {
            if (em.move.action == best_action.action &&
                em.move.from == best_action.from &&
                em.move.to == best_action.to &&
                em.move.pushed_to == best_action.pushed_to) {
                continue; // skip the best that reverts
            }
            if (!opponent_can_revert_to(board, em.move, opponent_player, rows, cols, score_cols)) {
                best_action = em.move;
                found = true;
                std::cerr << "[REVERSAL] Replaced reverting best move with alternate evaluated move.\n";
                break;
            }
        }
        if (!found) {
            std::cerr << "[REVERSAL] No non-reverting evaluated move found; keeping best_action.\n";
        }
    }
    return best_action;
}

double GameTreeExplorer::alpha_beta_search(const CellMap& board_state, int depth, double alpha, double beta, OWNER current_player, int rows, int cols, const std::vector<int>& score_cols) const {
    
    // ---- TT LOOKUP ----
    double original_alpha = alpha;
    uint64_t tt_hash=compute_state_hash(board_state, current_player, rows, cols);
    uint64_t board_hash = compute_board_hash(board_state, rows, cols);
    
    auto it = transposition_table.find(tt_hash);
    if (it != transposition_table.end()) {
        const TranspositionTbl& cached_entry = it->second;
        if (cached_entry.search_depth >= depth) { 
            if (cached_entry.bound_type == TTFlag::EXACT) {
                return cached_entry.evaluation_score; 
            }
            if (cached_entry.bound_type == TTFlag::LOWER_BOUND) {
                alpha = std::max(alpha, cached_entry.evaluation_score); 
            } else if (cached_entry.bound_type == TTFlag::UPPER_BOUND) {
                beta = std::min(beta, cached_entry.evaluation_score); 
            }
            
            if (alpha >= beta) {
                return cached_entry.evaluation_score; 
            }
        }
    }

    if (BoardSimulator::is_win_state(board_state, rows, cols, score_cols) || depth == 0) {
        double score = agent.heuristic_evaluator.compute_position_value(board_state, agent.side_, rows, cols, score_cols);
        
        TranspositionTbl new_entry;
        new_entry.evaluation_score = score;
        new_entry.search_depth = depth; 
        new_entry.bound_type = TTFlag::EXACT;
        transposition_table[tt_hash] = new_entry;
        
        return score;
    }

    auto possible_moves = MoveGenerator::calculate_possible_actions(board_state, current_player, rows, cols, score_cols);
    if (possible_moves.empty()) {
        double score = agent.heuristic_evaluator.compute_position_value(board_state, agent.side_, rows, cols, score_cols);
        
        TranspositionTbl new_entry;
        new_entry.evaluation_score = score;
        new_entry.search_depth = depth;
        new_entry.bound_type = TTFlag::EXACT;
        transposition_table[tt_hash] = new_entry;
        
        return score;
    }

    const bool is_maximizing_player = (current_player == agent.side_);

    if (depth > 1 && possible_moves.size() > 1) {
        std::vector<ScoredMove> quickly_scored_moves;
        quickly_scored_moves.reserve(possible_moves.size());
        for (const auto& move : possible_moves) {
            CellMap next_board = BoardSimulator::get_next_board_state(board_state, move);
            double quick_score = agent.heuristic_evaluator.compute_position_value(next_board, agent.side_, rows, cols, score_cols);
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
            double score = alpha_beta_search(next_board, depth - 1, alpha, beta, next_player, rows, cols, score_cols);
            max_score = std::max(max_score, score);
            alpha = std::max(alpha, max_score);
            if (alpha >= beta) break;
        }
        score_to_store = max_score;
    } else {
        double min_score = std::numeric_limits<double>::infinity();
        for (const auto& move : possible_moves) {
            CellMap next_board = BoardSimulator::get_next_board_state(board_state, move);
            double score = alpha_beta_search(next_board, depth - 1, alpha, beta, next_player, rows, cols, score_cols);
            min_score = std::min(min_score, score);
            beta = std::min(beta, min_score);
            if (beta <= alpha) break;
        }
        score_to_store = min_score;
    }

    TranspositionTbl new_entry;
    new_entry.evaluation_score = score_to_store;
    new_entry.search_depth = depth; 
    if (score_to_store <= original_alpha) {
        new_entry.bound_type = TTFlag::UPPER_BOUND;
    } else if (score_to_store >= beta) {
        new_entry.bound_type = TTFlag::LOWER_BOUND;
    } else {
        new_entry.bound_type = TTFlag::EXACT;
    }
    transposition_table[tt_hash] = entry;

    return score_to_store;
}

// ---- IMPLEMENTATION OF StudentAgent ----

StudentAgent::StudentAgent(std::string player_side) 
    : side_str_(std::move(player_side)), 
      prng(rd()), 
      heuristic_evaluator(1.0, -2.3)
{
    side_ = playerFromStr(side_str_);
    opp_side_ = opponent(side_);
    
    recent_board_hashes_.clear();
    stalemate_repeat_count_ = 0;
}

// ---- [NEWLY ADDED FUNCTION] ----
// The hardcode is wrong, draw and check
// void StudentAgent::init_opening_book() {
//     // --- CIRCLE'S MOVES ---
//     std::vector<Move> circle_moves;
//     circle_moves.emplace_back("flip", std::vector<int>{6, 9}, std::vector<int>{6, 9}, std::vector<int>{}, "horizontal");
//     circle_moves.emplace_back("flip", std::vector<int>{7, 9}, std::vector<int>{7, 9}, std::vector<int>{}, "horizontal");
//     circle_moves.emplace_back("flip", std::vector<int>{8, 9}, std::vector<int>{8, 9}, std::vector<int>{}, "horizontal");
//     circle_moves.emplace_back("flip", std::vector<int>{5, 9}, std::vector<int>{5, 9}, std::vector<int>{}, "vertical");
//     circle_moves.emplace_back("flip", std::vector<int>{8, 8}, std::vector<int>{8, 8}, std::vector<int>{}, "vertical");
//     circle_moves.emplace_back("move", std::vector<int>{8, 8}, std::vector<int>{11, 9});
//     circle_moves.emplace_back("move", std::vector<int>{8, 9}, std::vector<int>{11, 0});
//     circle_moves.emplace_back("move", std::vector<int>{5, 9}, std::vector<int>{6, 0});
//     circle_moves.emplace_back("move", std::vector<int>{7, 9}, std::vector<int>{6, 2});
//     circle_moves.emplace_back("flip", std::vector<int>{4, 9}, std::vector<int>{4, 9}, std::vector<int>{}, "horizontal");
//     circle_moves.emplace_back("move", std::vector<int>{3, 9}, std::vector<int>{4, 2});
//     circle_moves.emplace_back("move", std::vector<int>{4, 8}, std::vector<int>{5, 2});
//     opening_book_moves_[OWNER::CIRCLE] = std::move(circle_moves);

//     // --- SQUARE'S MOVES ---
//     std::vector<Move> square_moves;
//     square_moves.emplace_back("flip", std::vector<int>{6, 3}, std::vector<int>{6, 3}, std::vector<int>{}, "horizontal");
//     square_moves.emplace_back("flip", std::vector<int>{7, 3}, std::vector<int>{7, 3}, std::vector<int>{}, "horizontal");
//     square_moves.emplace_back("flip", std::vector<int>{8, 3}, std::vector<int>{8, 3}, std::vector<int>{}, "horizontal");
//     square_moves.emplace_back("flip", std::vector<int>{5, 3}, std::vector<int>{5, 3}, std::vector<int>{}, "vertical");
//     square_moves.emplace_back("flip", std::vector<int>{8, 4}, std::vector<int>{8, 4}, std::vector<int>{}, "vertical");
//     square_moves.emplace_back("move", std::vector<int>{8, 4}, std::vector<int>{11, 3});
//     square_moves.emplace_back("move", std::vector<int>{8, 3}, std::vector<int>{11, 12});
//     square_moves.emplace_back("move", std::vector<int>{5, 3}, std::vector<int>{6, 12});
//     square_moves.emplace_back("move", std::vector<int>{7, 3}, std::vector<int>{6, 10});
//     square_moves.emplace_back("flip", std::vector<int>{4, 3}, std::vector<int>{4, 3}, std::vector<int>{}, "horizontal");
//     square_moves.emplace_back("move", std::vector<int>{3, 3}, std::vector<int>{4, 10});
//     square_moves.emplace_back("move", std::vector<int>{4, 4}, std::vector<int>{5, 10});
//     opening_book_moves_[OWNER::SQUARE] = std::move(square_moves);
// }
// ---- [END OF NEWLY ADDED FUNCTION] ----


// ---- [NEWLY ADDED FUNCTION] ----
// Helper: strict equality for moves (includes optional orientation and pushed_to)
static bool opening_move_equals(const Move &a, const Move &b) {
    if (a.action != b.action) return false;
    if (a.from != b.from) return false;
    if (a.to != b.to) return false;
    if (a.pushed_to != b.pushed_to) return false;

    // Both optionals: either both not set, or both set and equal strings
    if (a.orientation.has_value() != b.orientation.has_value()) return false;
    if (a.orientation.has_value() && b.orientation.has_value() && *a.orientation != *b.orientation) return false;

    return true;
}

Move StudentAgent::select_stalemate_breaker(const SearchManager& search_mgr,
                                            const CellMap& board,
                                            int rows, int cols,
                                            const std::vector<int>& score_cols,
                                            const std::vector<Move>& legal_moves) const {
    if (legal_moves.empty()) return Move{};

    // prefer flips/rotates first (they often change board topology without pushing)
    for (const auto &m : legal_moves) {
        if (m.action == "flip" || m.action == "rotate") {
            CellMap nb = BoardSimulator::get_next_board_state(board, m);
            uint64_t nh = search_mgr.compute_board_hash(nb, rows, cols);
            if (recent_board_hashes_.empty() || nh != recent_board_hashes_.back()) {
                std::cerr << "[STALMATE_BREAKER] Choosing flip/rotate breaker\n";
                return m;
            }
        }
    }

    // next: prefer a push/move that results in a different board hash
    for (const auto &m : legal_moves) {
        CellMap nb = BoardSimulator::get_next_board_state(board, m);
        uint64_t nh = search_mgr.compute_board_hash(nb, rows, cols);
        if (recent_board_hashes_.empty() || nh != recent_board_hashes_.back()) {
            std::cerr << "[STALMATE_BREAKER] Choosing move/push breaker\n";
            return m;
        }
    }

    // last resort: return the first legal move (nothing else changed)
    std::cerr << "[STALMATE_BREAKER] No breaker move found (falling back)\n";
    return legal_moves.front();
}

// ---- [END OF NEWLY ADDED FUNCTION] ----



void StudentAgent::set_heuristic_weights(double weight_a, double weight_b) {
    heuristic_evaluator.adjust_weighting_factors(weight_a, weight_b);
}

double StudentAgent::evaluate_with_method(const Board& py_board, int rows, int cols, const std::vector<int>& score_cols, std::string_view method) const {
    CellMap board = convert_pyboard_to_fastboard(py_board, rows, cols);
    return heuristic_evaluator.compute_position_value(board, side_, rows, cols, score_cols, method);
}

Move StudentAgent::choose(const Board& py_board, int rows, int cols, const std::vector<int>& score_cols, float current_player_time, float opponent_time) {

    CellMap board = convert_pyboard_to_fastboard(py_board, rows, cols);

    
    GameTreeExplorer search_manager(*this);

    // --- Stalemate detection: record board-only hash and detect repeating pattern ---
    uint64_t board_hash = search_manager.compute_board_hash(board, rows, cols); // board configuration only
    recent_board_hashes_.push_back(board_hash);
    if (recent_board_hashes_.size() > RECENT_HISTORY_LIMIT) recent_board_hashes_.pop_front();

    // Check "board repeats after 2 moves from each player" pattern:
    // i.e. current board equals board two of our turns ago -> increment repeat counter
    if (recent_board_hashes_.size() >= 3) {
        size_t n = recent_board_hashes_.size();
        if (recent_board_hashes_[n - 1] == recent_board_hashes_[n - 3]) {
            ++stalemate_repeat_count_;
            std::cerr << "[STALMATE] Repetition detected (count=" << stalemate_repeat_count_ << ")\n";
        } else {
            stalemate_repeat_count_ = 0;
        }
    }

    // If stalemate pattern has repeated STALEMATE_THRESHOLD times, attempt to pick a breaker move now.
    if (stalemate_repeat_count_ >= STALEMATE_THRESHOLD) {
        std::cerr << "[STALMATE] Pattern reached threshold. Attempting to break cycle...\n";

        auto legal_moves = MoveGenerator::calculate_possible_actions(board, side_, rows, cols, score_cols);
        Move breaker = select_stalemate_breaker(search_manager, board, rows, cols, score_cols, legal_moves);
        if (breaker.action != "none") {
            // reset the detection state after we break the cycle
            stalemate_repeat_count_ = 0;
            recent_board_hashes_.clear();
            std::cerr << "[STALMATE] Breaker move selected, returning immediately.\n";
            return breaker;
        } else {
            std::cerr << "[STALMATE] Couldn't find breaker move, proceeding with normal search.\n";
        }
    }

    // Hash includes player-to-move to distinguish positions (kept for anti-repetition uses)
    uint64_t current_hash = search_manager.compute_state_hash(board, side_, rows, cols);

    Move best_action = search_manager.find_best_move(board, rows, cols, score_cols, current_player_time);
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