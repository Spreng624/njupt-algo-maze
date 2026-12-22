cmake_minimum_required(VERSION 3.20)
project(maze_algo LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(maze_algo STATIC
    src/ascii.cpp
    src/catalog.cpp
    src/exploration.cpp
    src/generator.cpp
    src/metrics.cpp
    src/solver.cpp
    src/vision.cpp
)
target_include_directories(maze_algo PUBLIC include)

if(EMSCRIPTEN)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/../web/public/wasm")
    add_executable(maze_wasm wasm.cpp)
    target_link_libraries(maze_wasm PRIVATE maze_algo)
    target_link_options(maze_wasm PRIVATE
        --bind
        --no-entry
        -sMODULARIZE=1
        -sEXPORT_ES6=1
        -sEXPORT_NAME=createMazeModule
        -sENVIRONMENT=web,node
        -sALLOW_MEMORY_GROWTH=1
        -sFILESYSTEM=0
        -O3
    )
    set_target_properties(maze_wasm PROPERTIES
        OUTPUT_NAME "maze"
        SUFFIX ".js"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/../web/public/wasm"
    )
else()
    add_executable(expt expt.cpp)
    target_link_libraries(expt PRIVATE maze_algo)
    add_executable(maze_tests test.cpp)
    target_link_libraries(maze_tests PRIVATE maze_algo)
    add_executable(difficulty_probe difficulty_probe.cpp)
    target_link_libraries(difficulty_probe PRIVATE maze_algo)
    add_executable(topology_probe topology_probe.cpp)
    target_link_libraries(topology_probe PRIVATE maze_algo)
    enable_testing()
    add_test(NAME maze_tests COMMAND maze_tests)
    if(MSVC)
        target_compile_options(maze_algo PRIVATE /O2 /W4)
        target_compile_options(expt PRIVATE /O2 /W4)
        target_compile_options(maze_tests PRIVATE /O2 /W4)
        target_compile_options(difficulty_probe PRIVATE /O2 /W4)
        target_compile_options(topology_probe PRIVATE /O2 /W4)
    else()
        target_compile_options(maze_algo PRIVATE -O2 -Wall -Wextra)
        target_compile_options(expt PRIVATE -O2 -Wall -Wextra)
        target_compile_options(maze_tests PRIVATE -O2 -Wall -Wextra)
        target_compile_options(difficulty_probe PRIVATE -O2 -Wall -Wextra)
        target_compile_options(topology_probe PRIVATE -O2 -Wall -Wextra)
        target_link_options(expt PRIVATE -static -static-libgcc -static-libstdc++)
        target_link_options(maze_tests PRIVATE -static -static-libgcc -static-libstdc++)
        target_link_options(difficulty_probe PRIVATE -static -static-libgcc -static-libstdc++)
        target_link_options(topology_probe PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
endif()
