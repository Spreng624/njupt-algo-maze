#include "src/internal.hpp"

#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

using namespace std;

int main(int argc, char **argv)
{
    if (argc != 2)
    {
        cerr << "usage: difficulty_probe <output.csv>\n";
        return 2;
    }
    ofstream output(argv[1]);
    if (!output)
    {
        cerr << "cannot open output\n";
        return 1;
    }
    output
        << "generator,width,height,seed,difficulty,solution_edges,"
           "side_branch_edges,side_to_solution,side_fraction\n";

    const array<pair<int, int>, 3> sizes = {
        pair<int, int>{31, 23},
        {61, 45},
        {101, 75},
    };
    for (int generator = 0; generator < GENERATOR_COUNT; generator++)
        for (auto [width, height] : sizes)
            for (uint32_t seed = 20261200; seed < 20261230; seed++)
            {
                GenResult generated = run_generator(
                    width, height, seed, generator, RANDOM_ENDPOINTS);
                PathResult bfs = run_solver(generated.maze, BFS);
                PathMetrics path =
                    analyze_path(generated.maze, bfs.path);
                double difficulty =
                    difficulty_coefficient(generated.maze, path);
                PrunedDfsDifficulty lengths =
                    analyze_pruned_dfs_difficulty(generated.maze);
                int rooms = ((width - 1) / 2) * ((height - 1) / 2);
                int total_edges = rooms - 1;
                if (lengths.solution_edges + lengths.side_branch_edges !=
                    total_edges)
                {
                    cerr << "edge partition mismatch: "
                         << generator_name(generator) << ' '
                         << width << 'x' << height << " seed " << seed
                         << '\n';
                    return 1;
                }
                double fraction = total_edges == 0
                    ? 0
                    : double(lengths.side_branch_edges) /
                      double(total_edges);
                output
                    << generator_name(generator) << ','
                    << width << ',' << height << ',' << seed << ','
                    << fixed << setprecision(6) << difficulty << ','
                    << lengths.solution_edges << ','
                    << lengths.side_branch_edges << ','
                    << lengths.ratio << ',' << fraction << '\n';
            }
    cout << "wrote " << argv[1] << '\n';
    return 0;
}
