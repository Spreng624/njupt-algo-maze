#include "internal.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

using namespace std;

using Clock = chrono::steady_clock;

/*
 * 地图仍保存为完整二维格，不另建图对象：
 * 房间位于奇数坐标，房间邻居相差 2，打开中间边位即可连通。
 * 因此生成算法只需在房间列表与 wall 数组上操作。
 */

// 列出房间格；边位和墙桩不属于生成算法的节点。
static vector<int> room_cells(const Maze &m)
{
    vector<int> cells;                                  // 保存所有逻辑房间的一维下标
    for (int row = 1; row < m.h - 1; row += 2)          // 从第一行房间开始，隔两行取下一行
    {
        for (int col = 1; col < m.w - 1; col += 2)      // 从第一列房间开始，隔两列取下一列
        {
            cells.push_back(m.index(row, col));         // 把二维房间坐标转成一维下标
        }
    }
    return cells;                                       // 返回按行优先排列的房间列表
}

// 房间之间隔着一条边位，因此邻居房间在栅格中相差两步。
static vector<int> room_neighbors(const Maze &m, int cell)
{
    int row = cell / m.w;                               // 由一维下标还原房间所在行
    int col = cell % m.w;                               // 由一维下标还原房间所在列
    vector<int> list;                                   // 保存当前房间的有效邻居
    for (int direction = 0; direction < 4; ++direction) // 依次检查上、右、下、左
    {
        int next_row = row + DR[direction] * 2;         // 邻居房间与当前房间相差两行
        int next_col = col + DC[direction] * 2;         // 邻居房间与当前房间相差两列
        if (next_row > 0 && next_row < m.h - 1 &&
            next_col > 0 && next_col < m.w - 1)         // 排除越过外边界的候选房间
        {
            list.push_back(m.index(next_row, next_col)); // 记录合法邻居的下标
        }
    }
    return list;                                        // 返回当前房间的全部有效邻居
}

// 直接打开两端房间和中间边位，完成一次“凿墙”。
static void open_corridor(Maze &m, int a, int b)
{
    m.wall[a] = 0;                                      // 打开第一个房间
    m.wall[b] = 0;                                      // 打开第二个房间
    m.wall[(a + b) / 2] = 0;                            // 打开两个房间之间的边位
}

// 先开放所有房间，各生成器随后只负责打开树边。
static void open_rooms(Maze &m)
{
    for (int cell : room_cells(m))                      // 遍历所有逻辑房间
    {
        m.wall[cell] = 0;                               // 房间格始终视为可通行
    }
}

static Maze generate(
    Maze m,
    int generator,
    uint32_t seed,
    EndpointMode endpoint_mode)
{
    Rng rng(seed);                                      // 用固定种子初始化随机数生成器
    vector<int> cells = room_cells(m);                  // 获取全部房间，后续算法共享同一集合
    int start_room = cells.front();                     // 从左上角房间开始生成
    m.wall[start_room] = 0;                             // 起点房间必须可通行

    // 每种算法都构造一棵生成树：连通全部房间，并且不形成环。
    if (generator == RECURSIVE)
    {
        vector<uint8_t> in_tree(m.wall.size());         // 标记房间是否已经进入生成树
        vector<int> stack{start_room};                  // 栈中保存当前深度优先路径
        in_tree[start_room] = 1;                        // 左上房间首先加入生成树
        // 栈中始终保存当前深度路径；退栈即回溯到上一个岔路口。
        while (!stack.empty())                          // 还有可以继续回溯的房间
        {
            int cur = stack.back();                     // 当前正在扩展的栈顶房间
            vector<int> next;                           // 保存尚未访问的候选邻居
            for (int neighbor : room_neighbors(m, cur)) // 遍历当前房间的四个邻居
            {
                if (!in_tree[neighbor])                 // 只保留还未进入生成树的邻居
                    next.push_back(neighbor);           // 加入随机候选列表
            }
            if (next.empty())                           // 当前方向已经无路可走
            {
                stack.pop_back();                       // 退回上一层房间
                continue;                               // 继续处理新的栈顶
            }
            int target = next[rng.pick(int(next.size()))]; // 等概率选择一个未访问邻居
            open_corridor(m, cur, target);              // 打通当前房间与目标房间
            in_tree[target] = 1;                        // 标记目标房间已加入生成树
            stack.push_back(target);                    // 沿新分支继续向深处扩展
        }
    }
    else if (generator == BT)
    {
        open_rooms(m);                                  // 先让全部房间本身可通行
        // 只向北方或西方连接，生成快，但结构会残留明显的方向偏差。
        for (int cell : cells)                          // 按行优先顺序处理每个房间
        {
            int row = cell / m.w;                       // 取得房间行号
            int col = cell % m.w;                       // 取得房间列号
            vector<int> choices;                        // 保存允许连接的父房间
            if (row > 1)
                choices.push_back(cell - 2 * m.w);      // 北侧存在房间时加入候选
            if (col > 1)
                choices.push_back(cell - 2);            // 西侧存在房间时加入候选
            if (!choices.empty())                       // 除左上角外至少存在一个父方向
            {
                int chosen =
                    choices[rng.pick(int(choices.size()))]; // 随机选择父房间
                open_corridor(m, cell, chosen);         // 打通当前房间和父房间
            }
        }
    }
    else if (generator == SIDEWINDER)
    {
        open_rooms(m);                                  // 所有房间先是孤立可通行节点
        vector<int> run;                                // 保存当前横向连续段中的房间
        // run 表示同一行内已连成一段的房间，结束时统一向上接树。
        for (int row = 1; row < m.h - 1; row += 2)      // 从上到下逐行处理
        {
            for (int col = 1; col < m.w - 1; col += 2)  // 从左到右处理当前行的房间
            {
                int cell = m.index(row, col);           // 当前房间的一维下标
                run.push_back(cell);                    // 当前房间加入横向连续段
                bool east_edge = col + 2 >= m.w - 1;    // 判断东侧是否还有房间
                if (row == 1)                           // 第一行没有上方可以连接
                {
                    // 第一行没有上方可接，因此只能一直向东延伸。
                    if (!east_edge)
                        open_corridor(m, cell, cell + 2); // 继续向东打通
                    if (east_edge)
                        run.clear();                    // 到达行尾后结束本次 run
                }
                else if (east_edge || rng.unit() < 0.4) // 必须结束 run 或随机决定结束
                {
                    // 随机从 run 中挑一个房间向上连接，保证这段可接入上一行。
                    int chosen = run[rng.pick(int(run.size()))]; // 随机选择向上连接点
                    open_corridor(m, chosen - 2 * m.w, chosen);  // 把连续段接入上一行
                    run.clear();                    // 当前 run 已完成连接
                }
                else
                {
                    open_corridor(m, cell, cell + 2); // 继续横向扩展当前 run
                }
            }
        }
    }
    else if (generator == PRIM)
    {
        struct Edge
        {
            int from;                               // 已接入生成树的一端
            int to;                                 // 尚未接入生成树的一端
        };
        vector<uint8_t> used(m.wall.size());       // 标记房间是否已经使用
        vector<Edge> frontier;                      // 保存候选前沿边
        // frontier 只保存从已访问区跨向未访问区的边，随机抽取候选边扩展树。
        used[start_room] = 1;                       // 左上房间作为初始生成树
        auto add = [&](int cell)                    // 收集与指定房间相连的前沿边
        {
            for (int neighbor : room_neighbors(m, cell)) // 遍历该房间的邻居
            {
                if (!used[neighbor])
                    frontier.push_back({cell, neighbor}); // 只保存跨向未访问区的边
            }
        };
        add(start_room);                            // 初始化从起点产生的前沿边
        while (!frontier.empty())                   // 当前前沿非空时继续生成
        {
            int i = rng.pick(int(frontier.size())); // 随机选择一条前沿边
            Edge edge = frontier[i];                // 取出被选中的边
            frontier[i] = frontier.back();          // 用末尾元素填补空位
            frontier.pop_back();                    // 删除末尾重复元素
            if (used[edge.to]) continue;            // 目标已使用，这条边已经过期
            open_corridor(m, edge.from, edge.to);   // 打开选中边
            used[edge.to] = 1;                      // 记录目标房间已经使用
            add(edge.to);                           // 扩展目标房间产生的新候选边
        }
    }
    else if (generator == WILSON)
    {
        open_rooms(m);                                  // 所有房间先保持可通行
        vector<uint8_t> in_tree(m.wall.size());         // 标记房间是否已经接入树
        // 随机选树根；之后每次随机游走都在接入树时停止。
        int root = cells[rng.pick(int(cells.size()))];  // 随机选择一个根房间
        in_tree[root] = 1;                              // 根房间首先加入生成树
        while (count(in_tree.begin(), in_tree.end(), 1) <
               int(cells.size()))                       // 仍有房间尚未进入树
        {
            vector<int> unvisited;                      // 保存尚未接入树的房间
            for (int cell : cells)                      // 扫描完整房间列表
            {
                if (!in_tree[cell])
                    unvisited.push_back(cell);          // 收集未访问房间
            }
            int cur = unvisited[rng.pick(int(unvisited.size()))];
                                                        // 随机选择随机游走起点
            vector<int> walk{cur};                      // 保存本次无环随机游走路径
            vector<int> walk_index(m.wall.size(), -1);  // 记录房间在路径中的位置
            walk_index[cur] = 0;                        // 起点位于路径第 0 个位置
            while (!in_tree[cur])                       // 尚未接入已有树时继续行走
            {
                vector<int> next = room_neighbors(m, cur); // 获取当前房间邻居
                int target =
                    next[rng.pick(int(next.size()))];   // 随机选择下一房间
                int at = walk_index[target];            // 查询目标是否已经走过
                if (at >= 0)                            // 已走过说明形成回环
                {
                    // 走到本次路径中已有的格子时，删除回环，只保留简单路径。
                    while (int(walk.size()) > at + 1)   // 删除重复节点后的中间段
                    {
                        walk_index[walk.back()] = -1;   // 清除被删节点的位置记录
                        walk.pop_back();                // 从路径尾部删除节点
                    }
                }
                else
                {
                    walk_index[target] = int(walk.size()); // 记录新节点的位置
                    walk.push_back(target);             // 把新节点追加到路径
                }
                cur = target;                           // 移动到目标房间继续游走
            }
            for (size_t i = 1; i < walk.size(); ++i)    // 遍历最终路径中的相邻节点
            {
                open_corridor(m, walk[i - 1], walk[i]); // 打开路径上的每条边
            }
            for (int cell : walk)                       // 遍历本次接入树的房间
            {
                in_tree[cell] = 1;                      // 标记这些房间已经入树
            }
        }
    }
    else if (generator == ELLER)
    {
        open_rooms(m);                                  // 所有房间先保持可通行
        int columns = (m.w - 1) / 2;                    // 逻辑房间列数
        int rows = (m.h - 1) / 2;                       // 逻辑房间行数
        vector<int> set_ids(columns);                   // 当前行每个位置所属的集合
        int next_id = 1;                                // 下一个可分配的集合编号
        // set_ids 记录每个房间所属集合；同一集合已经连通，不能再合并。
        for (int row = 0; row < rows; ++row)            // 从上到下逐行生成
        {
            for (int col = 0; col < columns; ++col)     // 扫描当前行的每个位置
            {
                if (set_ids[col] == 0)
                    set_ids[col] = next_id++;           // 没有集合的位置分配新编号
            }
            int base_row = row * 2 + 1;                 // 逻辑行对应到栅格的实际行
            for (int col = 0; col + 1 < columns; ++col) // 处理相邻两列之间的横向边
            {
                if ((row == rows - 1 || rng.unit() < 0.5) &&
                    set_ids[col] != set_ids[col + 1])   // 最后一行必须合并不同集合
                {
                    int old = set_ids[col + 1];         // 将被替换的右侧集合编号
                    int now = set_ids[col];             // 合并后采用的左侧集合编号
                    replace(
                        set_ids.begin(),
                        set_ids.end(),
                        old,
                        now);                           // 把右集合全部改成左集合编号
                    open_corridor(
                        m,
                        m.index(base_row, col * 2 + 1),
                        m.index(base_row, col * 2 + 3)); // 打通相邻两间房
                }
            }
            if (row == rows - 1) break;                 // 最后一行后不再向下连接

            vector<vector<int>> groups(next_id);        // 按集合编号归类当前行位置
            for (int col = 0; col < columns; ++col)     // 扫描当前行每个位置
            {
                groups[set_ids[col]].push_back(col);    // 把列号加入对应集合
            }
            vector<int> guaranteed(next_id, -1);        // 每个集合指定的保底下行位置
            // 每个集合至少向下连接一次，否则下一行会形成孤立子图。
            for (int id = 1; id < next_id; ++id)        // 遍历所有集合编号
            {
                if (!groups[id].empty())                // 只处理当前行实际存在的集合
                {
                    guaranteed[id] =
                        groups[id][rng.pick(int(groups[id].size()))];
                                                        // 随机指定一个向下连接点
                }
            }
            vector<int> next_row(columns);              // 下一行继承的集合编号
            for (int col = 0; col < columns; ++col)     // 扫描当前行每个位置
            {
                if (col == guaranteed[set_ids[col]] ||
                    rng.unit() < 0.4)                   // 保底下行或以 0.4 概率下连
                {
                    open_corridor(
                        m,
                        m.index(base_row, col * 2 + 1),
                        m.index(base_row + 2, col * 2 + 1)); // 打开向下边位
                    next_row[col] = set_ids[col];       // 下一行同列继承集合编号
                }
            }
            set_ids = next_row;                         // 进入下一行时更新集合状态
        }
    }

    if (endpoint_mode == RANDOM_ENDPOINTS)
    {
        // 端点使用独立随机流，避免不同生成器消耗随机数后导致端点不同。
        Rng endpoint_rng(seed ^ 0x9e3779b9u);           // 用种子派生独立随机流
        m.start =
            cells[endpoint_rng.pick(int(cells.size()))]; // 随机选择起点房间
        do
            m.end =
                cells[endpoint_rng.pick(int(cells.size()))]; // 随机选择终点房间
        while (m.end == m.start);                       // 确保起点和终点不同
    }
    else
    {
        m.start = cells.front();                        // 固定端点模式使用左上角
        m.end = cells.back();                           // 固定端点模式使用右下角
    }
    return m;                                           // 返回生成完成的迷宫
}

GenResult run_generator(
    int width,
    int height,
    uint32_t seed,
    int generator,
    EndpointMode endpoint_mode)
{
    width = normalize_grid_size(width);                 // 把宽度修正为合法奇数
    height = normalize_grid_size(height);               // 把高度修正为合法奇数
    Maze maze{
        width,
        height,
        -1,
        -1,
        vector<uint8_t>(width * height, 1)};            // 初始时所有格子都是墙
    auto begin = Clock::now();                          // 记录生成计时起点
    maze = generate(maze, generator, seed, endpoint_mode); // 执行指定生成算法
    auto end = Clock::now();                            // 记录生成计时终点
    return {
        maze,                                           // 返回生成结果
        chrono::duration_cast<chrono::nanoseconds>(end - begin).count(),
                                                        // 返回纳秒级耗时
    };
}

// 在房间生成树上计算指定起点的距离，用于选择不同远近的终点。
static vector<int> room_tree_distances(const Maze &m, int start)
{
    vector<int> distance(m.wall.size(), -1);
    vector<int> queue{start};
    distance[start] = 0;
    for (size_t head = 0; head < queue.size(); ++head)
    {
        int cell = queue[head];
        int row = cell / m.w;
        int col = cell % m.w;
        for (int direction = 0; direction < 4; ++direction)
        {
            int edge_row = row + DR[direction];
            int edge_col = col + DC[direction];
            int next_row = row + DR[direction] * 2;
            int next_col = col + DC[direction] * 2;
            if (!m.is_open(edge_row, edge_col) ||
                !m.is_room(next_row, next_col))
                continue;
            int next = m.index(next_row, next_col);
            if (distance[next] >= 0) continue;
            distance[next] = distance[cell] + 1;
            queue.push_back(next);
        }
    }
    return distance;
}

static double candidate_difficulty(
    const PathMetrics &metrics,
    const Maze &maze)
{
    return difficulty_coefficient(maze, metrics);
}

ControlledGenResult run_generator_controlled(
    int width,
    int height,
    uint32_t seed,
    double target_difficulty,
    int candidate_count)
{
    width = normalize_grid_size(width);
    height = normalize_grid_size(height);
    target_difficulty = clamp(target_difficulty, 0.0, 100.0);
    candidate_count = clamp(candidate_count, 4, 64);

    struct Candidate
    {
        Maze maze;
        PathMetrics metrics;
        double raw_difficulty;
        double difficulty;
        int endpoint_distance;
    };

    vector<Candidate> candidates;
    candidates.reserve(candidate_count);
    long long total_ns = 0;

    for (int index = 0; index < candidate_count; ++index)
    {
        uint32_t candidate_seed =
            seed + uint32_t(index) * 0x9e3779b9u;
        GenResult generated = run_generator(
            width,
            height,
            candidate_seed,
            WILSON,
            FIXED_ENDPOINTS);
        total_ns += generated.ns;

        Maze maze = generated.maze;
        vector<int> rooms = room_cells(maze);
        Rng endpoint_rng(
            seed ^
            uint32_t(0x85ebca6bu + uint32_t(index) * 0xc2b2ae35u));
        int start = rooms[endpoint_rng.pick(int(rooms.size()))];
        vector<int> distances = room_tree_distances(maze, start);

        vector<pair<int, int>> reachable;
        for (int room : rooms)
            if (room != start && distances[room] > 0)
                reachable.push_back({distances[room], room});
        sort(reachable.begin(), reachable.end());

        double quantile = candidate_count == 1
            ? 0.5
            : 0.05 + 0.90 * double(index) /
                double(candidate_count - 1);
        int endpoint_index = int(
            quantile * double(reachable.size() - 1));
        endpoint_index = clamp(
            endpoint_index,
            0,
            int(reachable.size()) - 1);

        maze.start = start;
        maze.end = reachable[endpoint_index].second;
        PathResult shortest = run_solver(maze, BFS);
        PathMetrics metrics = analyze_path(maze, shortest.path);
        candidates.push_back({
            maze,
            metrics,
            candidate_difficulty(metrics, maze),
            0.0,
            reachable[endpoint_index].first,
        });
    }

    vector<int> order(candidate_count);
    for (int i = 0; i < candidate_count; ++i) order[i] = i;
    sort(
        order.begin(),
        order.end(),
        [&](int a, int b)
        {
            return candidates[a].raw_difficulty <
                   candidates[b].raw_difficulty;
        });

    for (int rank = 0; rank < candidate_count; ++rank)
    {
        candidates[order[rank]].difficulty =
            candidate_count == 1
                ? 50.0
                : 100.0 * double(rank) /
                  double(candidate_count - 1);
    }

    int selected = 0;
    double best_error = 1e9;
    for (int i = 0; i < candidate_count; ++i)
    {
        double error = std::fabs(
            candidates[i].difficulty - target_difficulty);
        if (error < best_error)
        {
            selected = i;
            best_error = error;
        }
    }

    Candidate &best = candidates[selected];
    return {
        best.maze,
        target_difficulty,
        best.difficulty,
        best_error,
        candidate_count,
        best.endpoint_distance,
        best.metrics.room_steps,
        best.metrics.decisions,
        best.metrics.tortuosity,
        total_ns,
    };
}
