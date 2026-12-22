#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

/*
 * 迷宫网格与分类编号
 */
struct Maze
{
    int w = 0;
    int h = 0;
    int start = -1;
    int end = -1;
    std::vector<std::uint8_t> wall; // 1:墙 0:通路

    int index(int row, int col) const { return row * w + col; }

    bool is_inside(int row, int col) const
    {
        return row >= 0 && row < h && col >= 0 && col < w;
    }
    
    bool is_open(int row, int col) const
    {
        return is_inside(row, col) && !wall[index(row, col)];
    }

    bool is_room(int row, int col) const
    {
        return row > 0 && row < h - 1 &&
               col > 0 && col < w - 1 &&
               (row & 1) && (col & 1);
    }

    bool is_wall_node(int row, int col) const
    {
        return !(row & 1) && !(col & 1);
    }
};

constexpr int GENERATOR_COUNT = 6;
constexpr int SOLVER_COUNT = 4;

enum Generator
{
    BT,
    SIDEWINDER,
    RECURSIVE,
    WILSON,
    PRIM,
    ELLER
};

enum Solver
{
    BFS,
    DFS,
    ASTAR,
    FLOOD_PRUNED_DFS
};

enum EndpointMode
{
    FIXED_ENDPOINTS,
    RANDOM_ENDPOINTS
};

enum LimitedMode
{
    RIGHT_HAND,
    PRUNED_DFS,
    LIMITED_ASTAR,
    VALUE_GUIDED,
    REVERSE_DP
};

/*
 * 算法返回值
 */
struct GenResult
{
    Maze maze;
    long long ns;
};

enum SearchEventKind
{
    SEARCH_ENQUEUE,
    SEARCH_VISIT,
    SEARCH_BACKTRACK
};

struct SearchEvent
{
    int kind = SEARCH_ENQUEUE;
    int cell = -1;
    int visited = 0;
    int frontier = 0;
    int edge = -1;
};

struct PathResult
{
    bool found = false;
    std::vector<int> path;
    std::vector<SearchEvent> events;
    int visited = 0;
    int peak = 0;
    int backtracks = 0;
    long long ns = 0;
    std::size_t bytes = 0;
};

struct PathMetrics
{
    int expanded_steps = 0;
    int room_steps = 0;
    int decisions = 0;
    double tortuosity = 0;
};

struct ControlledGenResult
{
    Maze maze;
    double target_difficulty = 0;
    double difficulty = 0;
    double difficulty_error = 0;
    int candidates = 0;
    int endpoint_distance = 0;
    int path_steps = 0;
    int decisions = 0;
    double tortuosity = 0;
    long long ns = 0;
};

struct LimitedResult
{
    bool found = false;
    int moves = 0;
    int revisits = 0;
    int observed = 0;
    int replans = 0;
    int pruned = 0;
    int shortest = 0;
    std::vector<int> path;
};

/*
 * 公开算法接口
 */
int normalize_grid_size(int size);

const char *generator_name(int generator);
const char *solver_name(int solver);
int find_generator(const std::string &name);
int find_solver(const std::string &name);

GenResult run_generator(
    int width,
    int height,
    std::uint32_t seed,
    int generator,
    EndpointMode endpoint_mode = FIXED_ENDPOINTS);

ControlledGenResult run_generator_controlled(
    int width,
    int height,
    std::uint32_t seed,
    double target_difficulty,
    int candidate_count = 24);

PathResult run_solver(
    const Maze &maze,
    int solver,
    int direction_rotation = 0,
    bool record_events = false);

PathMetrics analyze_path(const Maze &maze, const std::vector<int> &path);

std::vector<std::uint8_t> front_visible_cells(
    const Maze &maze,
    int origin);
std::pair<std::vector<int>, int> apply_path(
    const Maze &maze,
    const std::string &path);
LimitedResult limited_run(const Maze &maze, LimitedMode mode);

std::string maze_to_ascii(
    const Maze &maze,
    const std::string &path);
bool parse_ascii(
    const std::string &input,
    Maze &maze,
    std::string &path,
    std::string &error);
std::string validate_maze(const Maze &maze);
