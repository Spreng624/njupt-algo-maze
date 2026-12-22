#include "internal.hpp"

#include <algorithm>

using namespace std;

// 从起点泛洪，统计与起点连通的可通行格数量。
int flood_count(const Maze &m, int start)
{
    vector<uint8_t> seen(m.wall.size());
    vector<int> queue{start};
    seen[start] = 1;
    for (size_t head = 0; head < queue.size(); ++head)
    {
        int cell = queue[head];
        int row = cell / m.w;
        int col = cell % m.w;
        for (int direction = 0; direction < 4; ++direction)
        {
            int next_row = row + DR[direction];
            int next_col = col + DC[direction];
            if (!m.is_open(next_row, next_col)) continue;
            int next = m.index(next_row, next_col);
            if (!seen[next]) seen[next] = 1, queue.push_back(next);
        }
    }
    return int(queue.size());
}

// 房间度数等于它与周围房间之间已打开边位的数量。
int open_degree(const Maze &m, int cell)
{
    int row = cell / m.w;
    int col = cell % m.w;
    int degree = 0;
    for (int direction = 0; direction < 4; ++direction)
    {
        degree += m.is_open(
            row + DR[direction],
            col + DC[direction]);
    }
    return degree;
}

PathMetrics analyze_path(const Maze &m, const vector<int> &path)
{
    PathMetrics out;
    if (path.empty()) return out;
    out.expanded_steps = int(path.size()) - 1;

    int last_direction = -1;
    int previous_room = -1;
    int turns = 0;
    for (int cell : path)
    {
        int row = cell / m.w;
        int col = cell % m.w;
        if (!m.is_room(row, col)) continue;

        // 只在房间级统计；边位只承担连接，不能误算成一次分叉或转向。
        if (open_degree(m, cell) >= 3) out.decisions++;
        if (previous_room >= 0)
        {
            int previous_row = previous_room / m.w;
            int previous_col = previous_room % m.w;
            int direction =
                row < previous_row ? 0
              : col > previous_col ? 1
              : row > previous_row ? 2
                                   : 3;
            if (last_direction >= 0 && direction != last_direction) turns++;
            last_direction = direction;
            out.room_steps++;
        }
        previous_room = cell;
    }
    out.tortuosity =
        out.room_steps == 0 ? 0 : double(turns) / out.room_steps;
    return out;
}

// 沿唯一解路径剪枝：保留通向终点的边，再对每个被剪掉的侧枝做显式 DFS。
// 完美迷宫中解路径边数与侧枝边数之和必须等于生成树的 V-1 条边。
PrunedDfsDifficulty analyze_pruned_dfs_difficulty(const Maze &maze)
{
    PathResult shortest = run_solver(maze, BFS);
    vector<uint8_t> on_solution(maze.wall.size());
    vector<int> path_rooms;
    for (int cell : shortest.path)
    {
        int row = cell / maze.w;
        int col = cell % maze.w;
        if (!maze.is_room(row, col)) continue;
        on_solution[cell] = 1;
        path_rooms.push_back(cell);
    }

    PrunedDfsDifficulty out;
    out.solution_edges = max(0, int(path_rooms.size()) - 1);
    vector<uint8_t> seen(maze.wall.size());
    for (int room : path_rooms) seen[room] = 1;

    for (int path_room : path_rooms)
    {
        int row = path_room / maze.w;
        int col = path_room % maze.w;
        for (int direction = 0; direction < 4; direction++)
        {
            int next_row = row + DR[direction] * 2;
            int next_col = col + DC[direction] * 2;
            if (!maze.is_room(next_row, next_col)) continue;
            int edge = maze.index(
                row + DR[direction],
                col + DC[direction]);
            if (!maze.is_open(edge / maze.w, edge % maze.w)) continue;
            int next = maze.index(next_row, next_col);
            if (on_solution[next] || seen[next]) continue;

            seen[next] = 1;
            out.side_branch_edges++;
            vector<int> stack{next};
            while (!stack.empty())
            {
                int room = stack.back();
                stack.pop_back();
                int r = room / maze.w;
                int c = room % maze.w;
                for (int side_direction = 0; side_direction < 4; side_direction++)
                {
                    int nr = r + DR[side_direction] * 2;
                    int nc = c + DC[side_direction] * 2;
                    if (!maze.is_room(nr, nc)) continue;
                    int side_edge = maze.index(
                        r + DR[side_direction],
                        c + DC[side_direction]);
                    if (!maze.is_open(
                            side_edge / maze.w,
                            side_edge % maze.w))
                        continue;
                    int neighbor = maze.index(nr, nc);
                    if (seen[neighbor]) continue;
                    seen[neighbor] = 1;
                    out.side_branch_edges++;
                    stack.push_back(neighbor);
                }
            }
        }
    }
    out.ratio = out.solution_edges == 0
        ? 0
        : double(out.side_branch_edges) /
          double(out.solution_edges);
    return out;
}

// 结构难度系数：侧枝总长度 / 解路径长度。值越大表示单位解路径对应的侧枝越多。
double difficulty_coefficient(
    const Maze &maze,
    const PathMetrics &path)
{
    (void)path;
    return analyze_pruned_dfs_difficulty(maze).ratio;
}
