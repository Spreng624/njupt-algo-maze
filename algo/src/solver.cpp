#include "internal.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <queue>

using namespace std;

using Clock = chrono::steady_clock;

/*
 * 寻路直接在完整格子上进行，房间和走廊都视为可通行格。
 * 这样不必把墙边还原成图，路径也能直接交给前端逐格显示。
 */

// 轮换四方向顺序，减小各算法因固定方向偏置而获得的偶然优势。
static int direction_at(int rotation, int offset)
{
    return (rotation + offset) & 3;                     // 用按位与把方向限制在 0~3
}

// 房间一次移动两格；只有中间边位开放时才能到达相邻房间。
static int room_neighbor(const Maze &m, int room, int direction)
{
    int row = room / m.w;                               // 当前房间行号
    int col = room % m.w;                               // 当前房间列号
    int edge_row = row + DR[direction];                 // 中间边位行号
    int edge_col = col + DC[direction];                 // 中间边位列号
    int next_row = row + DR[direction] * 2;             // 目标房间行号
    int next_col = col + DC[direction] * 2;             // 目标房间列号
    if (!m.is_open(edge_row, edge_col) ||
        !m.is_room(next_row, next_col))
        return -1;                                      // 边位关闭或目标越界
    return m.index(next_row, next_col);                 // 返回相邻房间下标
}

static void record_event(
    PathResult &out,
    bool enabled,
    SearchEventKind kind,
    int cell,
    int frontier,
    int edge = -1)
{
    if (!enabled) return;                               // 性能实验关闭事件记录
    out.events.push_back({kind, cell, out.visited, frontier, edge});
                                                        // 保存当前搜索动作和计数
}

// parent 存的是“从哪个格子走来”，反向追到起点后再翻转。
static vector<int> rebuild(const vector<int> &parent, int start, int end)
{
    vector<int> path;                                   // 保存从终点反向得到的路径
    for (int cell = end; cell >= 0; cell = parent[cell]) // 沿父节点链回退
    {
        path.push_back(cell);                           // 把当前格加入反向路径
        if (cell == start) break;                       // 到达起点后停止回退
    }
    if (path.empty() || path.back() != start) return {};
                                                        // 父链无效时返回空路径
    reverse(path.begin(), path.end());                  // 反转路径，恢复为起点到终点
    return path;                                        // 返回可执行路径
}

static PathResult search_bfs(
    const Maze &m,
    int direction_rotation,
    bool record_events)
{
    PathResult out;                                     // 保存路径、访问量和统计结果
    auto begin = Clock::now();                          // 记录 BFS 计时起点
    vector<int> parent(m.wall.size(), -1);              // 每个格的父节点
    vector<int> queue{m.start};                         // 队列初始只含起点
    vector<uint8_t> seen(m.wall.size());                // 标记格子是否已经入队
    seen[m.start] = 1;                                  // 起点立即标记为已访问
    record_event(
        out,
        record_events,
        SEARCH_ENQUEUE,
        m.start,
        1);                                             // 记录起点入队
    // 队列按层扩展；在无权迷宫中，首次到达终点即最短路径。
    for (size_t head = 0;
         head < queue.size() && !out.found;
         ++head)                                        // 逐个弹出队首元素
    {
        int cell = queue[head];                         // 当前正在扩展的格子
        out.visited++;                                  // 统计访问节点数
        int parent_cell = parent[cell];                 // 当前节点的父节点
        int edge = parent_cell >= 0
            ? (cell + parent_cell) / 2
            : -1;                                       // 房间移动的中间边位
        record_event(
            out,
            record_events,
            SEARCH_VISIT,
            cell,
            int(queue.size() - head - 1),
            edge);                                      // 记录节点和中间边位
        if (cell == m.end)                              // 队首首次到达终点
        {
            out.found = true;                           // 标记路径存在
            break;                                      // BFS 可以提前结束
        }
        for (int offset = 0; offset < 4; ++offset)      // 按轮换顺序遍历四个方向
        {
            int direction =
                direction_at(direction_rotation, offset); // 取得本次方向
            int next = room_neighbor(m, cell, direction); // 跨两格寻找房间邻居
            if (next < 0) continue;                     // 边位关闭时不可移动
            if (seen[next]) continue;                   // 已经入队的邻居不再处理
            // 只记录首次发现，后续更晚到达不会产生更短路径。
            seen[next] = 1;                             // 标记邻居已访问
            parent[next] = cell;                        // 记录邻居由当前格发现
            queue.push_back(next);                      // 邻居加入队尾等待扩展
            record_event(
                out,
                record_events,
                SEARCH_ENQUEUE,
                next,
                int(queue.size() - head - 1),
                (cell + next) / 2);                     // 记录邻居与中间边位入队
            out.peak =
                max(out.peak, int(queue.size() - head - 1));
                                                        // 更新队列峰值占用
        }
    }
    out.path = out.found
        ? rebuild(parent, m.start, m.end)
        : vector<int>{};                                // 找到终点时重建最短路径
    out.ns = chrono::duration_cast<chrono::nanoseconds>(
        Clock::now() - begin).count();                  // 计算 BFS 总耗时
    out.bytes =
        m.wall.size() * 9 + size_t(out.peak) * 4;       // 估算工作内存占用
    return out;                                         // 返回 BFS 结果
}

static PathResult search_dfs(
    const Maze &m,
    int direction_rotation,
    bool record_events)
{
    PathResult out;                                     // 保存 DFS 路径和统计结果
    auto begin = Clock::now();                          // 记录 DFS 计时起点
    // 显式栈保存“当前格 + 下一待试方向”，便于统计峰值内存与回溯。
    struct Frame
    {
        int cell;                                       // 当前停留的格子
        int next_direction;                             // 下一个待尝试的方向偏移
    };

    vector<int> parent(m.wall.size(), -1);              // 记录每个格子的父节点
    vector<uint8_t> seen(m.wall.size());                // 标记格子是否已经访问
    vector<Frame> stack;                                // 保存当前 DFS 深度路径
    stack.push_back({m.start, 0});                      // 起点从第 0 个方向开始
    seen[m.start] = 1;                                  // 起点立即标记为已访问
    out.visited = 1;                                    // 访问节点数从起点开始计
    record_event(
        out,
        record_events,
        SEARCH_ENQUEUE,
        m.start,
        1);                                             // 记录起点入栈
    record_event(
        out,
        record_events,
        SEARCH_VISIT,
        m.start,
        1);                                             // 记录起点访问

    while (!stack.empty())                              // 栈非空表示仍有分支可回溯
    {
        Frame &frame = stack.back();                    // 取得当前栈顶帧
        int cell = frame.cell;                          // 读取当前格子
        if (cell == m.end)                              // 当前格子就是终点
        {
            out.found = true;                           // 标记路径存在
            break;                                      // 结束深度优先搜索
        }

        bool advanced = false;                          // 本轮是否找到新邻居
        while (frame.next_direction < 4)                // 尝试当前格剩余方向
        {
            int direction = direction_at(
                direction_rotation,
                frame.next_direction++);                 // 取出方向并递增待试偏移
            int next = room_neighbor(m, cell, direction); // 跨两格寻找房间邻居
            if (next < 0) continue;                     // 边位关闭时不可移动
            if (seen[next]) continue;                   // 已访问邻居不再深入
            seen[next] = 1;                             // 标记邻居已访问
            parent[next] = cell;                        // 记录邻居的父节点
            out.visited++;                              // 统计新访问节点
            stack.push_back({next, 0});                 // 沿新邻居继续深入
            record_event(
                out,
                record_events,
                SEARCH_ENQUEUE,
                next,
                int(stack.size()),
                (cell + next) / 2);                     // 记录邻居与中间边位入栈
            record_event(
                out,
                record_events,
                SEARCH_VISIT,
                next,
                int(stack.size()),
                (cell + next) / 2);                     // 记录房间和中间边位
            advanced = true;                            // 标记本轮已经前进
            break;                                      // 暂停当前帧，先处理新栈顶
        }
        if (advanced) continue;                         // 已进入下一层，不执行回溯

        // 当前格没有未访问邻居，说明该分支走不通，记录一次回溯。
        out.backtracks++;                               // 统计一次回溯
        stack.pop_back();                               // 返回上一个岔路口
        int parent_cell = parent[cell];                 // 当前节点进入时的父节点
        record_event(
            out,
            record_events,
            SEARCH_BACKTRACK,
            cell,
            int(stack.size()),
            parent_cell >= 0 ? (cell + parent_cell) / 2 : -1);
                                                        // 同时记录回溯经过的中间边位
    }

    out.peak = int(stack.size());                       // 记录搜索结束时的栈高
    out.path = out.found
        ? rebuild(parent, m.start, m.end)
        : vector<int>{};                                // 找到终点时重建路径
    out.ns = chrono::duration_cast<chrono::nanoseconds>(
        Clock::now() - begin).count();                  // 计算 DFS 总耗时
    out.bytes =
        m.wall.size() * 9 +
        size_t(out.peak) * sizeof(Frame);               // 估算工作内存占用
    return out;                                         // 返回 DFS 结果
}

/*
 * 完整地图拓扑剪枝 DFS。
 *
 * 房间图的开放走廊是一棵树，但 DFS 路径可能跨着一堵墙贴近栈中较早的
 * 房间；这会在房间的平面嵌入中闭合一个几何环。跨墙相邻只用于判断闭合，
 * 不会当作可通行边。环将平面分成两侧，顶点的局部方向即可判断一个候选
 * 分支位于环内还是环外。只剪去与终点异侧的尚未访问分支，因此不会删除
 * 任何从起点到终点的可行路径。
 *
 * 路径前缀同时维护有向面积和终点水平射线的穿越奇偶性；检测到闭环时，
 * 两次标记之差给出该环对终点的穿越次数，奇数次表示终点在环内。
 */
[[maybe_unused]] static PathResult search_topology_pruned_dfs(
    const Maze &m,
    int direction_rotation,
    bool record_events)
{
    struct Point
    {
        int row;
        int col;
    };
    struct Frame
    {
        int room;
        int next_direction;
    };
    auto room_point = [&](int room)
    {
        return Point{
            (room / m.w - 1) / 2,
            (room % m.w - 1) / 2};
    };
    auto vector_cross = [](Point a, Point b)
    {
        return a.row * b.col - a.col * b.row;
    };
    Point goal = room_point(m.end);
    auto crosses_goal_row = [&](Point a, Point b)
    {
        if ((a.row > goal.row) == (b.row > goal.row)) return false;
        double intersection_col =
            double(a.col) +
            double(goal.row - a.row) *
                double(b.col - a.col) /
                double(b.row - a.row);
        return intersection_col > double(goal.col);
    };

    PathResult out;
    auto begin = Clock::now();
    const int rows = (m.h - 1) / 2;
    const int cols = (m.w - 1) / 2;
    auto coarse_id = [&](Point point)
    {
        return point.row * cols + point.col;
    };

    vector<Frame> stack;
    vector<int> path;
    vector<int> path_index(rows * cols, -1);
    vector<uint8_t> visited(m.wall.size());
    vector<uint8_t> pruned(m.wall.size());
    vector<int> parent(m.wall.size(), -1);
    vector<long long> prefix_area{0};
    vector<uint8_t> prefix_crossings{0};
    bool goal_inside = false;

    stack.push_back({m.start, 0});
    path.push_back(m.start);
    path_index[coarse_id(room_point(m.start))] = 0;
    visited[m.start] = 1;
    out.visited = 1;
    out.peak = 1;
    record_event(out, record_events, SEARCH_ENQUEUE, m.start, 1);
    record_event(out, record_events, SEARCH_VISIT, m.start, 1);

    auto simple_polygon = [](const vector<Point> &polygon)
    {
        int count = int(polygon.size());
        for (int a = 0; a < count; a++)
            for (int b = a + 1; b < count; b++)
            {
                bool consecutive =
                    b == a + 1 || (a == 0 && b == count - 1);
                if (consecutive) continue;
                if (abs(polygon[a].row - polygon[b].row) +
                        abs(polygon[a].col - polygon[b].col) <= 1)
                    return false;
            }
        return true;
    };

    auto point_on_segment = [](Point a, Point b, Point p)
    {
        long long cross =
            (long long)(b.col - a.col) * (p.row - a.row) -
            (long long)(b.row - a.row) * (p.col - a.col);
        if (cross != 0) return false;
        return p.col >= min(a.col, b.col) &&
               p.col <= max(a.col, b.col) &&
               p.row >= min(a.row, b.row) &&
               p.row <= max(a.row, b.row);
    };
    auto point_location = [&](const vector<Point> &polygon, Point target)
    {
        bool inside = false;
        for (size_t i = 0; i < polygon.size(); i++)
        {
            Point a = polygon[i];
            Point b = polygon[(i + 1) % polygon.size()];
            if (point_on_segment(a, b, target)) return 0;
            if ((a.row > target.row) == (b.row > target.row)) continue;
            double intersection_col =
                double(a.col) +
                double(target.row - a.row) *
                    double(b.col - a.col) /
                    double(b.row - a.row);
            if (intersection_col > double(target.col)) inside = !inside;
        }
        return inside ? 1 : -1;
    };
    auto mark_region = [&](const vector<Point> &polygon, bool inside)
    {
        int min_row = rows, max_row = -1;
        int min_col = cols, max_col = -1;
        for (Point point : polygon)
        {
            min_row = min(min_row, point.row);
            max_row = max(max_row, point.row);
            min_col = min(min_col, point.col);
            max_col = max(max_col, point.col);
        }
        for (int row = min_row; row <= max_row; row++)
            for (int col = min_col; col <= max_col; col++)
            {
                int room = m.index(row * 2 + 1, col * 2 + 1);
                if (visited[room]) continue;
                int location = point_location(polygon, Point{row, col});
                if (location == 0) continue;
                if ((location > 0) == inside) pruned[room] = 1;
            }
    };
    auto mark_opposite_side = [&](const vector<Point> &polygon)
    {
        if (!simple_polygon(polygon)) return;
        long long area2 = 0;
        for (size_t i = 0; i < polygon.size(); i++)
            area2 += vector_cross(
                polygon[i], polygon[(i + 1) % polygon.size()]);
        if (area2 == 0) return;
        mark_region(polygon, !goal_inside);
    };

    vector<Point> perimeter;
    for (int col = 0; col < cols; col++)
        perimeter.push_back({0, col});
    for (int row = 1; row < rows; row++)
        perimeter.push_back({row, cols - 1});
    for (int col = cols - 2; col >= 0; col--)
        perimeter.push_back({rows - 1, col});
    for (int row = rows - 2; row > 0; row--)
        perimeter.push_back({row, 0});
    auto perimeter_index = [&](Point point)
    {
        for (int i = 0; i < int(perimeter.size()); i++)
            if (perimeter[i].row == point.row &&
                perimeter[i].col == point.col)
                return i;
        return -1;
    };
    auto boundary_arc = [&](Point from, Point to, int step)
    {
        vector<Point> arc;
        int index = perimeter_index(from);
        int target = perimeter_index(to);
        if (index < 0 || target < 0) return arc;
        while (index != target)
        {
            index = (index + step + int(perimeter.size())) %
                    int(perimeter.size());
            arc.push_back(perimeter[index]);
        }
        return arc;
    };
    auto mark_boundary_pocket = [&](int contact, int candidate)
    {
        vector<Point> path_polygon;
        for (int k = contact; k < int(path.size()); k++)
            path_polygon.push_back(room_point(path[k]));
        Point probe = room_point(candidate);
        path_polygon.push_back(probe);
        Point start = path_polygon.front();
        vector<Point> polygon1 = path_polygon;
        vector<Point> polygon2 = path_polygon;
        vector<Point> clockwise = boundary_arc(probe, start, 1);
        vector<Point> counterclockwise = boundary_arc(probe, start, -1);
        for (int i = 0; i + 1 < int(clockwise.size()); i++)
            polygon1.push_back(clockwise[i]);
        for (int i = 0; i + 1 < int(counterclockwise.size()); i++)
            polygon2.push_back(counterclockwise[i]);
        if (!simple_polygon(polygon1) ||
            !simple_polygon(polygon2))
            return;
        int goal1 = point_location(polygon1, goal);
        int goal2 = point_location(polygon2, goal);
        if (goal1 > 0 && goal2 <= 0)
            mark_region(polygon2, true);
        if (goal2 > 0 && goal1 <= 0)
            mark_region(polygon1, true);
    };
    auto analyze_cycle = [&](int contact, int candidate)
    {
        int current_index = int(path.size()) - 1;
        Point probe = room_point(candidate);
        Point current = room_point(path.back());
        Point contact_point = room_point(path[contact]);
        uint8_t crossings =
            prefix_crossings[current_index] ^
            prefix_crossings[contact] ^
            uint8_t(crosses_goal_row(current, probe)) ^
            uint8_t(crosses_goal_row(probe, contact_point));
        goal_inside = crossings != 0;
        vector<Point> polygon;
        polygon.reserve(size_t(current_index - contact + 2));
        for (int k = contact; k <= current_index; k++)
            polygon.push_back(room_point(path[k]));
        polygon.push_back(probe);
        mark_opposite_side(polygon);
    };

    while (!stack.empty())
    {
        Frame &frame = stack.back();
        int current = frame.room;
        if (current == m.end)
        {
            out.found = true;
            break;
        }
        bool advanced = false;
        while (frame.next_direction < 4)
        {
            int direction = direction_at(
                direction_rotation, frame.next_direction++);
            int next = room_neighbor(m, current, direction);
            if (next < 0 || visited[next] || pruned[next]) continue;

            int current_index = int(path.size()) - 1;
            Point probe = room_point(next);
            static const int coarse_dr[4] = {-1, 0, 1, 0};
            static const int coarse_dc[4] = {0, 1, 0, -1};
            for (int side = 0; side < 4; side++)
            {
                Point adjacent{
                    probe.row + coarse_dr[side],
                    probe.col + coarse_dc[side]};
                if (adjacent.row < 0 || adjacent.row >= rows ||
                    adjacent.col < 0 || adjacent.col >= cols)
                    continue;
                int contact = path_index[coarse_id(adjacent)];
                if (contact < 0 || contact >= current_index) continue;
                analyze_cycle(contact, next);
            }
            if (pruned[next]) continue;

            bool on_boundary =
                probe.row == 0 || probe.row == rows - 1 ||
                probe.col == 0 || probe.col == cols - 1;
            if (on_boundary)
                for (int contact = 0; contact < current_index; contact++)
                {
                    Point earlier = room_point(path[contact]);
                    bool earlier_on_boundary =
                        earlier.row == 0 || earlier.row == rows - 1 ||
                        earlier.col == 0 || earlier.col == cols - 1;
                    if (!earlier_on_boundary) continue;
                    mark_boundary_pocket(contact, next);
                }
            if (pruned[next]) continue;

            visited[next] = 1;
            parent[next] = current;
            out.visited++;
            Point from = room_point(current);
            Point to = probe;
            prefix_area.push_back(
                prefix_area.back() + vector_cross(from, to));
            prefix_crossings.push_back(
                prefix_crossings.back() ^
                uint8_t(crosses_goal_row(from, to)));
            path_index[coarse_id(to)] = int(path.size());
            path.push_back(next);
            stack.push_back({next, 0});
            out.peak = max(out.peak, int(stack.size()));
            record_event(
                out,
                record_events,
                SEARCH_ENQUEUE,
                next,
                int(stack.size()),
                (current + next) / 2);
            record_event(
                out,
                record_events,
                SEARCH_VISIT,
                next,
                int(stack.size()),
                (current + next) / 2);
            advanced = true;
            break;
        }
        if (advanced) continue;

        out.backtracks++;
        int parent_cell = parent[current];
        record_event(
            out,
            record_events,
            SEARCH_BACKTRACK,
            current,
            int(stack.size() - 1),
            parent_cell >= 0 ? (current + parent_cell) / 2 : -1);
        path_index[coarse_id(room_point(current))] = -1;
        prefix_area.pop_back();
        prefix_crossings.pop_back();
        path.pop_back();
        stack.pop_back();
    }

    out.path = out.found
        ? rebuild(parent, m.start, m.end)
        : vector<int>{};
    out.ns = chrono::duration_cast<chrono::nanoseconds>(
        Clock::now() - begin).count();
    out.bytes =
        m.wall.size() * 9 +
        size_t(out.peak) * sizeof(Frame);
    return out;
}

struct OpenNode
{
    int priority;                                       // 优先队列排序使用的估计值
    int order;                                          // 相同优先级时的入队顺序
    int cell;                                           // 当前节点的一维下标
    int distance;                                       // 从起点到当前节点的累计代价
};

// 小根堆：先比较估计代价，同代价时按入队顺序打破平局。
struct OpenGreater
{
    bool operator()(const OpenNode &a, const OpenNode &b) const
    {
        return a.priority != b.priority
            ? a.priority > b.priority                   // 优先级小的节点排在前面
            : a.order > b.order;                        // 同优先级时先入队者优先
    }
};

static PathResult search_astar(
    const Maze &m,
    int direction_rotation,
    bool record_events)
{
    PathResult out;                                     // 保存最终路径和性能统计
    auto begin = Clock::now();                          // 记录优先搜索计时起点
    const int inf = 1 << 29;                            // 表示尚未发现的大距离
    vector<int> parent(m.wall.size(), -1);              // 每个节点的父节点
    vector<int> dist(m.wall.size(), inf);               // 起点到每个节点的累计代价
    vector<uint8_t> closed(m.wall.size());              // 标记节点是否已经弹出
    priority_queue<
        OpenNode,
        vector<OpenNode>,
        OpenGreater> open;                              // 按 priority 排序的候选节点
    int order = 0;                                      // 记录节点插入顺序
    int goal_row = m.end / m.w;                         // 终点所在行
    int goal_col = m.end % m.w;                         // 终点所在列
    auto heuristic = [&](int cell)
    {
        return (abs(cell / m.w - goal_row) +
                abs(cell % m.w - goal_col)) / 2;         // 房间级曼哈顿距离
    };
    auto score = [&](int cell)
    {
        return dist[cell] + heuristic(cell);            // A* 使用 g+h
    };
    dist[m.start] = 0;                                  // 起点到自身的代价为零
    open.push({score(m.start), order++, m.start, 0});   // 把起点加入优先队列
    record_event(
        out,
        record_events,
        SEARCH_ENQUEUE,
        m.start,
        int(open.size()));                              // 记录起点入堆

    while (!open.empty())                               // 队列非空时继续搜索
    {
        OpenNode node = open.top();                     // 取出当前优先级最高的节点
        open.pop();                                     // 从队列中删除该节点
        if (closed[node.cell]) continue;                // 跳过已经扩展过的旧节点
        closed[node.cell] = 1;                          // 标记节点已经关闭
        out.visited++;                                  // 统计实际访问节点数
        int parent_cell = parent[node.cell];            // 当前节点的父节点
        int edge = parent_cell >= 0
            ? (node.cell + parent_cell) / 2
            : -1;                                       // 房间移动的中间边位
        record_event(
            out,
            record_events,
            SEARCH_VISIT,
            node.cell,
            int(open.size()),
            edge);                                      // 记录节点和中间边位
        if (node.cell == m.end)                         // 当前节点就是终点
        {
            out.found = true;                           // 标记路径存在
            break;                                      // 结束优先队列搜索
        }
        for (int offset = 0; offset < 4; ++offset)      // 按轮换顺序遍历四方向
        {
            int direction =
                direction_at(direction_rotation, offset); // 取得本次方向
            int next = room_neighbor(m, node.cell, direction); // 跨两格寻找房间邻居
            if (next < 0) continue;                     // 关闭边位不可移动
            if (closed[next]) continue;                 // 关闭节点不再松弛
            int next_distance =
                dist[node.cell] + 1;                    // 经过当前节点的候选距离
            if (next_distance >= dist[next]) continue;
                                                        // 非更短距离时无需松弛
            dist[next] = next_distance;                 // 更新邻居的最短累计代价
            parent[next] = node.cell;                   // 记录邻居新的父节点
            open.push({
                score(next),
                order++,
                next,
                next_distance});                        // 把邻居加入优先队列
            record_event(
                out,
                record_events,
                SEARCH_ENQUEUE,
                next,
                int(open.size()),
                (node.cell + next) / 2);                // 记录邻居和中间边位入堆
            out.peak =
                max(out.peak, int(open.size()));        // 更新堆峰值大小
        }
    }
    out.path = out.found
        ? rebuild(parent, m.start, m.end)
        : vector<int>{};                                // 找到终点时重建路径
    out.ns = chrono::duration_cast<chrono::nanoseconds>(
        Clock::now() - begin).count();                  // 计算搜索总耗时
    out.bytes =
        m.wall.size() * 9 + size_t(out.peak) * 16;      // 估算工作内存占用
    return out;                                         // 返回优先队列搜索结果
}

/*
 * 泛洪剪枝 DFS（完整地图参考算法）。
 *
 * 每次进入一个已探索房间后，从终点出发只经过尚未访问的房间做反向泛洪；
 * 一旦邻居属于已探索区域就停止扩展。当前房间通向已标记邻居的边仍可能
 * 到达终点，未标记邻居所在分支只能返回已探索区域，因此直接跳过。
 *
 * 每次泛洪的复杂度为 O(V+E)，最坏总复杂度为 O(V(V+E))。该实现用于
 * 访问节点对照和结构难度分析，不以运行时间为优化目标。
 */
static PathResult search_flood_pruned_dfs(
    const Maze &m,
    int direction_rotation,
    bool record_events)
{
    struct Frame
    {
        int room;
        int next_direction;
    };
    PathResult out;
    auto begin = Clock::now();
    vector<Frame> stack;
    vector<uint8_t> visited(m.wall.size());
    vector<int> parent(m.wall.size(), -1);
    stack.push_back({m.start, 0});
    visited[m.start] = 1;
    out.visited = 1;
    out.peak = 1;
    record_event(out, record_events, SEARCH_ENQUEUE, m.start, 1);
    record_event(out, record_events, SEARCH_VISIT, m.start, 1);

    while (!stack.empty())
    {
        Frame &frame = stack.back();
        int current = frame.room;
        if (current == m.end)
        {
            out.found = true;
            break;
        }

        // 从终点反向泛洪；visited 是已探索区域，也是泛洪边界。
        vector<uint8_t> marked(m.wall.size());
        vector<int> queue{m.end};
        marked[m.end] = 1;
        for (size_t head = 0; head < queue.size(); head++)
        {
            int room = queue[head];
            for (int offset = 0; offset < 4; offset++)
            {
                int direction = direction_at(
                    direction_rotation, offset);
                int next = room_neighbor(m, room, direction);
                if (next < 0 || visited[next] || marked[next]) continue;
                marked[next] = 1;
                queue.push_back(next);
            }
        }

        int selected = -1;
        while (frame.next_direction < 4)
        {
            int direction = direction_at(
                direction_rotation, frame.next_direction++);
            int next = room_neighbor(m, current, direction);
            if (next < 0 || visited[next] || !marked[next]) continue;
            selected = next;
            break;
        }
        if (selected >= 0)
        {
            visited[selected] = 1;
            parent[selected] = current;
            out.visited++;
            stack.push_back({selected, 0});
            out.peak = max(out.peak, int(stack.size()));
            record_event(
                out,
                record_events,
                SEARCH_ENQUEUE,
                selected,
                int(stack.size()),
                (current + selected) / 2);
            record_event(
                out,
                record_events,
                SEARCH_VISIT,
                selected,
                int(stack.size()),
                (current + selected) / 2);
            continue;
        }

        out.backtracks++;
        int parent_cell = parent[current];
        record_event(
            out,
            record_events,
            SEARCH_BACKTRACK,
            current,
            int(stack.size() - 1),
            parent_cell >= 0 ? (current + parent_cell) / 2 : -1);
        stack.pop_back();
    }

    out.path = out.found
        ? rebuild(parent, m.start, m.end)
        : vector<int>{};
    out.ns = chrono::duration_cast<chrono::nanoseconds>(
        Clock::now() - begin).count();
    out.bytes =
        m.wall.size() * 10 +
        size_t(out.peak) * sizeof(Frame);
    return out;
}

PathResult run_solver(
    const Maze &m,
    int algorithm,
    int direction_rotation,
    bool record_events)
{
    direction_rotation &= 3;                            // 把方向轮换限制在 0~3
    if (algorithm == BFS)
        return search_bfs(
            m,
            direction_rotation,
            record_events);                             // 执行广度优先搜索
    if (algorithm == DFS)
        return search_dfs(
            m,
            direction_rotation,
            record_events);                             // 执行深度优先搜索
    if (algorithm == ASTAR)
        return search_astar(
            m,
            direction_rotation,
            record_events);                             // 执行 A* 搜索
    return search_flood_pruned_dfs(
        m,
        direction_rotation,
        record_events);                                 // 执行泛洪剪枝 DFS
}
