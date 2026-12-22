#include "internal.hpp"

#include <algorithm>
#include <sstream>

using namespace std;

string maze_to_ascii(const Maze &m, const string &path)
{
    string text;
    for (int r = 0; r < m.h; r++)
    {
        for (int c = 0; c < m.w; c++)
        {
            int cell = m.index(r, c);
            text += cell == m.start ? 'P' : cell == m.end ? 'E' : m.wall[cell] ? '#' : '_';
        }
        text += '\n';
    }
    return text + "\nPATH=" + path + "\n";
}

bool parse_ascii(const string &input, Maze &m, string &path, string &error)
{
    vector<string> lines;
    stringstream stream(input);
    string line;
    while (getline(stream, line))
    {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
    }

    int path_line = -1;
    for (int i = 0; i < int(lines.size()); i++)
        if (lines[i].rfind("PATH=", 0) == 0) path_line = i;
    vector<string> maze_lines;
    for (int i = 0; i < (path_line < 0 ? int(lines.size()) : path_line); i++)
        if (!lines[i].empty()) maze_lines.push_back(lines[i]);
    path = path_line < 0 ? "" : lines[path_line].substr(5);
    for (char ch : path)
        if (ch != 'w' && ch != 'a' && ch != 's' && ch != 'd')
        {
            error = "路径只能由小写 wasd 组成";
            return false;
        }
    if (maze_lines.size() < 3)
    {
        error = "迷宫至少需要三行";
        return false;
    }

    int width = int(maze_lines[0].size());
    for (const string &row : maze_lines)
        if (int(row.size()) != width)
        {
            error = "迷宫每行长度必须一致";
            return false;
        }

    m = Maze{width, int(maze_lines.size()), -1, -1, vector<uint8_t>(width * maze_lines.size(), 1)};
    int starts = 0, ends = 0;
    for (int r = 0; r < m.h; r++)
        for (int c = 0; c < m.w; c++)
        {
            char ch = maze_lines[r][c];
            int cell = m.index(r, c);
            if (ch != '#' && ch != '_' && ch != 'P' && ch != 'E')
            {
                error = "迷宫包含非法字符";
                return false;
            }
            m.wall[cell] = ch == '#';
            if (ch == 'P') m.start = cell, starts++;
            if (ch == 'E') m.end = cell, ends++;
        }
    if (starts != 1 || ends != 1)
    {
        error = "迷宫必须包含一个 P 和一个 E";
        return false;
    }
    return true;
}

string validate_maze(const Maze &m)
{
    if (m.w < 5 || m.h < 5 || !(m.w & 1) || !(m.h & 1) ||
        int(m.wall.size()) != m.w * m.h)
        return "格表示法迷宫的宽和高必须是不小于 5 的奇数";
    if (!m.is_inside(m.start / max(m.w, 1), m.start % max(m.w, 1)) ||
        !m.is_inside(m.end / max(m.w, 1), m.end % max(m.w, 1)))
        return "起点或终点越界";
    if (!m.is_room(m.start / m.w, m.start % m.w) ||
        !m.is_room(m.end / m.w, m.end % m.w))
        return "起点和终点必须位于 (2k+1, 2k+1) 房间";
    if (m.start == m.end || m.wall[m.start] || m.wall[m.end])
        return "起点或终点无效";
    for (int r = 0; r < m.h; r++)
        for (int c = 0; c < m.w; c++)
        {
            int cell = m.index(r, c);
            if ((r == 0 || r == m.h - 1 || c == 0 || c == m.w - 1) && !m.wall[cell])
                return "迷宫外边界必须为墙";
            if (m.is_room(r, c) && m.wall[cell])
                return "(2k+1, 2k+1) 房间必须为空";
            if (m.is_wall_node(r, c) && !m.wall[cell])
                return "(2k, 2k) 墙桩必须为墙";
        }
    if (flood_count(m, m.start) != int(count(m.wall.begin(), m.wall.end(), 0)))
        return "起点和终点不连通";
    return "";
}
