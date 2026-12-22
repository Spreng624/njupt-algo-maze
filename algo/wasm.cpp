#include "maze.hpp"

#include <emscripten/bind.h>

using namespace emscripten;
using namespace std;

static string escape_json(const string &text)
{
    string out;
    for (char ch : text)
    {
        if (ch == '"' || ch == '\\') out += '\\';
        if (ch == '\n') out += "\\n";
        else if (ch == '\r') out += "\\r";
        else out += ch;
    }
    return out;
}

static string maze_json(const Maze &m, uint32_t seed)
{
    string json = "{\"ok\":true,\"width\":" + to_string(m.w) +
                  ",\"height\":" + to_string(m.h) +
                  ",\"start\":" + to_string(m.start) +
                  ",\"end\":" + to_string(m.end) +
                  ",\"seed\":" + to_string(seed) + ",\"rows\":[";
    for (int r = 0; r < m.h; r++)
    {
        if (r) json += ',';
        json += '"';
        for (int c = 0; c < m.w; c++)
        {
            int cell = m.index(r, c);
            json += cell == m.start ? 'P' : cell == m.end ? 'E' : m.wall[cell] ? '#' : '_';
        }
        json += '"';
    }
    return json + "]}";
}

static string visibility_json(const vector<uint8_t> &visible)
{
    string json = "{\"ok\":true,\"cells\":[";
    bool first = true;
    for (int i = 0; i < int(visible.size()); i++)
        if (visible[i])
        {
            if (!first) json += ',';
            first = false;
            json += to_string(i);
        }
    return json + "]}";
}

static string size_text(size_t size)
{
    return to_string(size);
}

static string generate_json(int width, int height, uint32_t seed, const string &name)
{
    int generator = find_generator(name);
    if (generator < 0) return "{\"ok\":false,\"error\":\"未知生成算法\"}";
    width = normalize_grid_size(width);
    height = normalize_grid_size(height);
    GenResult result = run_generator(width, height, seed, generator);
    return maze_json(result.maze, seed);
}

static string controlled_generate_json(
    int width,
    int height,
    uint32_t seed,
    double target_difficulty,
    int candidate_count)
{
    ControlledGenResult result = run_generator_controlled(
        width,
        height,
        seed,
        target_difficulty,
        candidate_count);
    string json = maze_json(result.maze, seed);
    json.pop_back();
    json +=
        ",\"targetDifficulty\":" + to_string(result.target_difficulty) +
        ",\"difficulty\":" + to_string(result.difficulty) +
        ",\"difficultyError\":" + to_string(result.difficulty_error) +
        ",\"difficultyCandidates\":" + to_string(result.candidates) +
        ",\"endpointDistance\":" + to_string(result.endpoint_distance) +
        ",\"pathSteps\":" + to_string(result.path_steps) +
        ",\"decisions\":" + to_string(result.decisions) +
        ",\"tortuosity\":" + to_string(result.tortuosity) + "}";
    return json;
}

static string parse_json(const string &text)
{
    Maze maze;
    string path, error;
    if (!parse_ascii(text, maze, path, error))
        return "{\"ok\":false,\"error\":\"" + escape_json(error) + "\"}";
    string json = maze_json(maze, 0);
    json.pop_back();
    return json + ",\"path\":\"" + path + "\"}";
}

static string ascii_json(
    int width,
    int height,
    const string &walls,
    int start,
    int end,
    const string &path)
{
    if (int(walls.size()) != width * height)
        return "{\"ok\":false,\"error\":\"墙体数据长度错误\"}";
    Maze maze{width, height, start, end, vector<uint8_t>(width * height)};
    for (int i = 0; i < int(walls.size()); i++)
        maze.wall[i] = walls[i] == '1';
    return "{\"ok\":true,\"ascii\":\"" + escape_json(maze_to_ascii(maze, path)) + "\"}";
}

static string validate_json(
    int width,
    int height,
    const string &walls,
    int start,
    int end)
{
    if (int(walls.size()) != width * height)
        return "{\"ok\":false,\"error\":\"墙体数据长度错误\"}";
    Maze maze{width, height, start, end, vector<uint8_t>(width * height)};
    for (int i = 0; i < int(walls.size()); i++)
        maze.wall[i] = walls[i] == '1';
    string error = validate_maze(maze);
    return error.empty()
        ? "{\"ok\":true,\"error\":\"\"}"
        : "{\"ok\":false,\"error\":\"" + escape_json(error) + "\"}";
}

static string solve_json(
    int width,
    int height,
    const string &walls,
    int start,
    int end,
    const string &name)
{
    int solver = find_solver(name);
    if (solver < 0) return "{\"ok\":false,\"error\":\"未知求解算法\"}";
    Maze maze{width, height, start, end, vector<uint8_t>(width * height)};
    for (int i = 0; i < int(walls.size()); i++)
        maze.wall[i] = walls[i] == '1';

    string error = validate_maze(maze);
    if (!error.empty())
        return "{\"ok\":false,\"error\":\"" + escape_json(error) + "\"}";
    PathResult result = run_solver(maze, solver, 0, true);
    PathMetrics shape = analyze_path(maze, result.path);
    string json = "{\"ok\":true,\"found\":" + string(result.found ? "true" : "false") +
                  ",\"visited\":" + to_string(result.visited) +
                  ",\"peak\":" + to_string(result.peak) +
                  ",\"elapsedUs\":" + to_string(result.ns / 1000.0) +
                  ",\"stateBytes\":" + size_text(result.bytes) +
                  ",\"decisions\":" + to_string(shape.decisions) +
                  ",\"pathSteps\":" + to_string(shape.room_steps) +
                  ",\"path\":[";
    for (size_t i = 0; i < result.path.size(); i++)
    {
        if (i) json += ',';
        json += to_string(result.path[i]);
    }
    json += "],\"directions\":\"";
    for (size_t i = 1; i < result.path.size(); i++)
    {
        int a = result.path[i - 1], b = result.path[i];
        json += b == a - maze.w ? 'w' : b == a + maze.w ? 's' : b == a - 1 ? 'a' : 'd';
    }
    json += "\",\"events\":[";
    for (size_t i = 0; i < result.events.size(); i++)
    {
        if (i) json += ',';
        const SearchEvent &event = result.events[i];
        json +=
            "{\"kind\":" + to_string(event.kind) +
            ",\"cell\":" + to_string(event.cell) +
            ",\"visited\":" + to_string(event.visited) +
            ",\"frontier\":" + to_string(event.frontier) +
            ",\"edge\":" + to_string(event.edge) + "}";
    }
    return json + "]}";
}

static string visible_json(
    int width,
    int height,
    const string &walls,
    int start,
    int end,
    int position)
{
    Maze maze{width, height, start, end, vector<uint8_t>(width * height)};
    for (int i = 0; i < int(walls.size()); i++)
        maze.wall[i] = walls[i] == '1';
    return visibility_json(front_visible_cells(maze, position));
}

static string apply_path_json(
    int width,
    int height,
    const string &walls,
    int start,
    int end,
    const string &path)
{
    Maze maze{width, height, start, end, vector<uint8_t>(width * height)};
    for (int i = 0; i < int(walls.size()); i++)
        maze.wall[i] = walls[i] == '1';
    auto [cells, position] = apply_path(maze, path);
    string json = "{\"ok\":true,\"position\":" + to_string(position) + ",\"cells\":[";
    for (size_t i = 0; i < cells.size(); i++)
    {
        if (i) json += ',';
        json += to_string(cells[i]);
    }
    return json + "]}";
}

static string limited_json(
    int width,
    int height,
    const string &walls,
    int start,
    int end,
    const string &name)
{
    LimitedMode mode;
    if (name == "right-hand")
        mode = RIGHT_HAND;
    else if (name == "pruned-dfs" || name == "pruned-exploration")
        mode = PRUNED_DFS;
    else if (name == "limited-astar" || name == "optimistic-astar")
        mode = LIMITED_ASTAR;
    else if (name == "value-guided")
        mode = VALUE_GUIDED;
    else if (name == "reverse-dp")
        mode = REVERSE_DP;
    else
        return "{\"ok\":false,\"error\":\"未知探索算法\"}";
    if (int(walls.size()) != width * height)
        return "{\"ok\":false,\"error\":\"墙体数据长度错误\"}";

    Maze maze{width, height, start, end, vector<uint8_t>(width * height)};
    for (int i = 0; i < int(walls.size()); i++)
        maze.wall[i] = walls[i] == '1';
    string error = validate_maze(maze);
    if (!error.empty())
        return "{\"ok\":false,\"error\":\"" + escape_json(error) + "\"}";

    LimitedResult result = limited_run(maze, mode);
    string json =
        "{\"ok\":true,\"found\":" + string(result.found ? "true" : "false") +
        ",\"moves\":" + to_string(result.moves) +
        ",\"revisits\":" + to_string(result.revisits) +
        ",\"observed\":" + to_string(result.observed) +
        ",\"replans\":" + to_string(result.replans) +
        ",\"pruned\":" + to_string(result.pruned) +
        ",\"shortest\":" + to_string(result.shortest) +
        ",\"path\":[";
    for (size_t i = 0; i < result.path.size(); i++)
    {
        if (i) json += ',';
        json += to_string(result.path[i]);
    }
    json += "],\"directions\":\"";
    for (size_t i = 1; i < result.path.size(); i++)
    {
        int a = result.path[i - 1], b = result.path[i];
        json += b == a - maze.w ? 'w' : b == a + maze.w ? 's' : b == a - 1 ? 'a' : 'd';
    }
    return json + "\"}";
}

EMSCRIPTEN_BINDINGS(maze_engine)
{
    emscripten::function("generate", &generate_json);
    emscripten::function("generateControlled", &controlled_generate_json);
    emscripten::function("parseAscii", &parse_json);
    emscripten::function("toAscii", &ascii_json);
    emscripten::function("validate", &validate_json);
    emscripten::function("solve", &solve_json);
    emscripten::function("visible", &visible_json);
    emscripten::function("applyPath", &apply_path_json);
    emscripten::function("explore", &limited_json);
}
