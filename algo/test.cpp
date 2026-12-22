#include "src/internal.hpp"

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

using namespace std;

namespace
{
bool expect(bool condition, const string &message)
{
    if (condition) return true;
    cerr << "测试失败：" << message << '\n';
    return false;
}

bool test_exit_feasibility()
{
    Maze maze;
    maze.w = 7;
    maze.h = 3;
    maze.wall.assign(maze.w * maze.h, 0);
    maze.end = maze.index(1, 5);

    // 三个房间里只有 p 与盲点 b 之间的出口 x 已知开放。
    vector<uint8_t> known(maze.wall.size(), 2);
    int waiting = maze.index(1, 1);
    int exit = maze.index(1, 2);
    int blind = maze.index(1, 3);
    int onward_edge = maze.index(1, 4);
    known[waiting] = 1;
    known[exit] = 1;
    known[blind] = 0;
    known[maze.end] = 1;
    known[onward_edge] = 0;

    vector<uint8_t> blocked_exit(maze.wall.size());
    mark_infeasible_exits(maze, known, blocked_exit);
    bool ok = expect(
        blocked_exit[exit] == 0,
        "盲点能经另一条乐观路线到达终点时，出口不应被剪枝");

    // 盲点通往终点的其它边已经确认是墙，进入出口后只能原路返回。
    known[onward_edge] = 2;
    mark_infeasible_exits(maze, known, blocked_exit);
    ok &= expect(
        blocked_exit[exit] == 1,
        "盲点离开本出口后无法在乐观图中到达终点时，出口应被当作墙");
    return ok;
}

bool test_pruned_dfs_difficulty_partition()
{
    bool ok = true;
    for (int generator : {RECURSIVE, WILSON, ELLER})
    {
        GenResult generated = run_generator(
            31, 23, 20261200, generator, RANDOM_ENDPOINTS);
        PrunedDfsDifficulty result =
            analyze_pruned_dfs_difficulty(generated.maze);
        int rooms = ((generated.maze.w - 1) / 2) *
                    ((generated.maze.h - 1) / 2);
        ok &= expect(
            result.solution_edges + result.side_branch_edges == rooms - 1,
            "剪枝后的解路径与侧枝必须恰好划分生成树的 V-1 条边");
        double expected = result.solution_edges == 0
            ? 0
            : double(result.side_branch_edges) /
              double(result.solution_edges);
        ok &= expect(
            result.ratio == expected,
            "难度比值必须等于侧枝总长度除以解路径长度");
    }
    return ok;
}

bool test_decision_contraction()
{
    Maze maze;
    maze.w = 7;
    maze.h = 5;
    maze.wall.assign(maze.w * maze.h, 0);
    maze.end = maze.index(3, 5);
    vector<uint8_t> known(maze.wall.size(), 2);

    int origin = maze.index(1, 1);
    int dead_room = maze.index(1, 3);
    int dead_edge = maze.index(1, 2);
    known[origin] = 1;
    known[dead_room] = 1;
    known[dead_edge] = 1;

    // 起点向下仍有已知道路通向终点；向右进入的是已经完全看清的死胡同。
    known[maze.index(2, 1)] = 1;
    known[maze.index(3, 1)] = 1;
    known[maze.index(3, 2)] = 1;
    known[maze.index(3, 3)] = 1;
    known[maze.index(3, 4)] = 1;
    known[maze.end] = 1;

    vector<uint8_t> blocked_step(maze.wall.size());
    mark_infeasible_decisions(
        maze, known, origin, blocked_step);
    bool ok = expect(
        blocked_step[dead_edge] == 1,
        "通向已知死胡同的立即移动必须被收缩后的剪枝阻止");
    ok &= expect(
        blocked_step[maze.index(2, 1)] == 0,
        "落点仍可继续到达终点的立即移动必须保留");
    return ok;
}

bool test_exploration_reaches_goal()
{
    bool ok = true;
    const vector<pair<int, uint32_t>> cases = {
        {11, 42},
        {11, 43},
        {11, 44},
        {31, 20261200},
        {31, 20261201},
    };
    for (const auto &[size, seed] : cases)
    {
        GenResult generated = run_generator(
            size,
            size == 11 ? 7 : 23,
            seed,
            WILSON,
            FIXED_ENDPOINTS);
        for (int mode = RIGHT_HAND; mode <= REVERSE_DP; ++mode)
        {
            LimitedResult result = limited_run(
                generated.maze, LimitedMode(mode));
            ok &= expect(
                result.found &&
                    result.path.size() == size_t(result.moves + 1),
                "每种探索策略都应按实际移动顺序到达终点");
            if (mode == VALUE_GUIDED || mode == REVERSE_DP)
                ok &= expect(
                    result.replans == result.moves,
                    "每步重规划策略每次只决定并执行一个下一步方向");
        }

        for (LimitedMode mode : {LIMITED_ASTAR, VALUE_GUIDED})
        {
            LimitedResult with_pruning =
                limited_run_pruning_ablation(
                    generated.maze, mode, true);
            LimitedResult without_pruning =
                limited_run_pruning_ablation(
                    generated.maze, mode, false);
            ok &= expect(
                with_pruning.found &&
                    with_pruning.path == without_pruning.path &&
                    with_pruning.moves == without_pruning.moves,
                "出口剪枝不能改变同一乐观地图上的规划路线");
        }
    }
    return ok;
}

bool test_flood_pruned_dfs_matches_bfs()
{
    bool ok = true;
    const vector<pair<int, uint32_t>> cases = {
        {11, 20261200},
        {31, 20261200},
        {31, 20261201},
        {31, 20261202},
    };
    for (auto [size, seed] : cases)
    {
        GenResult generated = run_generator(
            size,
            size == 11 ? 7 : 23,
            seed,
            WILSON,
            RANDOM_ENDPOINTS);
        PathResult bfs = run_solver(generated.maze, BFS);
        for (int rotation = 0; rotation < 4; rotation++)
        {
            PathResult topology = run_solver(
                generated.maze, FLOOD_PRUNED_DFS, rotation, true);
            ok &= expect(
                topology.found &&
                    topology.path == bfs.path &&
                    !topology.events.empty(),
                "泛洪剪枝 DFS 必须保持 BFS 路径并记录可播放事件");
        }
    }
    return ok;
}
} // namespace

int main()
{
    if (!test_exit_feasibility() ||
        !test_pruned_dfs_difficulty_partition() ||
        !test_decision_contraction() ||
        !test_exploration_reaches_goal() ||
        !test_flood_pruned_dfs_matches_bfs())
        return 1;

    GenResult result = run_generator(
        11,
        7,
        42,
        RECURSIVE,
        FIXED_ENDPOINTS);
    string validation = validate_maze(result.maze);
    if (!validation.empty())
    {
        cerr << "生成结果无效：" << validation << '\n';
        return 1;
    }

    cout
        << "generator=recursive size="
        << result.maze.w << 'x' << result.maze.h
        << " seed=42 endpoints=fixed\n";
    cout << maze_to_ascii(result.maze, "");
    return 0;
}
