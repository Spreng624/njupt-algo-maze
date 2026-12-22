#include "src/internal.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <queue>
#include <vector>

using namespace std;

struct Point
{
    int row;
    int col;

    bool operator==(const Point &other) const
    {
        return row == other.row && col == other.col;
    }
};

static Point room_point(const Maze &maze, int room)
{
    return {
        (room / maze.w - 1) / 2,
        (room % maze.w - 1) / 2,
    };
}

static int open_room_neighbor(
    const Maze &maze,
    int room,
    int direction)
{
    int row = room / maze.w;
    int col = room % maze.w;
    int edge_row = row + DR[direction];
    int edge_col = col + DC[direction];
    int next_row = row + DR[direction] * 2;
    int next_col = col + DC[direction] * 2;
    if (!maze.is_open(edge_row, edge_col) ||
        !maze.is_room(next_row, next_col))
        return -1;
    return maze.index(next_row, next_col);
}

struct TopologySearch
{
    PathResult result;
    long long cycle_events = 0;
    int pruned_rooms = 0;
};

static bool point_on_segment(Point a, Point b, Point p)
{
    long long cross =
        (long long)(b.col - a.col) * (p.row - a.row) -
        (long long)(b.row - a.row) * (p.col - a.col);
    if (cross != 0) return false;
    return p.col >= min(a.col, b.col) &&
           p.col <= max(a.col, b.col) &&
           p.row >= min(a.row, b.row) &&
           p.row <= max(a.row, b.row);
}

static int point_location(
    const vector<Point> &polygon,
    Point target)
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
}

static TopologySearch search_topology_pruned_dfs(
    const Maze &maze,
    int direction_rotation)
{
    TopologySearch run;
    auto begin = chrono::steady_clock::now();
    struct Frame
    {
        int room;
        int next_direction;
    };
    vector<Frame> stack;
    vector<int> path;
    vector<uint8_t> visited(maze.wall.size());
    vector<uint8_t> pruned(maze.wall.size());
    vector<int> parent(maze.wall.size(), -1);
    int rows = (maze.h - 1) / 2;
    int cols = (maze.w - 1) / 2;
    vector<int> path_index(rows * cols, -1);
    vector<long long> prefix_area{0};
    vector<uint8_t> prefix_crossings{0};
    Point goal = room_point(maze, maze.end);
    bool goal_inside = false;
    auto coarse_id = [&](Point point)
    {
        return point.row * cols + point.col;
    };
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
    auto vector_cross = [](Point a, Point b)
    {
        return a.row * b.col - a.col * b.row;
    };
    stack.push_back({maze.start, 0});
    path.push_back(maze.start);
    path_index[coarse_id(room_point(maze, maze.start))] = 0;
    visited[maze.start] = 1;
    run.result.visited = 1;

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

    auto mark_opposite_side = [&](const vector<Point> &polygon)
    {
        if (!simple_polygon(polygon)) return;
        long long area2 = 0;
        for (size_t i = 0; i < polygon.size(); i++)
            area2 += vector_cross(
                polygon[i], polygon[(i + 1) % polygon.size()]);
        if (area2 == 0) return;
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
                int room = maze.index(row * 2 + 1, col * 2 + 1);
                if (visited[room]) continue;
                int location =
                    point_location(polygon, Point{row, col});
                if (location == 0) continue;
                if ((location > 0) != goal_inside)
                {
                    if (!pruned[room])
                    {
                        pruned[room] = 1;
                        run.pruned_rooms++;
                    }
                }
            }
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
            if (perimeter[i] == point) return i;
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
    auto mark_inside = [&](const vector<Point> &polygon)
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
                int room = maze.index(row * 2 + 1, col * 2 + 1);
                if (visited[room]) continue;
                if (point_location(polygon, Point{row, col}) <= 0)
                    continue;
                if (!pruned[room])
                {
                    pruned[room] = 1;
                    run.pruned_rooms++;
                }
            }
    };
    auto mark_boundary_pocket = [&](int contact, int candidate)
    {
        vector<Point> path_polygon;
        for (int k = contact; k < int(path.size()); k++)
            path_polygon.push_back(room_point(maze, path[k]));
        Point probe = room_point(maze, candidate);
        path_polygon.push_back(probe);
        Point start = path_polygon.front();
        vector<Point> clockwise = boundary_arc(probe, start, 1);
        vector<Point> counterclockwise = boundary_arc(probe, start, -1);
        auto append_arc = [&](vector<Point> &polygon, vector<Point> arc)
        {
            if (arc.empty()) return;
            // arc 的最后一点是起点；它已在 path_polygon 中。
            for (int i = 0; i + 1 < int(arc.size()); i++)
                polygon.push_back(arc[i]);
        };
        vector<Point> polygon1 = path_polygon;
        vector<Point> polygon2 = path_polygon;
        append_arc(polygon1, clockwise);
        append_arc(polygon2, counterclockwise);
        if (!simple_polygon(polygon1) || !simple_polygon(polygon2))
            return;
        int goal1 = point_location(polygon1, goal);
        int goal2 = point_location(polygon2, goal);
        if (goal1 > 0 && goal2 <= 0) mark_inside(polygon2);
        if (goal2 > 0 && goal1 <= 0) mark_inside(polygon1);
    };

    auto analyze_cycle = [&](int contact, int candidate)
    {
        int current_index = int(path.size()) - 1;
        Point probe = room_point(maze, candidate);
        long long area2 =
            prefix_area[current_index] - prefix_area[contact] +
            vector_cross(room_point(maze, path.back()), probe) +
            vector_cross(probe, room_point(maze, path[contact]));
        if (area2 == 0) return;
        uint8_t crossings =
            prefix_crossings[current_index] ^ prefix_crossings[contact] ^
            uint8_t(crosses_goal_row(room_point(maze, path.back()), probe)) ^
            uint8_t(crosses_goal_row(probe, room_point(maze, path[contact])));
        goal_inside = crossings != 0;
        vector<Point> polygon;
        for (int k = contact; k <= current_index; k++)
            polygon.push_back(room_point(maze, path[k]));
        polygon.push_back(probe);
        mark_opposite_side(polygon);
    };

    while (!stack.empty())
    {
        Frame &frame = stack.back();
        int current = frame.room;
        if (current == maze.end)
        {
            run.result.found = true;
            break;
        }
        bool advanced = false;
        while (frame.next_direction < 4)
        {
            int direction =
                (direction_rotation + frame.next_direction++) & 3;
            int next = open_room_neighbor(maze, current, direction);
            if (next < 0 || visited[next] || pruned[next]) continue;

            int current_index = int(path.size()) - 1;
            Point probe = room_point(maze, next);
            static const int coarse_dr[4] = {-1, 0, 1, 0};
            static const int coarse_dc[4] = {0, 1, 0, -1};
            for (int direction_index = 0; direction_index < 4;
                 direction_index++)
            {
                Point adjacent{
                    probe.row + coarse_dr[direction_index],
                    probe.col + coarse_dc[direction_index]};
                if (adjacent.row < 0 || adjacent.row >= rows ||
                    adjacent.col < 0 || adjacent.col >= cols)
                    continue;
                int contact = path_index[coarse_id(adjacent)];
                if (contact < 0 || contact >= current_index) continue;
                run.cycle_events++;
                analyze_cycle(contact, next);
            }
            if (pruned[next]) continue;

            bool on_boundary =
                probe.row == 0 || probe.row == rows - 1 ||
                probe.col == 0 || probe.col == cols - 1;
            if (on_boundary)
                for (int contact = 0; contact < current_index; contact++)
                {
                    Point earlier = room_point(maze, path[contact]);
                    bool earlier_on_boundary =
                        earlier.row == 0 || earlier.row == rows - 1 ||
                        earlier.col == 0 || earlier.col == cols - 1;
                    if (!earlier_on_boundary) continue;
                    run.cycle_events++;
                    mark_boundary_pocket(contact, next);
                }
            if (pruned[next]) continue;

            visited[next] = 1;
            parent[next] = current;
            run.result.visited++;
            Point from = room_point(maze, current);
            Point to = room_point(maze, next);
            prefix_area.push_back(
                prefix_area.back() + vector_cross(from, to));
            prefix_crossings.push_back(
                prefix_crossings.back() ^ uint8_t(crosses_goal_row(from, to)));
            stack.push_back({next, 0});
            path_index[coarse_id(to)] = int(path.size());
            path.push_back(next);
            advanced = true;
            break;
        }
        if (advanced) continue;
        run.result.backtracks++;
        path_index[coarse_id(room_point(maze, current))] = -1;
        prefix_area.pop_back();
        prefix_crossings.pop_back();
        path.pop_back();
        stack.pop_back();
    }
    run.result.peak = int(stack.size());
    run.result.ns = chrono::duration_cast<chrono::nanoseconds>(
        chrono::steady_clock::now() - begin).count();
    if (run.result.found)
    {
        vector<int> reverse_path;
        for (int cell = maze.end; cell >= 0; cell = parent[cell])
        {
            reverse_path.push_back(cell);
            if (cell == maze.start) break;
        }
        if (!reverse_path.empty() && reverse_path.back() == maze.start)
        {
            reverse(reverse_path.begin(), reverse_path.end());
            run.result.path = reverse_path;
        }
    }
    return run;
}

int main()
{
    const array<pair<int, int>, 3> sizes = {
        pair<int, int>{31, 23},
        {61, 45},
        {101, 75},
    };
    struct Totals
    {
        int maps = 0;
        int runs = 0;
        int found = 0;
        int same_path = 0;
        int reduced = 0;
        int tied = 0;
        int increased = 0;
        double topology_visited = 0;
        double dfs_visited = 0;
        double bfs_visited = 0;
        double topology_us = 0;
        double dfs_us = 0;
        double cycles = 0;
        double pruned_flags = 0;
        double difference = 0;
        double squared_difference = 0;
    };
    array<Totals, 3> totals;
    for (int size_index = 0; size_index < 3; size_index++)
    {
        auto [width, height] = sizes[size_index];
        for (uint32_t seed = 20261200; seed < 20261230; seed++)
        {
            GenResult generated = run_generator(
                width, height, seed, WILSON, RANDOM_ENDPOINTS);
            PathResult bfs = run_solver(generated.maze, BFS);
            totals[size_index].maps++;
            for (int rotation = 0; rotation < 4; rotation++)
            {
                PathResult dfs = run_solver(
                    generated.maze, DFS, rotation);
                TopologySearch topology =
                    search_topology_pruned_dfs(
                        generated.maze, rotation);
                Totals &sum = totals[size_index];
                sum.runs++;
                sum.found += topology.result.found;
                sum.same_path += topology.result.path == bfs.path;
                int difference =
                    dfs.visited - topology.result.visited;
                sum.reduced += difference > 0;
                sum.tied += difference == 0;
                sum.increased += difference < 0;
                sum.topology_visited += topology.result.visited;
                sum.dfs_visited += dfs.visited;
                sum.bfs_visited += bfs.visited;
                sum.topology_us += topology.result.ns / 1000.0;
                sum.dfs_us += dfs.ns / 1000.0;
                sum.cycles += topology.cycle_events;
                sum.pruned_flags += topology.pruned_rooms;
                sum.difference += difference;
                sum.squared_difference += double(difference) * difference;
            }
        }
    }

    Totals overall;
    auto add_totals = [](Totals &into, const Totals &from)
    {
        into.maps += from.maps;
        into.runs += from.runs;
        into.found += from.found;
        into.same_path += from.same_path;
        into.reduced += from.reduced;
        into.tied += from.tied;
        into.increased += from.increased;
        into.topology_visited += from.topology_visited;
        into.dfs_visited += from.dfs_visited;
        into.bfs_visited += from.bfs_visited;
        into.topology_us += from.topology_us;
        into.dfs_us += from.dfs_us;
        into.cycles += from.cycles;
        into.pruned_flags += from.pruned_flags;
        into.difference += from.difference;
        into.squared_difference += from.squared_difference;
    };
    auto print_totals = [](const char *label, const Totals &sum)
    {
        double mean_difference = sum.difference / sum.runs;
        double variance = (
            sum.squared_difference -
            double(sum.runs) * mean_difference * mean_difference) /
            double(sum.runs - 1);
        double paired_t = variance <= 0
            ? 0
            : mean_difference /
              sqrt(variance / double(sum.runs));
        cout << label
             << " maps=" << sum.maps
             << " runs=" << sum.runs
             << " found=" << sum.found
             << " same=" << sum.same_path
             << " reduced=" << sum.reduced
             << " tied=" << sum.tied
             << " increased=" << sum.increased
             << " topo_visited=" << sum.topology_visited / sum.runs
             << " dfs_visited=" << sum.dfs_visited / sum.runs
             << " bfs_visited=" << sum.bfs_visited / sum.runs
             << " saved=" << mean_difference
             << " saved_percent=" << 100.0 * mean_difference /
                    (sum.dfs_visited / sum.runs)
             << " paired_t=" << paired_t
             << " topo_us=" << sum.topology_us / sum.runs
             << " dfs_us=" << sum.dfs_us / sum.runs
             << " cycles=" << sum.cycles / sum.runs
             << " pruned_flags=" << sum.pruned_flags / sum.runs
             << '\n';
    };
    const array<const char *, 3> labels = {
        "31x23", "61x45", "101x75",
    };
    for (int size_index = 0; size_index < 3; size_index++)
    {
        print_totals(labels[size_index], totals[size_index]);
        add_totals(overall, totals[size_index]);
    }
    print_totals("overall", overall);
    cout << "protocol: Wilson maps only; random start/end; "
            "four direction rotations; paired visited-node comparison\n";
    return overall.found == overall.runs &&
           overall.same_path == overall.runs &&
           overall.increased == 0 ? 0 : 1;
}
