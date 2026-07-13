#ifndef MAZE_GENERATOR_H
#define MAZE_GENERATOR_H

#include "helpers.h"

#include <cmath>
#include <algorithm>
#include <random>
#include <functional>
#include <unordered_set>
#include <set>
#include <array>

const int maze_offset = 1;

const int INVALID_CELL = -1;
const int EMPTY_CELL = 0;
const int WALL_CELL = 1;
const int START_CELL = 10;

// Object codes written into `grid` by generate_maze_with_doors (in addition to
// EMPTY_CELL=SPACE and WALL_CELL). Colored doors/keys are BASE+door_num+1.
const int DOOR_OBJ = 2;   // undifferentiated door marker; colored -> 3,4,5
const int KEY_OBJ = 10;   // colored keys -> 11,12,13
const int EXIT_OBJ = 20;
const int AGENT_OBJ = 30;

class Maze_Generator {
private:
    int find_id_of_set(int);

public:
    int maze_width = 0;
    int maze_height = 0;
    int array_width = 0;
    int array_height = 0;

    // Main grid
    std::vector<int> grid;

    // Sets
    int num_free_cells;
    std::vector<int> cell_sets_ranks;
    std::vector<int> cell_sets_indices;
    std::unordered_set<int> free_cell_set;
    std::vector<int> free_cells;

    void set_free_cell(int x, int y);

    // Row major
    int get_index(int x, int y) const {
        return y + array_height * x;
    }

    std::pair<int, int> get_position(int index) {
        return std::make_pair(index / array_height, index % array_height);
    }

    int get(int x, int y) const {
        if (x < 0 || y < 0 || x >= array_width || y >= array_height)
            return 1; // Out of bounds is wall

        return grid[get_index(x, y)];
    }

    // Van Neumann neighborhood
    std::vector<int> get_neighbor_indices(int x, int y) const;

    // Generators
    void generate_maze(int maze_width, int maze_height, std::mt19937 &rng);
    void generate_maze_no_dead_ends(int maze_width, int maze_height, std::mt19937 &rng);

    // Generate a maze then place num_doors locked doors, one key per door in a
    // region reachable before its door (guaranteeing solvability), plus an exit
    // and an agent start cell. Ported from the original OpenAI Procgen MazeGen.
    // Writes DOOR/KEY/EXIT/AGENT object codes into `grid`. Returns the actual
    // number of doors placed (may be < num_doors if too few forks exist).
    int generate_maze_with_doors(int maze_dim, int num_doors, std::mt19937 &rng);

    // Place Objects
    void place_object(int obj_type, std::mt19937 &rng);

private:
    // Helpers for generate_maze_with_doors (operate on flat column-major indices)
    void get_type_neighbors(int idx, int type, std::vector<int> &out) const;
    int expand_to_type(std::set<int> &s0, std::set<int> &s1, int type);
    std::vector<int> filter_type(int type) const;
};

#endif
