#include "maze_generator.h"

struct Wall {
    int x1;
    int y1;
    int x2;
    int y2;
};

std::vector<int> Maze_Generator::get_neighbor_indices(int x, int y) const {
    std::vector<int> neighbors;

    for (int dx = -1; dx <= 1; dx += 2) {
        int nx = x + dx;

        if (nx < 0 || nx >= array_width)
            continue;

        neighbors.push_back(get_index(nx, y));
    }

    for (int dy = -1; dy <= 1; dy += 2) {
        int ny = y + dy;

        if (ny < 0 || ny >= array_width)
            continue;

        neighbors.push_back(get_index(x, ny));
    }

    return neighbors;
}

void Maze_Generator::set_free_cell(int x, int y) {
    grid[get_index(x + maze_offset, y + maze_offset)] = EMPTY_CELL; // Space

    int cell_index = y + maze_height * x;

    if (free_cell_set.find(cell_index) == free_cell_set.end()) {
        free_cells[num_free_cells] = cell_index;
        free_cell_set.insert(cell_index);

        num_free_cells++;
    }
}

int Maze_Generator::find_id_of_set(int cell) {
    int curr_cell = cell;
    while (cell_sets_indices[curr_cell] != curr_cell) {
        curr_cell = cell_sets_indices[curr_cell] = cell_sets_indices[cell_sets_indices[curr_cell]];
    }
    return curr_cell;
}

void Maze_Generator::generate_maze(int maze_width, int maze_height, std::mt19937 &rng) {
    this->maze_width = maze_width;
    this->maze_height = maze_height;
    array_width = maze_width + 2*maze_offset; // Padding
    array_height = maze_height + 2*maze_offset; // Padding

    cell_sets_ranks.resize(array_width * array_height);
    cell_sets_indices.resize(array_width * array_height);
    free_cells.resize(array_width * array_height);
    grid.clear();
    grid.resize(array_width * array_height);

    // Clear to wall
    std::fill(grid.begin(), grid.end(), WALL_CELL); // Wall

    // Corner
    grid[get_index(maze_offset, maze_offset)] = EMPTY_CELL;

    std::vector<Wall> walls;

    // Clear
    num_free_cells = 0;
    free_cell_set.clear();

    cell_sets_indices[0] = 0;
    cell_sets_ranks[0] = 0;

    int maze_size = maze_width * maze_height;

    for (int i = 1; i < maze_size; i++) {
        cell_sets_indices[i] = i;
        cell_sets_ranks[i] = 0;
    }

    for (int i = 1; i < maze_width; i += 2) {
        for (int j = 0; j < maze_height; j += 2) {
            if (i > 0 && i < maze_width - 1)
                walls.push_back({ i - 1, j, i + 1, j });
        }
    }

    for (int i = 0; i < maze_width; i += 2) {
        for (int j = 1; j < maze_height; j += 2) {
            if (j > 0 && j < maze_height - 1)
                walls.push_back({ i, j - 1, i, j + 1 });
        }
    }

    while (walls.size() > 0) {
        std::uniform_int_distribution<int> n_dist(0, walls.size() - 1);

        int n = n_dist(rng);

        Wall wall = walls[n];

        int s0_index = find_id_of_set(wall.y1 + maze_height * wall.x1);
        int s1_index = find_id_of_set(wall.y2 + maze_height * wall.x2);

        int x0 = (wall.x1 + wall.x2) / 2;
        int y0 = (wall.y1 + wall.y2) / 2;
        int center = y0 + maze_height * x0;

        bool can_remove = (get(x0 + maze_offset, y0 + maze_offset) == WALL_CELL) && (s0_index != s1_index);

        if (can_remove) {
            set_free_cell(wall.x1, wall.y1);
            set_free_cell(x0, y0);
            set_free_cell(wall.x2, wall.y2);

            // Union by rank
            if (cell_sets_ranks[s0_index] > cell_sets_ranks[s1_index]) {
                cell_sets_indices[s1_index] = s0_index;
                cell_sets_indices[center] = s0_index;
            } else {
                cell_sets_indices[s0_index] = s1_index;
                cell_sets_indices[center] = s1_index;
                if (cell_sets_ranks[s0_index] == cell_sets_ranks[s1_index]) {
                    cell_sets_ranks[s1_index]++;
                }
            }
        }

        walls.erase(walls.begin() + n);
    }
}

void Maze_Generator::generate_maze_no_dead_ends(int maze_width, int maze_height, std::mt19937 &rng) {
    generate_maze(maze_width, maze_height, rng);

    std::vector<int> adj_space;
    std::vector<int> adj_wall;

    int array_size = array_width * array_height;

    for (int i = 0; i < array_size; i++) {
        if (grid[i] == 0) { // Space
            std::vector<int> neighbors = get_neighbor_indices(i / array_height, i % array_height);

            int num_adjacent_spaces = 0;

            for (int n = 0; n < neighbors.size(); n++) {
                if (grid[neighbors[n]] == 0) // Space
                    num_adjacent_spaces++;
            }

            if (num_adjacent_spaces == 1) {
                int num_adjacent_walls = 0;

                for (int n = 0; n < neighbors.size(); n++) {
                    if (grid[neighbors[n]] == 1) // Wall
                        num_adjacent_walls++;
                }

                if (num_adjacent_walls > 0) {
                    std::uniform_int_distribution<int> n_dist(0, num_adjacent_walls - 1);

                    int n = n_dist(rng);

                    while (grid[neighbors[n]] != 1)
                        n++;

                    grid[neighbors[n]] = 0; // Set space randomly
                }
            }
        }
    }
}

// -------------------- Door maze (ported from original MazeGen) --------------------

void Maze_Generator::get_type_neighbors(int idx, int type, std::vector<int> &out) const {
    out.clear();

    int x = idx / array_height;
    int y = idx % array_height;

    const int dxs[4] = { -1, 1, 0, 0 };
    const int dys[4] = { 0, 0, -1, 1 };

    for (int k = 0; k < 4; k++) {
        int nx = x + dxs[k];
        int ny = y + dys[k];

        if (nx < 0 || ny < 0 || nx >= array_width || ny >= array_height)
            continue;

        int nidx = get_index(nx, ny);

        if (grid[nidx] == type)
            out.push_back(nidx);
    }
}

// BFS outward from s0 through SPACE cells (accumulated into s1) until a cell
// with a `type` neighbor is found; returns that neighbor's index (or -1).
int Maze_Generator::expand_to_type(std::set<int> &s0, std::set<int> &s1, int type) {
    std::set<int> curr = s0;

    std::vector<int> target_elems;
    std::vector<int> adj_space;

    while (!curr.empty()) {
        std::set<int> next;

        for (int elem : curr) {
            get_type_neighbors(elem, type, target_elems);
            get_type_neighbors(elem, EMPTY_CELL, adj_space); // SPACE

            for (int j : adj_space) {
                if (s0.find(j) == s0.end() && s1.find(j) == s1.end()) {
                    next.insert(j);
                    s1.insert(j);
                }
            }

            if (!target_elems.empty())
                return target_elems[0];
        }

        curr = next;
    }

    return -1;
}

std::vector<int> Maze_Generator::filter_type(int type) const {
    std::vector<int> found;

    int n = array_width * array_height;

    for (int i = 0; i < n; i++)
        if (grid[i] == type)
            found.push_back(i);

    return found;
}

int Maze_Generator::generate_maze_with_doors(int maze_dim, int num_doors, std::mt19937 &rng) {
    generate_maze(maze_dim, maze_dim, rng);

    // Forks: SPACE cells with more than 2 SPACE neighbors (junctions)
    std::vector<int> forks;
    std::vector<int> adj_space;

    int n = array_width * array_height;

    for (int i = 0; i < n; i++) {
        if (grid[i] == EMPTY_CELL) {
            get_type_neighbors(i, EMPTY_CELL, adj_space);

            if ((int)adj_space.size() > 2)
                forks.push_back(i);
        }
    }

    // Choose num_doors distinct forks as undifferentiated doors
    std::shuffle(forks.begin(), forks.end(), rng);

    if ((int)forks.size() < num_doors)
        num_doors = (int)forks.size();

    for (int i = 0; i < num_doors; i++)
        grid[forks[i]] = DOOR_OBJ;

    // Choose an agent cell: a SPACE cell not adjacent to a door (so there is
    // room for its key)
    int agent_cell = -1;
    {
        std::vector<int> space_cells = filter_type(EMPTY_CELL);

        if (space_cells.empty())
            return 0; // Degenerate maze; nothing to place

        std::vector<int> door_neighbors;
        std::uniform_int_distribution<int> d(0, (int)space_cells.size() - 1);

        for (int attempts = 0; attempts < 10000; attempts++) {
            agent_cell = space_cells[d(rng)];
            get_type_neighbors(agent_cell, DOOR_OBJ, door_neighbors);

            if (door_neighbors.empty())
                break;
        }
    }

    grid[agent_cell] = AGENT_OBJ;

    std::set<int> s0;
    s0.insert(agent_cell);

    for (int door_num = 0; door_num < num_doors + 1; door_num++) {
        std::set<int> s1;
        int found_door = -1;

        if (door_num < num_doors) {
            found_door = expand_to_type(s0, s1, DOOR_OBJ);

            if (found_door >= 0)
                grid[found_door] = DOOR_OBJ + door_num + 1; // colored door

            s0.insert(s1.begin(), s1.end());
        }

        expand_to_type(s0, s1, -999); // -999 matches nothing -> fill s1 with reachable space

        std::vector<int> space_cells(s1.begin(), s1.end());

        if (space_cells.empty())
            space_cells.assign(s0.begin(), s0.end()); // Fallback (tiny region)

        std::uniform_int_distribution<int> d(0, (int)space_cells.size() - 1);
        int key_cell = space_cells[d(rng)];

        grid[key_cell] = (door_num == num_doors) ? EXIT_OBJ : (KEY_OBJ + door_num + 1);

        s0.insert(s1.begin(), s1.end());

        if (found_door >= 0)
            s0.insert(found_door);
    }

    // Any door never reached by the BFS (uncolored) becomes open space so it
    // does not render as an invalid tile.
    for (int i = 0; i < n; i++)
        if (grid[i] == DOOR_OBJ)
            grid[i] = EMPTY_CELL;

    return num_doors;
}

void Maze_Generator::place_object(int obj_type, std::mt19937 &rng) {
    std::uniform_int_distribution<int> n_dist(0, num_free_cells - 1);
    int free_cell_idx = n_dist(rng);

    while (free_cells[free_cell_idx] == INVALID_CELL || free_cells[free_cell_idx] == START_CELL) {
        free_cell_idx = n_dist(rng);
    }

    int obj_cell = free_cells[free_cell_idx];
    free_cells[free_cell_idx] = INVALID_CELL;

    grid[get_index(obj_cell / maze_height + maze_offset, obj_cell % maze_height + maze_offset)] = obj_type;
}
