#pragma once

#include "maze.hpp"

#include <array>

/*
 * 以下内容只供 C++ 实现共享，不属于前端公开接口。
 *
 * 算法源码统一约定：
 * - 二维位置使用 row/col，扁平数组位置使用 cell；
 * - 四方向循环使用 direction，方向轮换偏移使用 offset；
 * - 需要坐标或方向时使用下标循环，只处理容器元素时使用 range-for。
 */
struct Rng
{
    uint32_t state;

    explicit Rng(uint32_t seed) : state(seed ? seed : 1) {}

    uint32_t next()
    {
        uint32_t value = state;
        value ^= value << 13;
        value ^= value >> 17;
        value ^= value << 5;
        return state = value;
    }

    int pick(int count)
    {
        return count <= 1 ? 0 : int(next() % count);
    }

    double unit()
    {
        return next() / double(UINT32_MAX);
    }
};

const std::array<int, 4> DR = {-1, 0, 1, 0};
const std::array<int, 4> DC = {0, 1, 0, -1};

/*
 * 在当前认知地图上判断视野边界出口是否还能把盲点接到终点。
 * 只把已知墙和本出口本身从乐观通路中排除；访问历史不属于地图。
 * 不可行出口在 blocked_exit 对应的中间边位下标处记为 1。
 */
void mark_infeasible_exits(
    const Maze &maze,
    const std::vector<std::uint8_t> &known,
    std::vector<std::uint8_t> &blocked_exit);

/*
 * 把可行性判断收缩到当前位置的下一步决策。
 * 对一个已知开放的直接移动，暂时删除该步本身；若落点不能在乐观图中
 * 继续到达终点，这一步只能原路返回，因此把对应边位标为不可行。
 */
void mark_infeasible_decisions(
    const Maze &maze,
    const std::vector<std::uint8_t> &known,
    int origin,
    std::vector<std::uint8_t> &blocked_step);

int flood_count(const Maze &maze, int start);
int open_degree(const Maze &maze, int cell);
struct PrunedDfsDifficulty
{
    int solution_edges = 0;
    int side_branch_edges = 0;
    double ratio = 0;
};

PrunedDfsDifficulty analyze_pruned_dfs_difficulty(const Maze &maze);
double difficulty_coefficient(
    const Maze &maze,
    const PathMetrics &path);
LimitedResult limited_run_tuned(
    const Maze &maze,
    int q_information,
    int q_novelty,
    int v_exits,
    int v_mean_value,
    int exploration_weight = 0);
LimitedResult limited_run_exploration_tuned(
    const Maze &maze,
    bool weighted,
    int q_information,
    int q_novelty,
    int v_exits,
    int v_mean_value,
    int exploration_weight);
LimitedResult limited_run_reverse_value_tuned(
    const Maze &maze,
    int value_model,
    int decay,
    int reward_weight,
    int unknown_step_cost = 8);
LimitedResult limited_run_pruning_ablation(
    const Maze &maze,
    LimitedMode mode,
    bool use_pruning);
