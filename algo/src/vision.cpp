#include "internal.hpp"

using namespace std;

// 看到一间房时，同时看到房间格和它周围一圈边位。
static void reveal_room_window(
    const Maze &m,
    int room,
    vector<uint8_t> &visible)
{
    int room_row = room / m.w;
    int room_col = room % m.w;
    for (int row_offset = -1; row_offset <= 1; ++row_offset)
    {
        for (int col_offset = -1; col_offset <= 1; ++col_offset)
        {
            int row = room_row + row_offset;
            int col = room_col + col_offset;
            if (m.is_inside(row, col)) visible[m.index(row, col)] = 1;
        }
    }
}

static vector<int> visibility_anchors(const Maze &m, int origin)
{
    vector<int> anchors;
    int row = origin / m.w;
    int col = origin % m.w;
    if (m.is_room(row, col)) return {origin};

    // 站在边位上时，以相邻房间作为按房间传播视野的锚点。
    if (row & 1)
    {
        if (m.is_room(row, col - 1))
            anchors.push_back(m.index(row, col - 1));
        if (m.is_room(row, col + 1))
            anchors.push_back(m.index(row, col + 1));
    }
    else
    {
        if (m.is_room(row - 1, col))
            anchors.push_back(m.index(row - 1, col));
        if (m.is_room(row + 1, col))
            anchors.push_back(m.index(row + 1, col));
    }
    return anchors;
}

vector<uint8_t> front_visible_cells(const Maze &m, int origin)
{
    vector<uint8_t> visible(m.wall.size());
    if (!m.is_inside(origin / max(m.w, 1), origin % max(m.w, 1))) return visible;

    visible[origin] = 1;
    visible[m.end] = 1;
    // 在迷宫中始终能辨认终点标记和最外边界。
    for (int row = 0; row < m.h; ++row)
    {
        for (int col = 0; col < m.w; ++col)
        {
            if (row == 0 || row == m.h - 1 ||
                col == 0 || col == m.w - 1)
                visible[m.index(row, col)] = 1;
        }
    }

    int origin_row = origin / m.w;                      // 当前位置行号
    int origin_col = origin % m.w;                      // 当前位置列号
    for (int row_offset = -1; row_offset <= 1; ++row_offset)
    {
        for (int col_offset = -1; col_offset <= 1; ++col_offset)
        {
            int row = origin_row + row_offset;          // 邻域行号
            int col = origin_col + col_offset;          // 邻域列号
            if (m.is_inside(row, col))
                visible[m.index(row, col)] = 1;         // 任意位置都打开局部视野
        }
    }

    vector<int> anchors = visibility_anchors(m, origin);
    for (int room : anchors)
    {
        reveal_room_window(m, room, visible);
    }

    for (int room : anchors)
    {
        int room_row = room / m.w;
        int room_col = room % m.w;
        // 沿四个方向逐段观察：看到墙边即停止，通路边则继续看到下一间房。
        for (int direction = 0; direction < 4; ++direction)
        {
            int row = room_row;
            int col = room_col;
            while (true)
            {
                int next_row = row + DR[direction] * 2;
                int next_col = col + DC[direction] * 2;
                if (!m.is_room(next_row, next_col)) break;

                int edge = m.index(
                    row + DR[direction],
                    col + DC[direction]);
                visible[edge] = 1;
                if (m.wall[edge]) break;

                int next_room = m.index(next_row, next_col);
                reveal_room_window(m, next_room, visible);
                row = next_row;
                col = next_col;
            }
        }
    }
    return visible;
}

pair<vector<int>, int> apply_path(const Maze &m, const string &path)
{
    vector<int> cells{m.start};
    int position = m.start;
    for (char move : path)
    {
        int row = position / m.w;
        int col = position % m.w;
        int row_delta =
            move == 'w' ? -1 : move == 's' ? 1 : 0;
        int col_delta =
            move == 'a' ? -1 : move == 'd' ? 1 : 0;
        int edge_row = row + row_delta;                 // 中间边位行号
        int edge_col = col + col_delta;                 // 中间边位列号
        int next_row = row + row_delta * 2;             // 目标房间行号
        int next_col = col + col_delta * 2;             // 目标房间列号
        if (!m.is_inside(next_row, next_col) ||
            !m.is_room(next_row, next_col) ||
            m.wall[m.index(edge_row, edge_col)] ||
            m.wall[m.index(next_row, next_col)])
            break;
        position = m.index(edge_row, edge_col);
        cells.push_back(position);                      // 中间边位用于绘制路径
        position = m.index(next_row, next_col);
        cells.push_back(position);
    }
    return {cells, position};
}
