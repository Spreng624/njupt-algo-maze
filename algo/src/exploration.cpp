#include "internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <queue>

using namespace std;

/*
 * known 与地图 wall 等长，直接镜像每个格子的认知状态：
 * 0 未知，1 已知可通行，2 已知墙壁。
 */
static void sense(
    const Maze &m,
    vector<uint8_t> &known,
    int position)
{
    vector<uint8_t> visible =
        front_visible_cells(m, position);               // 计算当前视野内可见格子
    for (int cell = 0; cell < int(visible.size()); ++cell) // 遍历完整地图
    {
        if (visible[cell])                              // 只更新当前可见的格子
            known[cell] = m.wall[cell] ? 2 : 1;         // 记录为已知墙或已知通路
    }
}

// 从一个房间跨过中间边位到达相邻房间，返回目标房间与边位下标。
static int room_step(
    int room,
    int direction,
    int width,
    int height,
    int &edge)
{
    int row = room / width;                             // 当前房间行号
    int col = room % width;                             // 当前房间列号
    int next_row = row + DR[direction] * 2;             // 目标房间行号
    int next_col = col + DC[direction] * 2;             // 目标房间列号
    if (next_row <= 0 || next_row >= height - 1 ||
        next_col <= 0 || next_col >= width - 1)
        return -1;                                      // 目标超出房间区域
    edge = (row + DR[direction]) * width +
           (col + DC[direction]);                       // 中间边位下标
    return next_row * width + next_col;                 // 返回目标房间下标
}

// 把 parent 链从终点反向回溯到起点，再翻正为可行走顺序。
static vector<int> rebuild(
    const vector<int> &parent,
    int start,
    int end)
{
    vector<int> path;                                   // 保存从终点反向得到的路径
    for (int cell = end; cell >= 0; cell = parent[cell]) // 沿父节点链向起点回退
    {
        path.push_back(cell);                           // 把当前节点加入路径
        if (cell == start) break;                       // 到达起点后停止
    }
    if (path.empty() || path.back() != start) return {};
                                                        // 父链无效时返回空路径
    reverse(path.begin(), path.end());                  // 翻转成起点到终点
    return path;                                        // 返回可执行路径
}

struct LimitedOpenNode
{
    long long estimate;                                 // A* 主优先级
    int exploration_value;                              // 同代价时的探索价值
    int distance;                                       // 当前节点的累计代价 g
    int order;                                          // 完全同优先级时的入队顺序
    int cell;                                           // 当前房间的一维下标
};

// 曼哈顿距离仍是主优先级，探索价值只用于打破相同 f 值的平局。
struct LimitedOpenGreater
{
    bool operator()(const LimitedOpenNode &a, const LimitedOpenNode &b) const
    {
        if (a.estimate != b.estimate)
            return a.estimate > b.estimate;             // 先选 f 较小的节点
        if (a.exploration_value != b.exploration_value)
            return a.exploration_value < b.exploration_value;
                                                        // f 相同时先选探索价值较高的方向
        return a.order > b.order;                       // 最后按入队顺序保持确定性
    }
};

static int manhattan_steps(int a, int b, int width)
{
    return (abs(a / width - b / width) +
            abs(a % width - b % width)) / 2;            // 房间移动一次跨两格
}

// 估算一个已见出口的探索价值：未知信息量、是否首次访问。
static bool explorable_exit(
    const vector<uint8_t> &known,
    int position,
    int direction,
    int width,
    int height,
    int &next,
    int &edge)
{
    next = room_step(position, direction, width, height, edge);
    return next >= 0 && known[edge] == 1 && known[next] != 2;
}

struct ExplorationWeights
{
    int exits;
    int mean_value;
    int information;
    int novelty;
};

constexpr ExplorationWeights BASE_WEIGHTS{
    40,
    60,
    10,
    90,
};

// 参数搜索聚焦纯探索价值，结果写回这里。
constexpr ExplorationWeights TUNED_WEIGHTS{
    10,
    90,
    80,
    20,
};

static int exit_exploration_value(
    const vector<uint8_t> &known,
    const vector<uint8_t> &visited,
    const ExplorationWeights &weights,
    int position,
    int direction,
    int width,
    int height)
{
    int edge = -1;
    int next = -1;
    if (!explorable_exit(
            known,
            position,
            direction,
            width,
            height,
            next,
            edge))
        return 0;                                       // 当前视野中不是开放出口

    int next_row = next / width;
    int next_col = next % width;
    int total = 0;
    int unknown = 0;
    for (int row_offset = -1; row_offset <= 1; ++row_offset)
        for (int col_offset = -1; col_offset <= 1; ++col_offset)
        {
            int row = next_row + row_offset;
            int col = next_col + col_offset;
            if (row < 0 || row >= height || col < 0 || col >= width)
                continue;
            total++;
            unknown += known[row * width + col] == 0;
        }
    int information = total == 0 ? 0 : unknown * 1000 / total;
    int novelty = visited[next] ? 0 : 1000;
    return (weights.information * information +
            weights.novelty * novelty) / 100;
}

// 计算一个候选动作的纯探索价值：可见出口数 + 出口平均探索价值。
static int exploration_value(
    const vector<uint8_t> &known,
    const vector<uint8_t> &visited,
    const ExplorationWeights &weights,
    int position,
    int direction,
    int width,
    int height)
{
    int visible_exits = 0;
    int value_sum = 0;
    for (int turn : {0, 1, 3})                         // 前方、右侧、左侧属于当前朝向视野
    {
        int exit_direction = (direction + turn) & 3;
        int next = -1;
        int edge = -1;
        if (!explorable_exit(
                known,
                position,
                exit_direction,
                width,
                height,
                next,
                edge))
            continue;
        int value = exit_exploration_value(
            known,
            visited,
            weights,
            position,
            exit_direction,
            width,
            height);
        visible_exits++;
        value_sum += value;
    }
    int exit_factor = visible_exits * 1000 / 3;         // 最多可见三个非后方出口
    int mean_value = visible_exits == 0 ? 0 : value_sum / visible_exits;
    return (weights.exits * exit_factor +
            weights.mean_value * mean_value) / 100;
}

static vector<int> plan_optimistically(
    const vector<uint8_t> &known,
    const vector<uint8_t> &pruned,
    const vector<uint8_t> &visited,
    int width,
    int height,
    int start,
    int goal,
    int heuristic_weight,
    int unknown_step_cost,
    const ExplorationWeights &weights,
    int exploration_weight)
{
    const int inf = 1 << 29;                            // 表示尚未发现的足够大距离
    vector<int> parent(known.size(), -1);               // 记录路径父节点
    vector<int> distance(known.size(), inf);            // 记录起点到各格的累计距离
    vector<uint8_t> closed(known.size());               // 标记已经弹出的格子
    priority_queue<
        LimitedOpenNode,
        vector<LimitedOpenNode>,
        LimitedOpenGreater> open;                       // 保存待扩展节点

    int order = 0;                                      // 记录节点入队顺序
    auto heuristic = [&](int cell)
    {
        return manhattan_steps(cell, goal, width) *
               heuristic_weight * 1000;                 // 加权房间级曼哈顿距离
    };

    distance[start] = 0;                                // 规划起点到自身距离为零
    open.push({
        heuristic(start),
        0,
        0,
        order++,
        start,
    });
                                                        // 把起点加入优先队列
    while (!open.empty())                               // 队列非空时继续规划
    {
        LimitedOpenNode node = open.top();              // 取出估计代价最小的节点
        open.pop();                                     // 从优先队列删除该节点
        if (closed[node.cell]) continue;                // 跳过已经扩展的旧节点
        closed[node.cell] = 1;                          // 标记节点已经关闭
        if (node.cell == goal)
            return rebuild(parent, start, goal);        // 到达终点时重建路径

        for (int direction = 0; direction < 4; ++direction) // 遍历四个方向
        {
            int edge = -1;                              // 中间边位下标
            int next = room_step(
                node.cell,
                direction,
                width,
                height,
                edge);                                  // 跨两格寻找房间邻居
            if (next < 0 || known[edge] == 2 ||
                known[next] == 2 ||
                pruned[edge] ||
                closed[next])
                continue;
                                                        // 已知墙和关闭节点不可扩展

            // 乐观规划把未知格视为通路；执行时只走一步，随后用新视野重算。
            int action_exploration_value = exploration_value(
                known,
                visited,
                weights,
                node.cell,
                direction,
                width,
                height);
            bool unknown_step =
                known[edge] != 1 || known[next] != 1;
            int step_cost = unknown_step
                ? unknown_step_cost * 1000
                : 1000;                                 // 已知一步，未知区域按保守代价估计
            int next_distance =
                distance[node.cell] + step_cost;        // 经过当前节点的候选距离
            if (next_distance >= distance[next]) continue;
                                                        // 候选距离不更短时跳过
            distance[next] = next_distance;             // 更新邻居累计距离
            parent[next] = node.cell;                   // 记录邻居父节点
            open.push({
                (long long)next_distance + heuristic(next) -
                    (long long)action_exploration_value *
                        exploration_weight / 1000,
                action_exploration_value,
                next_distance,
                order++,
                next,                                   // 把邻居加入优先队列
            });
        }
    }
    return {};                                          // 当前已知地图上无法规划
}

static vector<int> plan_to_frontier(
    const vector<uint8_t> &known,
    const vector<uint8_t> &pruned,
    int width,
    int height,
    int start)
{
    vector<int> parent(known.size(), -1);               // 记录前沿路径的父节点
    vector<int> queue{start};                           // BFS 队列从当前位置开始
    vector<uint8_t> seen(known.size());                 // 标记已知可通行格是否入队
    seen[start] = 1;                                    // 当前位置已经访问
    // 从当前位置做 BFS，遇到第一个未知格就返回，避免无谓遍历整张已知图。
    for (size_t head = 0; head < queue.size(); ++head)  // 按层处理队列
    {
        int cell = queue[head];                         // 当前正在扩展的格子
        for (int direction = 0; direction < 4; ++direction) // 遍历四方向
        {
            int edge = -1;                              // 中间边位下标
            int next = room_step(
                cell,
                direction,
                width,
                height,
                edge);                                  // 跨两格寻找房间邻居
            if (next < 0 || known[edge] != 1) continue; // 只能沿已知开放边位前进
            if (pruned[edge]) continue;                 // 不可行出口按墙处理
            if (known[next] == 0)                       // 首次遇到未知格
            {
                parent[next] = cell;                    // 未知格接在当前格之后
                return rebuild(parent, start, next);    // 返回通往未知前沿的路径
            }
            if (known[next] == 1 && !seen[next])        // 已知通路可以继续搜索
            {
                seen[next] = 1;                         // 标记邻居已经访问
                parent[next] = cell;                    // 记录邻居父节点
                queue.push_back(next);                  // 邻居加入 BFS 队列
            }
        }
    }
    return {};                                          // 没有可发现的未知前沿
}

// 在“未知格全部按通路、已知出口开放”的乐观图上去掉一个待判出口，
// 判断该出口的盲点能否从另一条路线到达终点。若不能，走进盲点后只能
// 原路退回本出口，因此这个选择对到达已知终点没有探索价值。
static bool optimistic_reaches_goal_without_edge(
    const Maze &m,
    const vector<uint8_t> &known,
    int origin,
    int blocked_edge)
{
    vector<uint8_t> reached(m.wall.size());
    vector<int> queue{m.end};
    reached[m.end] = 1;

    for (size_t head = 0; head < queue.size(); ++head)
    {
        int room = queue[head];
        for (int direction = 0; direction < 4; ++direction)
        {
            int edge = -1;
            int next = room_step(
                room, direction, m.w, m.h, edge);
            if (next < 0 ||
                edge == blocked_edge ||
                known[edge] == 2 ||
                known[next] == 2 ||
                reached[next])
                continue;

            // 未知的房间和边位在乐观地图中都可通行。
            reached[next] = 1;
            queue.push_back(next);
        }
    }
    return reached[origin] != 0;
}

void mark_infeasible_exits(
    const Maze &m,
    const vector<uint8_t> &known,
    vector<uint8_t> &blocked_exit)
{
    fill(blocked_exit.begin(), blocked_exit.end(), 0);

    for (int row = 1; row < m.h - 1; row += 2)
    {
        for (int col = 1; col < m.w - 1; col += 2)
        {
            int waiting = m.index(row, col);
            if (known[waiting] != 1) continue;

            for (int direction = 0; direction < 4; ++direction)
            {
                int edge = -1;
                int blind = room_step(
                    waiting, direction, m.w, m.h, edge);
                if (blind < 0 ||
                    known[edge] != 1 ||
                    known[blind] != 0)
                    continue;

                // 出口本身已经确认开放，但目标可行性必须由盲点经由
                // 其它乐观通路得到，不能靠走进盲点后立即原路返回自证。
                if (!optimistic_reaches_goal_without_edge(
                        m, known, blind, edge))
                    blocked_exit[edge] = 1;
            }
        }
    }
}

void mark_infeasible_decisions(
    const Maze &m,
    const vector<uint8_t> &known,
    int origin,
    vector<uint8_t> &blocked_step)
{
    fill(blocked_step.begin(), blocked_step.end(), 0);
    if (origin < 0 || origin >= int(known.size()) ||
        known[origin] != 1)
        return;

    for (int direction = 0; direction < 4; ++direction)
    {
        int edge = -1;
        int next = room_step(
            origin, direction, m.w, m.h, edge);
        if (next < 0 ||
            known[edge] != 1 ||
            known[next] == 2)
            continue;

        // 选择 origin -> next 后，必须能从 next 继续前进并到达终点。
        // 去掉这一步本身可排除“走过去再沿同一步原路返回”的自证。
        if (!optimistic_reaches_goal_without_edge(
                m, known, next, edge))
            blocked_step[edge] = 1;
    }
}

struct DfsFrame
{
    int cell;                                           // 当前房间
    int heading;                                        // 进入房间时的朝向
    int next_offset;                                    // 下一个待检查的相对转向
};

static bool traversable_exit_step(
    const vector<uint8_t> &known,
    int width,
    int height,
    int position,
    int direction,
    int &next,
    int &edge)
{
    next = room_step(position, direction, width, height, edge);
    // 出口已确认开放时，允许跨入尚未看见的盲点；进入后再感知目标房间。
    return next >= 0 && known[edge] == 1 && known[next] != 2;
}

// 右手法则和剪枝都以显式 DFS 栈推进；prune=false 时为右手法则基线。
static LimitedResult run_limited_dfs(const Maze &m, bool prune)
{
    LimitedResult out;
    vector<uint8_t> known(m.wall.size());
    vector<uint8_t> visited(m.wall.size());
    vector<uint8_t> pruned(m.wall.size());
    vector<uint8_t> pruned_ever(m.wall.size());
    vector<DfsFrame> stack{{m.start, -1, 0}};
    int position = m.start;

    sense(m, known, position);
    out.path.push_back(position);
    visited[position] = 1;
    while (!stack.empty() && position != m.end)
    {
        sense(m, known, position);
        if (prune)
        {
            mark_infeasible_decisions(m, known, position, pruned);
            for (int cell = 0; cell < int(pruned.size()); ++cell)
                pruned_ever[cell] |= pruned[cell];
            out.replans++;
        }

        DfsFrame &frame = stack.back();
        if (frame.heading < 0)
        {
            for (int direction = 0; direction < 4; ++direction)
            {
                int next = -1;
                int edge = -1;
                if (traversable_exit_step(
                        known,
                        m.w,
                        m.h,
                        position,
                        direction,
                        next,
                        edge))
                {
                    frame.heading = direction;
                    break;
                }
            }
        }

        bool advanced = false;
        while (frame.heading >= 0 && frame.next_offset < 4)
        {
            int turn = (frame.next_offset == 0 ? 1 :
                        frame.next_offset == 1 ? 0 :
                        frame.next_offset == 2 ? 3 : 2);
            frame.next_offset++;
            int direction = (frame.heading + turn) & 3;
            int next = -1;
            int edge = -1;
            if (!traversable_exit_step(
                    known,
                    m.w,
                    m.h,
                    position,
                    direction,
                    next,
                    edge))
                continue;
            if (visited[next]) continue;
            if (prune && pruned[edge])
                continue;                               // 不可行出口按墙处理

            stack.push_back({next, direction, 0});
            visited[next] = 1;
            position = next;
            out.path.push_back(position);
            out.moves++;
            advanced = true;
            break;
        }
        if (advanced) continue;

        if (stack.size() == 1) break;                   // 所有已知分支均已穷尽
        int parent = stack[stack.size() - 2].cell;
        stack.pop_back();
        position = parent;
        out.path.push_back(position);                   // 回溯也计作一次实际移动
        out.moves++;
        out.revisits++;                                 // 回到栈中房间必然产生重复访问
    }

    out.found = position == m.end;
    for (uint8_t state : known) out.observed += state != 0;
    for (uint8_t state : pruned_ever) out.pruned += state != 0;
    return out;
}

static bool known_first_step(
    const vector<uint8_t> &known,
    int position,
    int next)
{
    if (next < 0 || next >= int(known.size()) || known[next] == 2)
        return false;
    int edge = (position + next) / 2;
    return edge >= 0 && edge < int(known.size()) && known[edge] == 1;
}

// 乐观地图上的重规划搜索：未知格暂时视作通路，每次移动后重新感知。
// 探索价值以字典序中的极小权重参与决策：只有主估计值相同时才改变顺序。
static LimitedResult run_optimistic_value_search(
    const Maze &m,
    int heuristic_weight,
    int unknown_step_cost,
    int commit_steps,
    const ExplorationWeights &weights,
    bool use_pruning = false,
    int exploration_weight = 0)
{
    LimitedResult out;
    vector<uint8_t> known(m.wall.size());
    vector<uint8_t> pruned(m.wall.size());
    vector<uint8_t> pruned_ever(m.wall.size());
    vector<uint8_t> visited(m.wall.size());
    int position = m.start;
    int limit = m.w * m.h * 12;

    visited[position] = 1;
    out.path.push_back(position);
    sense(m, known, position);

    for (int step = 0;
         step < limit && position != m.end;
         ++step)
    {
        sense(m, known, position);
        out.replans++;
        if (use_pruning)
        {
            mark_infeasible_decisions(m, known, position, pruned);
            for (size_t cell = 0; cell < pruned.size(); ++cell)
                pruned_ever[cell] |= pruned[cell];
        }
        vector<int> path = plan_optimistically(
            known,
            pruned,
            visited,
            m.w,
            m.h,
            position,
            m.end,
            heuristic_weight,
            unknown_step_cost,
            weights,
            exploration_weight);
        if (path.size() < 2 ||
            !known_first_step(known, position, path[1]))
        {
            path = plan_to_frontier(
                known,
                pruned,
                m.w,
                m.h,
                position);
        }
        if (path.size() < 2 ||
            !known_first_step(known, position, path[1]))
            break;

        for (size_t i = 1;
             i < path.size() && int(i) <= commit_steps;
             ++i)
        {
            int next = path[i];
            if (!known_first_step(known, position, next))
                break;
            position = next;
            out.path.push_back(position);
            out.moves++;
            if (visited[position]) out.revisits++;
            visited[position] = 1;
            if (position == m.end) break;
        }
    }

    out.found = position == m.end;
    for (uint8_t state : known) out.observed += state != 0;
    for (uint8_t state : pruned_ever) out.pruned += state != 0;
    return out;
}

// 反向 Dijkstra：每步从终点求乐观图中所有房间的剩余估代价。
// value_model=0 不启用未来视野；1 为线性距离衰减；2 为指数距离衰减。
static LimitedResult run_reverse_cost_exploration(
    const Maze &m,
    int value_model = 2,
    int decay = 500,
    int reward_weight = 250,
    int unknown_step_cost = 8)
{
    struct ReverseNode
    {
        int distance;
        int room;
    };
    struct ReverseGreater
    {
        bool operator()(const ReverseNode &a, const ReverseNode &b) const
        {
            if (a.distance != b.distance)
                return a.distance > b.distance;
            return a.room > b.room;
        }
    };
    constexpr int INF = 1 << 29;
    constexpr int KNOWN_STEP = 1;

    LimitedResult out;
    vector<uint8_t> known(m.wall.size());
    vector<uint8_t> visited(m.wall.size());
    int position = m.start;
    int limit = m.w * m.h * 12;
    visited[position] = 1;
    out.path.push_back(position);
    sense(m, known, position);

    for (int decision = 0;
         decision < limit && position != m.end;
         ++decision)
    {
        sense(m, known, position);
        out.replans++;

        // remaining[v] 是乐观图中从房间 v 正向到达终点的最小累计估代价。
        vector<int> remaining(m.wall.size(), INF);
        priority_queue<
            ReverseNode,
            vector<ReverseNode>,
            ReverseGreater> queue;
        remaining[m.end] = 0;
        queue.push({0, m.end});

        while (!queue.empty())
        {
            ReverseNode current = queue.top();
            queue.pop();
            if (current.distance != remaining[current.room]) continue;

            // 当前反向节点作为正向移动的目标 v；u 是能够正向到达 v 的邻居。
            int target = current.room;
            for (int direction = 0; direction < 4; ++direction)
            {
                int edge = -1;
                int source = room_step(
                    target,
                    direction,
                    m.w,
                    m.h,
                    edge);
                if (source < 0 ||
                    known[source] == 2 ||
                    known[target] == 2 ||
                    known[edge] == 2)
                    continue;

                // 正向移动 source → target 的代价由目标是否已知决定。
                int step_cost =
                    known[edge] == 1 && known[target] == 1
                        ? KNOWN_STEP
                        : unknown_step_cost;
                int candidate = current.distance + step_cost;
                if (candidate >= remaining[source]) continue;
                remaining[source] = candidate;
                queue.push({candidate, source});
            }
        }

        array<double, 4> direction_information{};
        if (value_model != 0 && reward_weight != 0)
        {
            // 当前探索树内的已知路径距离；只经过双方都已知开放的一步。
            vector<int> tree_distance(m.wall.size(), -1);
            vector<int> first_direction(m.wall.size(), -1);
            vector<int> rooms{position};
            tree_distance[position] = 0;
            for (size_t head = 0; head < rooms.size(); ++head)
            {
                int room = rooms[head];
                for (int direction = 0; direction < 4; ++direction)
                {
                    int edge = -1;
                    int next = room_step(
                        room, direction, m.w, m.h, edge);
                    if (next < 0 ||
                        known[edge] != 1 ||
                        known[next] != 1 ||
                        tree_distance[next] >= 0)
                        continue;
                    tree_distance[next] =
                        tree_distance[room] + 1;
                    first_direction[next] =
                        room == position
                            ? direction
                            : first_direction[room];
                    rooms.push_back(next);
                }
            }

            for (int room : rooms)
            {
                vector<int> exits;
                for (int direction = 0; direction < 4; ++direction)
                {
                    int edge = -1;
                    int next = room_step(
                        room, direction, m.w, m.h, edge);
                    if (next >= 0 &&
                        known[edge] == 1 &&
                        known[next] == 0)
                        exits.push_back(direction);
                }
                if (exits.empty()) continue;

                // 每个出口沿直线在乐观地图上最多可继续看到 n 个房间。
                // 单出口价值为 1-0.5^n，对四个可能方向求和并归一化。
                double expected_view = 0;
                for (int exit_direction : exits)
                {
                    int current = room;
                    int count = 0;
                    while (true)
                    {
                        int edge = -1;
                        int next = room_step(
                            current,
                            exit_direction,
                            m.w,
                            m.h,
                            edge);
                        if (next < 0 ||
                            known[edge] == 2 ||
                            known[next] == 2)
                            break;
                        count++;
                        current = next;
                    }
                    expected_view +=
                        1.0 - pow(0.5, double(count));
                }
                expected_view /= 4.0;

                int distance = tree_distance[room];
                double distance_factor = 0;
                if (value_model == 1)
                    distance_factor = max(
                        0.0,
                        1.0 - double(distance) /
                            double(max(1, decay)));
                else
                    distance_factor = pow(
                        double(decay) / 1000.0,
                        double(distance));
                double information =
                    expected_view * distance_factor;

                if (distance == 0)
                {
                    for (int exit_direction : exits)
                        direction_information[exit_direction] =
                            max(direction_information[exit_direction],
                                information);
                }
                else
                {
                    int direction = first_direction[room];
                    if (direction >= 0)
                        direction_information[direction] =
                            max(direction_information[direction],
                                information);
                }
            }
        }

        int best_direction = -1;
        double best_adjusted_cost = 1e100;
        int best_exploration = -1;
        for (int direction = 0; direction < 4; ++direction)
        {
            int edge = -1;
            int next = -1;
            if (!traversable_exit_step(
                    known,
                    m.w,
                    m.h,
                    position,
                    direction,
                    next,
                    edge) ||
                remaining[next] == INF)
                continue;
            int step_cost =
                known[edge] == 1 && known[next] == 1
                    ? KNOWN_STEP
                    : unknown_step_cost;
            int action_cost = step_cost + remaining[next];
            double adjusted_cost =
                double(action_cost) -
                double(reward_weight) / 1000.0 *
                    direction_information[direction];
            int exploration = exploration_value(
                known,
                visited,
                TUNED_WEIGHTS,
                position,
                direction,
                m.w,
                m.h);
            if (adjusted_cost < best_adjusted_cost ||
                (adjusted_cost == best_adjusted_cost &&
                 exploration > best_exploration))
            {
                best_direction = direction;
                best_adjusted_cost = adjusted_cost;
                best_exploration = exploration;
            }
        }
        if (best_direction < 0) break;

        int next = -1;
        int edge = -1;
        if (!traversable_exit_step(
                known,
                m.w,
                m.h,
                position,
                best_direction,
                next,
                edge))
            break;
        position = next;
        out.path.push_back(position);
        out.moves++;
        if (visited[position]) out.revisits++;
        visited[position] = 1;
    }

    out.found = position == m.end;
    for (uint8_t state : known) out.observed += state != 0;
    return out;
}

LimitedResult limited_run_tuned(
    const Maze &m,
    int q_information,
    int q_novelty,
    int v_exits,
    int v_mean_value,
    int exploration_weight)
{
    ExplorationWeights weights{
        v_exits,
        v_mean_value,
        q_information,
        q_novelty,
    };
    LimitedResult out = run_optimistic_value_search(
        m,
        6,
        8,
        1,
        weights,
        false,
        exploration_weight);
    PathResult shortest = run_solver(m, BFS);
    out.shortest = shortest.found
        ? int(shortest.path.size()) - 1
        : 0;
    return out;
}

LimitedResult limited_run_exploration_tuned(
    const Maze &m,
    bool weighted,
    int q_information,
    int q_novelty,
    int v_exits,
    int v_mean_value,
    int exploration_weight)
{
    ExplorationWeights weights{
        v_exits,
        v_mean_value,
        q_information,
        q_novelty,
    };
    LimitedResult out = run_optimistic_value_search(
        m,
        weighted ? 6 : 1,
        weighted ? 8 : 1,
        1,
        weights,
        true,
        exploration_weight);
    PathResult shortest = run_solver(m, BFS);
    out.shortest = shortest.found
        ? int(shortest.path.size()) - 1
        : 0;
    return out;
}

LimitedResult limited_run_reverse_value_tuned(
    const Maze &m,
    int value_model,
    int decay,
    int reward_weight,
    int unknown_step_cost)
{
    LimitedResult out = run_reverse_cost_exploration(
        m,
        value_model,
        decay,
        reward_weight,
        unknown_step_cost);
    PathResult shortest = run_solver(m, BFS);
    out.shortest = shortest.found
        ? int(shortest.path.size()) - 1
        : 0;
    return out;
}

LimitedResult limited_run_pruning_ablation(
    const Maze &m,
    LimitedMode mode,
    bool use_pruning)
{
    LimitedResult out;
    if (mode == LIMITED_ASTAR)
        out = run_optimistic_value_search(
            m,
            1,
            1,
            1,
            BASE_WEIGHTS,
            use_pruning);
    else if (mode == VALUE_GUIDED)
        out = run_optimistic_value_search(
            m,
            6,
            8,
            1,
            TUNED_WEIGHTS,
            use_pruning);
    PathResult shortest = run_solver(m, BFS);
    out.shortest = shortest.found
        ? int(shortest.path.size()) - 1
        : 0;
    return out;
}

LimitedResult limited_run(const Maze &m, LimitedMode mode)
{
    LimitedResult out;
    if (mode == LIMITED_ASTAR)
        out = run_optimistic_value_search(
            m,
            1,
            1,
            1,
            BASE_WEIGHTS,
            true);
    else if (mode == VALUE_GUIDED)
        out = run_optimistic_value_search(
            m,
            6,
            8,
            1,
            TUNED_WEIGHTS,
            true);
    else if (mode == REVERSE_DP)
        out = run_reverse_cost_exploration(m);
    else
        out = run_limited_dfs(m, mode == PRUNED_DFS);

    // 用完整地图 BFS 得到理论最短距离，供归一化代价比较。
    PathResult shortest = run_solver(m, BFS);
    out.shortest = shortest.found
        ? int(shortest.path.size()) - 1
        : 0;
    return out;
}
