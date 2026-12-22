#include "maze.hpp"

#include <array>

int normalize_grid_size(int size)
{
    if (size < 5) return 5;
    return (size & 1) ? size : size + 1;
}

static const std::array<const char *, GENERATOR_COUNT> GENERATORS = {
    "binary-tree",
    "sidewinder",
    "recursive",
    "wilson",
    "prim",
    "eller",
};

static const std::array<const char *, SOLVER_COUNT> SOLVERS = {
    "bfs",
    "dfs",
    "astar",
    "pruned-dfs",
};

const char *generator_name(int generator)
{
    return generator >= 0 && generator < GENERATOR_COUNT
        ? GENERATORS[generator]
        : "";
}

const char *solver_name(int solver)
{
    return solver >= 0 && solver < SOLVER_COUNT
        ? SOLVERS[solver]
        : "";
}

int find_generator(const std::string &name)
{
    for (int i = 0; i < GENERATOR_COUNT; i++)
        if (name == GENERATORS[i]) return i;
    return -1;
}

int find_solver(const std::string &name)
{
    for (int i = 0; i < SOLVER_COUNT; i++)
        if (name == SOLVERS[i]) return i;
    return -1;
}
