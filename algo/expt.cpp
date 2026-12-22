#include "src/internal.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>
#include <new>
#include <numeric>
#include <string>
#include <vector>

using namespace std;

namespace
{
constexpr int BASE_SEED = 20261200;
constexpr int FULL_SEEDS = 30;
constexpr int QUICK_SEEDS = 3;
constexpr int BENCHMARK_GENERATOR = WILSON;
constexpr array<LimitedMode, 5> LIMITED_MODES = {
    RIGHT_HAND,
    PRUNED_DFS,
    LIMITED_ASTAR,
    VALUE_GUIDED,
    REVERSE_DP,
};

struct alignas(max_align_t) AllocationHeader
{
    size_t size;
};

atomic<size_t> live_bytes{0};
atomic<size_t> observed_peak{0};
atomic<bool> measuring{false};

void *tracked_allocate(size_t size)
{
    size_t actual = max<size_t>(size, 1);
    void *raw = malloc(sizeof(AllocationHeader) + actual);
    if (!raw) throw bad_alloc();
    auto *header = static_cast<AllocationHeader *>(raw);
    header->size = actual;
    size_t live = live_bytes.fetch_add(actual) + actual;
    if (measuring.load())
    {
        size_t peak = observed_peak.load();
        while (live > peak &&
               !observed_peak.compare_exchange_weak(peak, live))
        {
        }
    }
    return header + 1;
}

void tracked_free(void *pointer)
{
    if (!pointer) return;
    auto *header = static_cast<AllocationHeader *>(pointer) - 1;
    live_bytes.fetch_sub(header->size);
    free(header);
}

size_t begin_memory_sample()
{
    size_t baseline = live_bytes.load();
    observed_peak.store(baseline);
    measuring.store(true);
    return baseline;
}

size_t end_memory_sample(size_t baseline)
{
    measuring.store(false);
    size_t peak = observed_peak.load();
    return peak > baseline ? peak - baseline : 0;
}

struct Stats
{
    vector<double> values;

    void add(double value) { values.push_back(value); }

    double mean() const
    {
        if (values.empty()) return 0;
        return accumulate(values.begin(), values.end(), 0.0) /
               double(values.size());
    }

    double stddev() const
    {
        if (values.empty()) return 0;
        double average = mean();
        double sum = 0;
        for (double value : values)
        {
            double delta = value - average;
            sum += delta * delta;
        }
        return sqrt(sum / double(values.size()));
    }
};

struct GenerationRecord
{
    int generator;
    int size_index;
    uint32_t seed;
    double time_us;
    size_t heap_peak;
    bool valid;
    PathMetrics path;
    double difficulty;
    double dfs_backtrack_rate;
    double branch_ratio;
    double direction_balance;
};

struct GeneratedCase
{
    int generator;
    int size_index;
    uint32_t seed;
    Maze maze;
    double time_us;
    size_t heap_peak;
};

struct SearchRecord
{
    int generator;
    int size_index;
    uint32_t seed;
    int solver;
    bool found;
    int path_steps;
    int visited;
    double time_us;
    size_t heap_peak;
    int backtracks;
    int direction_rotation;
};

struct LimitedRecord
{
    int generator;
    int size_index;
    uint32_t seed;
    int mode;
    bool found;
    int moves;
    int revisits;
    int observed;
    int replans;
    int pruned;
    int shortest;
    int map_cells;
};

struct TuningRecord
{
    int q_information;
    int q_novelty;
    int v_exits;
    int v_mean_value;
    double train_cost;
};

struct ExplorationTuningRecord
{
    bool weighted;
    int q_information;
    int q_novelty;
    int v_exits;
    int v_mean_value;
    int exploration_weight;
    double train_cost;
};

struct ReverseRatioRecord
{
    int unknown_cost;
    int reward_weight;
    int train_found;
    double train_cost;
};

string size_label(int size_index)
{
    static const array<string, 3> labels = {"31x23", "61x45", "101x75"};
    return labels[size_index];
}

string limit_algorithm_name(LimitedMode mode)
{
    if (mode == RIGHT_HAND) return "right-hand";
    if (mode == PRUNED_DFS) return "pruned-dfs";
    if (mode == LIMITED_ASTAR) return "limited-astar";
    if (mode == VALUE_GUIDED) return "value-guided";
    return "reverse-dp";
}

double normalized_cost(const LimitedRecord &record)
{
    return record.shortest == 0
        ? 0
        : double(record.moves) / double(record.shortest);
}

double excess_cost(const LimitedRecord &record)
{
    return max(0.0, normalized_cost(record) - 1.0);
}

double revisit_rate(const LimitedRecord &record)
{
    return record.moves == 0
        ? 0
        : double(record.revisits) / double(record.moves);
}

double replan_rate(const LimitedRecord &record)
{
    return record.moves == 0
        ? 0
        : double(record.replans) / double(record.moves);
}

double coverage_ratio(const LimitedRecord &record)
{
    return record.map_cells == 0
        ? 0
        : double(record.observed) / double(record.map_cells);
}

struct MazeStructure
{
    int floors;
    int edges;
    int connected;
};

MazeStructure inspect_structure(const Maze &maze)
{
    MazeStructure structure{
        int(count(maze.wall.begin(), maze.wall.end(), 0)),
        0,
        flood_count(maze, maze.start),
    };
    for (int r = 0; r < maze.h; r++)
        for (int c = 0; c < maze.w; c++)
        {
            if (maze.is_open(r, c) && maze.is_open(r, c + 1)) structure.edges++;
            if (maze.is_open(r, c) && maze.is_open(r + 1, c)) structure.edges++;
        }
    return structure;
}

double branch_point_ratio(const Maze &maze)
{
    int branch_points = 0;
    int rooms = 0;
    for (int r = 1; r < maze.h - 1; r += 2)
        for (int c = 1; c < maze.w - 1; c += 2)
        {
            rooms++;
            branch_points += open_degree(maze, maze.index(r, c)) >= 3;
        }
    return rooms == 0 ? 0 : double(branch_points) / double(rooms);
}

double rooted_direction_balance(const Maze &maze)
{
    int root = maze.index(1, 1);
    vector<int> queue{root};
    vector<uint8_t> seen(maze.wall.size());
    array<int, 4> directions{};
    int edges = 0;
    seen[root] = 1;

    for (size_t head = 0; head < queue.size(); head++)
    {
        int room = queue[head];
        int r = room / maze.w;
        int c = room % maze.w;
        for (int direction = 0; direction < 4; direction++)
        {
            int nr = r + DR[direction] * 2;
            int nc = c + DC[direction] * 2;
            if (!maze.is_room(nr, nc)) continue;
            int edge = maze.index(
                r + DR[direction],
                c + DC[direction]);
            int next = maze.index(nr, nc);
            if (maze.wall[edge] || seen[next]) continue;
            seen[next] = 1;
            directions[direction]++;
            edges++;
            queue.push_back(next);
        }
    }
    if (edges == 0) return 0;

    double entropy = 0;
    for (int count : directions)
        if (count > 0)
        {
            double probability = double(count) / double(edges);
            entropy -= probability * log2(probability);
        }
    return entropy / 2.0;
}

Stats collect(const vector<double> &values)
{
    Stats stats;
    for (double value : values) stats.add(value);
    return stats;
}

vector<double> generation_values(
    const vector<GenerationRecord> &records,
    int generator,
    int size_index,
    double (*field)(const GenerationRecord &))
{
    vector<double> values;
    for (const GenerationRecord &record : records)
        if (record.generator == generator && record.size_index == size_index)
            values.push_back(field(record));
    return values;
}

vector<double> search_values(
    const vector<SearchRecord> &records,
    int solver,
    int size_index,
    double (*field)(const SearchRecord &))
{
    vector<double> values;
    for (const SearchRecord &record : records)
        if (record.solver == solver && record.size_index == size_index)
            values.push_back(field(record));
    return values;
}

vector<double> limited_values(
    const vector<LimitedRecord> &records,
    int mode,
    int size_index,
    double (*field)(const LimitedRecord &))
{
    vector<double> values;
    for (const LimitedRecord &record : records)
        if (record.mode == mode && record.size_index == size_index)
            values.push_back(field(record));
    return values;
}

double get_path_steps(const GenerationRecord &record)
{
    return record.path.room_steps;
}

double get_difficulty(const GenerationRecord &record)
{
    return record.difficulty;
}

double get_tortuosity(const GenerationRecord &record)
{
    return record.path.tortuosity;
}

double get_decisions(const GenerationRecord &record)
{
    return record.path.decisions;
}

double get_dfs_backtrack_rate(const GenerationRecord &record)
{
    return record.dfs_backtrack_rate;
}

double get_branch_ratio(const GenerationRecord &record)
{
    return record.branch_ratio;
}

double get_direction_balance(const GenerationRecord &record)
{
    return record.direction_balance;
}

double get_generation_time(const GenerationRecord &record)
{
    return record.time_us;
}

double get_generation_heap(const GenerationRecord &record)
{
    return double(record.heap_peak);
}

double get_search_time(const SearchRecord &record)
{
    return record.time_us;
}

double get_search_heap(const SearchRecord &record)
{
    return double(record.heap_peak);
}

double get_search_visited(const SearchRecord &record)
{
    return record.visited;
}

double get_search_steps(const SearchRecord &record)
{
    return record.path_steps;
}

vector<double> generation_metric_values(
    const vector<GenerationRecord> &records,
    int generator,
    double (*field)(const GenerationRecord &))
{
    vector<double> values;
    for (const GenerationRecord &record : records)
        if (record.generator == generator) values.push_back(field(record));
    return values;
}

void print_header(const string &title)
{
    cout << '\n' << title << '\n';
    cout << string(min<size_t>(title.size(), 100), '-') << '\n';
}
}

void *operator new(size_t size) { return tracked_allocate(size); }
void *operator new[](size_t size) { return tracked_allocate(size); }
void operator delete(void *pointer) noexcept { tracked_free(pointer); }
void operator delete[](void *pointer) noexcept { tracked_free(pointer); }
void operator delete(void *pointer, size_t) noexcept { tracked_free(pointer); }
void operator delete[](void *pointer, size_t) noexcept { tracked_free(pointer); }

int main(int argc, char **argv)
{
    cout.imbue(locale::classic());

    string output_dir = "output";
    bool quick = false;
    for (int i = 1; i < argc; i++)
    {
        string argument = argv[i];
        if (argument == "--quick")
            quick = true;
        else
            output_dir = argument;
    }

    filesystem::create_directories(output_dir);

    const vector<pair<int, int>> sizes = quick
        ? vector<pair<int, int>>{{31, 23}}
        : vector<pair<int, int>>{{31, 23}, {61, 45}, {101, 75}};
    const int seeds = quick ? QUICK_SEEDS : FULL_SEEDS;
    ofstream generation_file(output_dir + "/generation.csv");
    ofstream search_file(output_dir + "/search.csv");
    ofstream limited_file(output_dir + "/limited.csv");
    ofstream tuning_file(output_dir + "/tuning.csv");
    ofstream exploration_tuning_file(
        output_dir + "/exploration_tuning.csv");
    ofstream reverse_tuning_file(
        output_dir + "/reverse_tuning.csv");
    if (!generation_file || !search_file ||
        !limited_file || !tuning_file ||
        !exploration_tuning_file || !reverse_tuning_file)
    {
        cerr << "Cannot create output files in " << output_dir << '\n';
        return 1;
    }

    generation_file << "generator,width,height,seed,valid,generation_us,"
                       "generation_heap_bytes,branch_ratio,direction_balance,"
                       "path_steps,tortuosity,decisions,solution_path_length,"
                       "side_branch_length,difficulty,"
                       "dfs_backtrack_rate\n";
    search_file << "generator,width,height,seed,algorithm,found,path_steps,"
                   "visited,time_us,heap_peak_bytes,backtracks,"
                   "direction_rotation\n";
    limited_file << "generator,width,height,seed,algorithm,found,moves,"
                    "revisits,observed,replans,pruned,shortest,"
                    "normalized_cost\n";
    tuning_file << "q_information,q_novelty,v_exits,v_mean_value,"
                   "train_cost,selected\n";
    exploration_tuning_file
        << "estimator,q_information,q_novelty,v_exits,v_mean_value,"
           "exploration_weight,train_cost,validation_cost,all_cost,"
           "selected\n";
    reverse_tuning_file
        << "known_cost,unknown_cost,gamma,reward_weight,"
           "train_found,train_cost,validation_cost,all_cost,selected\n";
    vector<GenerationRecord> generation_records;
    vector<GeneratedCase> generated_cases;
    vector<SearchRecord> search_records;
    vector<LimitedRecord> limited_records;
    const int expected_maps =
        GENERATOR_COUNT * int(sizes.size()) * seeds;
    generated_cases.reserve(expected_maps);
    generation_records.reserve(expected_maps);
    search_records.reserve(
        seeds * int(sizes.size()) * SOLVER_COUNT * 4);
    limited_records.reserve(
        seeds * int(sizes.size()) * LIMITED_MODES.size());

    cout << "Maze algorithm experiments\n";
    cout << "mode=" << (quick ? "quick" : "full")
         << ", sizes=";
    for (size_t i = 0; i < sizes.size(); i++)
        cout << (i ? "," : "") << sizes[i].first << 'x' << sizes[i].second;
    cout << ", seeds=" << seeds << ", seed_base=" << BASE_SEED
         << ", endpoints=random, search_generator="
         << generator_name(BENCHMARK_GENERATOR)
         << ", limited_view=room-3x3\n";
    cout << "output=" << filesystem::absolute(output_dir).string() << '\n';

    int generated_count = 0;
    int solver_count = 0;
    int solver_found = 0;
    int limited_count = 0;
    int limited_found = 0;

    cout << "phase 1/3: generating all maps before benchmarks\n";
    for (int generator = 0; generator < GENERATOR_COUNT; generator++)
    {
        for (int size_index = 0; size_index < int(sizes.size()); size_index++)
        {
            auto [width, height] = sizes[size_index];
            for (int seed_index = 0; seed_index < seeds; seed_index++)
            {
                uint32_t seed = BASE_SEED + seed_index;
                size_t baseline = begin_memory_sample();
                GenResult generated = run_generator(
                    width,
                    height,
                    seed,
                    generator,
                    RANDOM_ENDPOINTS);
                size_t generation_heap = end_memory_sample(baseline);
                MazeStructure structure = inspect_structure(generated.maze);
                double branch_ratio = branch_point_ratio(generated.maze);
                double direction_balance =
                    rooted_direction_balance(generated.maze);
                bool connected = structure.connected == structure.floors;
                bool tree =
                    connected && structure.edges == structure.floors - 1;
                bool valid =
                    connected && tree &&
                    generated.maze.is_room(
                        generated.maze.start / generated.maze.w,
                        generated.maze.start % generated.maze.w) &&
                    generated.maze.is_room(
                        generated.maze.end / generated.maze.w,
                        generated.maze.end % generated.maze.w) &&
                    generated.maze.start != generated.maze.end;

                GenerationRecord generation{
                    generator,
                    size_index,
                    seed,
                    generated.ns / 1000.0,
                    generation_heap,
                    valid,
                    PathMetrics{},
                    0.0,
                    0,
                    branch_ratio,
                    direction_balance,
                };
                generation_records.push_back(generation);
                generated_cases.push_back({
                    generator,
                    size_index,
                    seed,
                    generated.maze,
                    generated.ns / 1000.0,
                    generation_heap,
                });
                generated_count++;
            }
        }
        cerr << "completed " << generator_name(generator) << " ("
             << generated_count << " maps)\n";
    }

    cout << "phase 2/3: search benchmarks, event recording off, "
            "four direction rotations\n";
    for (int case_index = 0;
         case_index < int(generated_cases.size());
         case_index++)
    {
        const GeneratedCase &current = generated_cases[case_index];
        if (current.generator != BENCHMARK_GENERATOR)
        {
            PathResult bfs = run_solver(current.maze, BFS);
            double dfs_rate_sum = 0;
            for (int rotation = 0; rotation < 4; rotation++)
            {
                PathResult dfs = run_solver(current.maze, DFS, rotation);
                dfs_rate_sum +=
                    dfs.visited == 0
                        ? 0
                        : double(dfs.backtracks) / double(dfs.visited);
            }
            GenerationRecord &record = generation_records[case_index];
            record.path = analyze_path(current.maze, bfs.path);
            record.difficulty =
                difficulty_coefficient(current.maze, record.path);
            record.dfs_backtrack_rate = dfs_rate_sum / 4.0;
            continue;
        }

        array<int, SOLVER_COUNT> solver_order{0, 1, 2, 3};
        for (int solver = 0; solver < SOLVER_COUNT; solver++)
            (void)run_solver(
                current.maze,
                solver,
                0);

        PathMetrics bfs_path;
        double dfs_rate_sum = 0;

        for (int rotation = 0; rotation < 4; rotation++)
        {
            Rng order_rng(
                current.seed ^
                uint32_t(0x9e3779b9u * uint32_t(rotation + 1)));
            for (int i = int(solver_order.size()) - 1; i > 0; i--)
            {
                int other = order_rng.pick(i + 1);
                swap(solver_order[i], solver_order[other]);
            }

            for (int run_order = 0;
                 run_order < int(solver_order.size());
                 run_order++)
            {
                int solver = solver_order[run_order];
                size_t baseline = begin_memory_sample();
                PathResult path_result = run_solver(
                    current.maze,
                    solver,
                    rotation);
                size_t solver_heap = end_memory_sample(baseline);
                PathMetrics path =
                    analyze_path(current.maze, path_result.path);
                double backtrack_rate = path_result.visited == 0
                    ? 0
                    : double(path_result.backtracks) /
                      double(path_result.visited);

                if (solver == BFS && rotation == 0)
                    bfs_path = path;
                if (solver == DFS)
                    dfs_rate_sum += backtrack_rate;

                search_records.push_back({
                    current.generator,
                    current.size_index,
                    current.seed,
                    solver,
                    path_result.found,
                    path.room_steps,
                    path_result.visited,
                    path_result.ns / 1000.0,
                    solver_heap,
                    path_result.backtracks,
                    rotation,
                });
                solver_count++;
                solver_found += path_result.found;

                search_file
                    << generator_name(current.generator) << ','
                    << sizes[current.size_index].first << ','
                    << sizes[current.size_index].second << ','
                    << current.seed << ',' << solver_name(solver) << ','
                    << path_result.found << ',' << path.room_steps << ','
                    << path_result.visited << ',' << fixed
                    << setprecision(3) << path_result.ns / 1000.0 << ','
                    << solver_heap << ',' << path_result.backtracks << ','
                    << rotation << '\n';
            }
        }

        GenerationRecord &record = generation_records[case_index];
        record.path = bfs_path;
        record.difficulty =
            difficulty_coefficient(current.maze, record.path);
        record.dfs_backtrack_rate = dfs_rate_sum / 4.0;
    }
    cerr << "completed search benchmarks (" << solver_count << " runs)\n";

    cout << "phase 3/4: tuning Q/V weights\n";
    vector<array<int, 2>> weight_sets;
    for (int first = 1; first <= 9; ++first)
        weight_sets.push_back({first * 10, (10 - first) * 10});

    int train_seed_count = quick ? 1 : 10;
    vector<TuningRecord> tuning_records;
    tuning_records.reserve(
        weight_sets.size() * weight_sets.size());
    for (const array<int, 2> &q : weight_sets)
        for (const array<int, 2> &v : weight_sets)
        {
            double cost_sum = 0;
            int cases = 0;
            for (const GeneratedCase &current : generated_cases)
            {
                if (current.generator != BENCHMARK_GENERATOR ||
                    int(current.seed - BASE_SEED) >= train_seed_count)
                    continue;
                LimitedResult tuned = limited_run_tuned(
                    current.maze,
                    q[0],
                    q[1],
                    v[0],
                    v[1]);
                cost_sum += tuned.shortest == 0
                    ? 0
                    : double(tuned.moves) / double(tuned.shortest);
                cases++;
            }
            tuning_records.push_back({
                q[0],
                q[1],
                v[0],
                v[1],
                cases == 0 ? 0 : cost_sum / double(cases),
            });
        }
    stable_sort(
        tuning_records.begin(),
        tuning_records.end(),
        [](const TuningRecord &a, const TuningRecord &b)
        {
            return a.train_cost < b.train_cost;
        });
    const TuningRecord &best_weights = tuning_records.front();

    auto tuning_evaluation = [&](bool validation_only)
    {
        double cost_sum = 0;
        int cases = 0;
        for (const GeneratedCase &current : generated_cases)
        {
            if (current.generator != BENCHMARK_GENERATOR) continue;
            int seed_index = int(current.seed - BASE_SEED);
            if (validation_only &&
                seed_index < train_seed_count)
                continue;
            LimitedResult tuned = limited_run_tuned(
                current.maze,
                best_weights.q_information,
                best_weights.q_novelty,
                best_weights.v_exits,
                best_weights.v_mean_value);
            cost_sum += tuned.shortest == 0
                ? 0
                : double(tuned.moves) / double(tuned.shortest);
            cases++;
        }
        return cases == 0 ? 0 : cost_sum / double(cases);
    };
    double validation_cost = tuning_evaluation(true);
    double all_cost = tuning_evaluation(false);

    for (size_t i = 0; i < tuning_records.size(); ++i)
    {
        const TuningRecord &record = tuning_records[i];
        tuning_file
            << record.q_information << ','
            << record.q_novelty << ','
            << record.v_exits << ','
            << record.v_mean_value << ','
            << fixed << setprecision(6)
            << record.train_cost << ','
            << (i == 0 ? 1 : 0) << '\n';
    }
    cout << "Q information/novelty = "
         << best_weights.q_information << '/'
         << best_weights.q_novelty
         << ", V exits/mean = "
         << best_weights.v_exits << '/'
         << best_weights.v_mean_value << '\n';
    cout << "grid=" << tuning_records.size()
         << ", train_cost=" << fixed << setprecision(3)
         << best_weights.train_cost
         << ", validation_cost=" << validation_cost
         << ", all_cost=" << all_cost << '\n';

    const array<int, 6> exploration_weights = {
        0, 100, 250, 500, 1000, 2000};
    vector<ExplorationTuningRecord> exploration_records;
    exploration_records.reserve(
        2 * weight_sets.size() * weight_sets.size() *
        exploration_weights.size());
    for (bool weighted : {false, true})
        for (const array<int, 2> &q : weight_sets)
            for (const array<int, 2> &v : weight_sets)
                for (int exploration_weight : exploration_weights)
                {
                    double cost_sum = 0;
                    int cases = 0;
                    for (const GeneratedCase &current : generated_cases)
                    {
                        if (current.generator != BENCHMARK_GENERATOR ||
                            int(current.seed - BASE_SEED) >=
                                train_seed_count)
                            continue;
                        LimitedResult result =
                            limited_run_exploration_tuned(
                                current.maze,
                                weighted,
                                q[0],
                                q[1],
                                v[0],
                                v[1],
                                exploration_weight);
                        cost_sum += result.shortest == 0
                            ? 0
                            : double(result.moves) /
                                  double(result.shortest);
                        cases++;
                    }
                    exploration_records.push_back({
                        weighted,
                        q[0],
                        q[1],
                        v[0],
                        v[1],
                        exploration_weight,
                        cases == 0 ? 0 : cost_sum / double(cases),
                    });
                }

    array<int, 2> best_exploration = {-1, -1};
    array<int, 2> best_tie_exploration = {-1, -1};
    for (int i = 0; i < int(exploration_records.size()); ++i)
    {
        int row = exploration_records[i].weighted ? 1 : 0;
        if (best_exploration[row] < 0 ||
            exploration_records[i].train_cost <
                exploration_records[best_exploration[row]].train_cost)
            best_exploration[row] = i;
        if (exploration_records[i].exploration_weight == 0 &&
            (best_tie_exploration[row] < 0 ||
             exploration_records[i].train_cost <
                 exploration_records[best_tie_exploration[row]].train_cost))
            best_tie_exploration[row] = i;
    }

    auto exploration_evaluation =
        [&](const ExplorationTuningRecord &record, bool validation_only)
    {
        double cost_sum = 0;
        int cases = 0;
        for (const GeneratedCase &current : generated_cases)
        {
            if (current.generator != BENCHMARK_GENERATOR) continue;
            int seed_index = int(current.seed - BASE_SEED);
            if (validation_only &&
                seed_index < train_seed_count)
                continue;
            LimitedResult result =
                limited_run_exploration_tuned(
                    current.maze,
                    record.weighted,
                    record.q_information,
                    record.q_novelty,
                    record.v_exits,
                    record.v_mean_value,
                    record.exploration_weight);
            cost_sum += result.shortest == 0
                ? 0
                : double(result.moves) / double(result.shortest);
            cases++;
        }
        return cases == 0 ? 0 : cost_sum / double(cases);
    };

    for (int estimator = 0; estimator < 2; ++estimator)
    {
        const ExplorationTuningRecord &best =
            exploration_records[best_exploration[estimator]];
        double selected_validation =
            exploration_evaluation(best, true);
        double selected_all =
            exploration_evaluation(best, false);
        double tie_all = exploration_evaluation(
            exploration_records[best_tie_exploration[estimator]],
            false);
        double no_view_sum = 0;
        int no_view_cases = 0;
        for (const GeneratedCase &current : generated_cases)
        {
            if (current.generator != BENCHMARK_GENERATOR) continue;
            LimitedResult result = limited_run_exploration_tuned(
                current.maze,
                estimator == 1,
                0, 0, 0, 0,
                0);
            no_view_sum += result.shortest == 0
                ? 0
                : double(result.moves) / double(result.shortest);
            no_view_cases++;
        }
        double no_view_all =
            no_view_cases == 0
                ? 0
                : no_view_sum / double(no_view_cases);
        for (int i = 0; i < int(exploration_records.size()); ++i)
        {
            const ExplorationTuningRecord &record =
                exploration_records[i];
            if (int(record.weighted) != estimator) continue;
            bool selected = i == best_exploration[estimator];
            exploration_tuning_file
                << (record.weighted ? "weighted" : "optimistic") << ','
                << record.q_information << ','
                << record.q_novelty << ','
                << record.v_exits << ','
                << record.v_mean_value << ','
                << record.exploration_weight << ','
                << fixed << setprecision(6)
                << record.train_cost << ',';
            if (selected)
                exploration_tuning_file
                    << selected_validation << ','
                    << selected_all << ',';
            else
                exploration_tuning_file << ",,";
            exploration_tuning_file << (selected ? 1 : 0) << '\n';
        }
        cout << (best.weighted ? "weighted" : "optimistic")
             << " exploration tuning: beta="
             << best.exploration_weight / 1000.0
             << ", Q=" << best.q_information << '/'
             << best.q_novelty
             << ", V=" << best.v_exits << '/'
             << best.v_mean_value
             << ", train=" << fixed << setprecision(3)
             << best.train_cost
             << ", validation=" << selected_validation
             << ", all=" << selected_all
             << ", no_view=" << no_view_all
             << ", best_tie=" << tie_all << '\n';
    }

    const array<int, 8> unknown_costs = {
        2, 4, 6, 8, 10, 12, 16, 24};
    const array<int, 1> reward_weights = {250};
    vector<ReverseRatioRecord> reverse_ratio_records;
    reverse_ratio_records.reserve(
        unknown_costs.size() * reward_weights.size());
    for (int unknown_cost : unknown_costs)
        for (int reward_weight : reward_weights)
        {
            double cost_sum = 0;
            int found = 0;
            int cases = 0;
            for (const GeneratedCase &current : generated_cases)
            {
                if (current.generator != BENCHMARK_GENERATOR ||
                    int(current.seed - BASE_SEED) >= train_seed_count)
                    continue;
                LimitedResult result =
                    limited_run_reverse_value_tuned(
                        current.maze,
                        2,
                        500,
                        reward_weight,
                        unknown_cost);
                found += result.found;
                cost_sum += result.shortest == 0
                    ? 0
                    : double(result.moves) /
                          double(result.shortest);
                cases++;
            }
            reverse_ratio_records.push_back({
                unknown_cost,
                reward_weight,
                found,
                cases == 0 ? 0 : cost_sum / double(cases),
            });
        }

    auto reverse_ratio_evaluation =
        [&](const ReverseRatioRecord &record, bool validation_only)
    {
        double cost_sum = 0;
        int found = 0;
        int cases = 0;
        for (const GeneratedCase &current : generated_cases)
        {
            if (current.generator != BENCHMARK_GENERATOR) continue;
            int seed_index = int(current.seed - BASE_SEED);
            if (validation_only &&
                seed_index < train_seed_count)
                continue;
            LimitedResult result =
                limited_run_reverse_value_tuned(
                    current.maze,
                    2,
                    500,
                    record.reward_weight,
                    record.unknown_cost);
            found += result.found;
            cost_sum += result.shortest == 0
                ? 0
                : double(result.moves) /
                      double(result.shortest);
            cases++;
        }
        return pair<double, int>{
            cases == 0 ? 0 : cost_sum / double(cases),
            found};
    };

    int best_ratio = -1;
    for (int i = 0; i < int(reverse_ratio_records.size()); ++i)
    {
        const ReverseRatioRecord &record =
            reverse_ratio_records[i];
        if (record.train_found !=
            train_seed_count * int(sizes.size()))
            continue;
        if (best_ratio < 0 ||
            record.train_cost <
                reverse_ratio_records[best_ratio].train_cost)
            best_ratio = i;
    }
    pair<double, int> best_ratio_validation{0, 0};
    pair<double, int> best_ratio_all{0, 0};
    if (best_ratio >= 0)
    {
        best_ratio_validation = reverse_ratio_evaluation(
            reverse_ratio_records[best_ratio], true);
        best_ratio_all = reverse_ratio_evaluation(
            reverse_ratio_records[best_ratio], false);
    }
    for (int i = 0; i < int(reverse_ratio_records.size()); ++i)
    {
        const ReverseRatioRecord &record =
            reverse_ratio_records[i];
        bool selected = i == best_ratio;
        reverse_tuning_file
            << "1," << record.unknown_cost << ",500,"
            << record.reward_weight << ','
            << record.train_found << ','
            << fixed << setprecision(6)
            << record.train_cost << ',';
        if (selected)
            reverse_tuning_file
                << best_ratio_validation.first << ','
                << best_ratio_all.first << ',';
        else
            reverse_tuning_file << ",,";
        reverse_tuning_file << (selected ? 1 : 0) << '\n';
    }
    if (best_ratio >= 0)
    {
        const ReverseRatioRecord &best =
            reverse_ratio_records[best_ratio];
        cout << "reverse ratio tuning: 1:"
             << best.unknown_cost << ':'
             << best.reward_weight / 1000.0
             << " (gamma=0.5), train="
             << fixed << setprecision(3)
             << best.train_cost
             << ", validation=" << best_ratio_validation.first
             << ", all=" << best_ratio_all.first
             << ", found=" << best_ratio_validation.second
             << "+" << best_ratio_all.second << '\n';
    }

    cout << "phase 4/4: limited-view experiments\n";
    for (const GeneratedCase &current : generated_cases)
    {
        if (current.generator != BENCHMARK_GENERATOR) continue;
        for (LimitedMode mode : LIMITED_MODES)
        {
            LimitedResult result = limited_run(current.maze, mode);
            LimitedRecord limited{
                current.generator,
                current.size_index,
                current.seed,
                mode,
                result.found,
                result.moves,
                result.revisits,
                result.observed,
                result.replans,
                result.pruned,
                result.shortest,
                sizes[current.size_index].first *
                    sizes[current.size_index].second,
            };
            limited_records.push_back(limited);
            limited_count++;
            limited_found += result.found;
            limited_file
                << generator_name(current.generator) << ','
                << sizes[current.size_index].first << ','
                << sizes[current.size_index].second << ','
                << current.seed << ','
                << limit_algorithm_name(mode) << ',' << result.found << ','
                << result.moves << ',' << result.revisits << ','
                << result.observed << ',' << result.replans << ','
                << result.pruned << ',' << result.shortest << ','
                << fixed << setprecision(6)
                << normalized_cost(limited) << '\n';
        }
    }

    for (const GenerationRecord &record : generation_records)
    {
        const GeneratedCase &current = generated_cases[
            &record - generation_records.data()];
        PrunedDfsDifficulty pruned =
            analyze_pruned_dfs_difficulty(current.maze);
        generation_file
            << generator_name(record.generator) << ','
            << sizes[record.size_index].first << ','
            << sizes[record.size_index].second << ',' << record.seed << ','
            << record.valid << ',' << fixed << setprecision(3)
            << current.time_us << ',' << current.heap_peak << ','
            << setprecision(6) << record.branch_ratio << ','
            << record.direction_balance << ',' << record.path.room_steps
            << ',' << record.path.tortuosity << ','
            << record.path.decisions << ','
            << pruned.solution_edges << ','
            << pruned.side_branch_edges << ','
            << record.difficulty << ','
            << record.dfs_backtrack_rate << '\n';
    }

    print_header("Q1  Generator uniformity and difficulty");
    cout << left << setw(14) << "generator"
         << right << setw(8) << "valid"
         << setw(10) << "branch%"
         << setw(12) << "dir_balance" << '\n';
    for (int generator = 0; generator < GENERATOR_COUNT; generator++)
    {
        int valid = 0;
        int total = 0;
        for (const GenerationRecord &record : generation_records)
            if (record.generator == generator)
            {
                total++;
                valid += record.valid;
            }
        vector<double> branch_values =
            generation_metric_values(generation_records, generator, get_branch_ratio);
        vector<double> direction_values =
            generation_metric_values(generation_records, generator, get_direction_balance);
        auto mean_of = [](const vector<double> &values)
        {
            return values.empty()
                ? 0.0
                : accumulate(values.begin(), values.end(), 0.0) /
                  double(values.size());
        };
        double branch = mean_of(branch_values);
        double direction_balance = mean_of(direction_values);
        cout << left << setw(14) << generator_name(generator)
             << right << setw(8) << (to_string(valid) + "/" + to_string(total))
             << fixed << setprecision(3)
             << setw(10) << branch * 100.0
             << setw(12) << direction_balance;
        cout << '\n';
    }

    cout << "\nDifficulty (canonical BFS path, mean per generator)\n";
    cout << left << setw(14) << "generator"
         << right << setw(12) << "path_steps"
         << setw(12) << "tortuosity"
         << setw(12) << "decisions"
         << setw(12) << "difficulty"
         << setw(16) << "dfs_bt_rate" << '\n';
    for (int generator = 0; generator < GENERATOR_COUNT; generator++)
    {
        auto average = [&](double (*field)(const GenerationRecord &))
        {
            vector<double> values =
                generation_metric_values(generation_records, generator, field);
            return accumulate(values.begin(), values.end(), 0.0) /
                   double(values.size());
        };
        cout << left << setw(14) << generator_name(generator)
             << right << fixed << setprecision(2)
             << setw(12) << average(get_path_steps)
             << setprecision(4)
             << setw(12) << average(get_tortuosity)
             << setprecision(2)
             << setw(12) << average(get_decisions)
             << setw(12) << average(get_difficulty)
             << setw(16) << average(get_dfs_backtrack_rate) << '\n';
    }
    cout << "branch% = rooms with degree >= 3 / all rooms; "
            "dir_balance = normalized entropy of four rooted edge directions "
            "(1 is balanced);\n"
            "difficulty = side_branch_length / solution_path_length; "
            "dfs_bt_rate = DFS backtracks / DFS visited nodes.\n";
    print_header("Q2  Generation and search performance");
    cout << "Generation (mean of " << seeds << " random-seeded maps)\n";
    cout << left << setw(14) << "generator"
         << setw(9) << "size"
         << right << setw(13) << "time_us"
         << setw(18) << "heap_peak_KiB" << '\n';
    for (int generator = 0; generator < GENERATOR_COUNT; generator++)
        for (int size_index = 0; size_index < int(sizes.size()); size_index++)
        {
            Stats time_stats = collect(generation_values(
                generation_records,
                generator,
                size_index,
                get_generation_time));
            Stats heap_stats = collect(generation_values(
                generation_records,
                generator,
                size_index,
                get_generation_heap));
            cout << left << setw(14) << generator_name(generator)
                 << setw(9) << size_label(size_index)
                 << right << fixed << setprecision(2)
                 << setw(13) << time_stats.mean()
                 << setprecision(1)
                 << setw(18) << heap_stats.mean() / 1024.0 << '\n';
        }

    cout << "\nSearch (mean of "
         << seeds * 4
         << " runs per size: "
         << seeds << " Wilson maps x 4 direction rotations)\n";
    cout << "Event recording is disabled; solver execution order is shuffled "
            "per rotation.\n";
    cout << left << setw(11) << "solver"
         << setw(9) << "size"
         << right << setw(13) << "time_us"
         << setw(18) << "heap_peak_KiB"
         << setw(11) << "visited"
         << setw(11) << "path_steps" << '\n';
    for (int solver = 0; solver < SOLVER_COUNT; solver++)
        for (int size_index = 0; size_index < int(sizes.size()); size_index++)
        {
            Stats times = collect(search_values(
                search_records,
                solver,
                size_index,
                get_search_time));
            Stats visits = collect(search_values(
                search_records,
                solver,
                size_index,
                get_search_visited));
            Stats steps = collect(search_values(
                search_records,
                solver,
                size_index,
                get_search_steps));
            Stats heaps = collect(search_values(
                search_records,
                solver,
                size_index,
                get_search_heap));
            cout << left << setw(11) << solver_name(solver)
                 << setw(9) << size_label(size_index)
                 << right << fixed << setprecision(2)
                 << setw(13) << times.mean()
                 << setprecision(1)
                 << setw(18) << heaps.mean() / 1024.0
                 << setprecision(1)
                 << setw(11) << visits.mean()
                 << setw(11) << steps.mean() << '\n';
        }
    cout << "Complete-map searches found: " << solver_found << '/'
         << solver_count << ".\n";

    print_header("Q3  Limited-view minimum-cost exploration");
    cout << "Overall normalized navigation cost (1.0 is offline-optimal)\n";
    cout << left << setw(18) << "strategy"
         << right << setw(12) << "found"
         << setw(12) << "norm_cost"
         << setw(12) << "excess"
         << setw(12) << "revisit%"
         << setw(12) << "replan%"
         << setw(12) << "pruned"
         << setw(12) << "coverage%" << '\n';
    for (LimitedMode mode : LIMITED_MODES)
    {
        Stats costs;
        Stats excesses;
        Stats revisit_rates;
        Stats replan_rates;
        Stats pruned_cells;
        Stats coverage_ratios;
        int found = 0;
        int total = 0;
        for (const LimitedRecord &record : limited_records)
            if (record.mode == mode)
            {
                costs.add(normalized_cost(record));
                excesses.add(excess_cost(record));
                revisit_rates.add(revisit_rate(record));
                replan_rates.add(replan_rate(record));
                pruned_cells.add(record.pruned);
                coverage_ratios.add(coverage_ratio(record));
                found += record.found;
                total++;
            }
        cout << left << setw(18) << limit_algorithm_name(mode)
             << right << setw(12) << (to_string(found) + "/" + to_string(total))
             << fixed << setprecision(3)
             << setw(12) << costs.mean()
             << setw(12) << excesses.mean()
             << setw(12) << revisit_rates.mean() * 100.0
             << setw(12) << replan_rates.mean() * 100.0
             << setw(12) << pruned_cells.mean()
             << setw(12) << coverage_ratios.mean() * 100.0 << '\n';
    }

    cout << "\nNormalized cost by size (lower is better; 1 is optimal)\n";
    cout << left << setw(18) << "strategy";
    for (int size_index = 0; size_index < int(sizes.size()); size_index++)
        cout << right << setw(12) << size_label(size_index);
    cout << '\n';
    for (LimitedMode mode : LIMITED_MODES)
    {
        cout << left << setw(18) << limit_algorithm_name(mode);
        for (int size_index = 0; size_index < int(sizes.size()); size_index++)
        {
            Stats costs = collect(limited_values(
                limited_records,
                mode,
                size_index,
                normalized_cost));
            cout << right << fixed << setprecision(3)
                 << setw(12) << costs.mean();
        }
        cout << '\n';
    }

    cout << "\nAll limited-view runs use Wilson-generated maps.\n";

    print_header("Validation");
    cout << "generated maps: " << generated_count << '\n';
    cout << "complete-map searches: " << solver_found << '/' << solver_count << '\n';
    cout << "limited-view runs: " << limited_found << '/' << limited_count << '\n';
    cout << "raw CSV files written to "
         << filesystem::absolute(output_dir).string() << '\n';
    cout << "Note: dir_balance is closer to 1 when growth directions are "
            "balanced; normalized limited-view cost is lower-is-better.\n";
    return solver_found == solver_count && limited_found == limited_count
        ? 0
        : 2;
}
