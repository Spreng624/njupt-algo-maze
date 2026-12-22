import { getMazeEngine } from "@/lib/maze-engine"

export type MazeAlgorithm =
  | "bfs"
  | "dfs"
  | "astar"
  | "pruned-dfs"

export function normalizeSearchAlgorithm(value: string): MazeAlgorithm {
  if (
    value === "bfs" ||
    value === "dfs" ||
    value === "astar" ||
    value === "pruned-dfs"
  )
    return value
  if (value === "dijkstra" || value === "topology-dfs")
    return "pruned-dfs"
  return "bfs"
}
export type EditTool = "wall" | "start" | "end"
export type GeneratorAlgorithm =
  | "recursive-backtracker"
  | "binary-tree"
  | "sidewinder"
  | "simplified-prim"
  | "wilson"
  | "eller"
export type ViewMode = "full" | "first-person"
export type ExplorationAlgorithm =
  | "right-hand"
  | "pruned-dfs"
  | "limited-astar"
  | "value-guided"
  | "reverse-dp"

export interface MazeData {
  width: number
  height: number
  walls: boolean[]
  start: number
  end: number
  seed: number
}

export interface DifficultyInfo {
  target: number
  actual: number
  error: number
  candidates: number
  endpointDistance: number
  pathSteps: number
  decisions: number
  tortuosity: number
}

export interface ControlledMazeResult {
  maze: MazeData
  difficulty: DifficultyInfo
}

export const SEARCH_EVENT_ENQUEUE = 0
export const SEARCH_EVENT_VISIT = 1
export const SEARCH_EVENT_BACKTRACK = 2

export interface SearchEvent {
  kind:
    | typeof SEARCH_EVENT_ENQUEUE
    | typeof SEARCH_EVENT_VISIT
    | typeof SEARCH_EVENT_BACKTRACK
  cell: number
  visited: number
  frontier: number
  edge: number
}

export interface SearchResult {
  algorithm: MazeAlgorithm
  path: number[]
  events: SearchEvent[]
  directions: string
  found: boolean
  visitedCount: number
  peakFrontier: number
  elapsedMs: number
}

export interface ExplorationResult {
  algorithm: ExplorationAlgorithm
  path: number[]
  directions: string
  found: boolean
  moves: number
  revisits: number
  observed: number
  replans: number
  pruned: number
  shortest: number
}

export interface ParsedMaze {
  maze: MazeData
  path: string
}

export function normalizeGridDimension(value: number) {
  if (!Number.isFinite(value)) return 5
  const size = Math.max(5, Math.trunc(value))
  return size % 2 === 1 ? size : size + 1
}

export function isRoomCell(maze: MazeData, cell: number) {
  if (cell < 0 || cell >= maze.walls.length) return false
  const row = Math.floor(cell / maze.width)
  const col = cell % maze.width
  return (
    row > 0 &&
    row < maze.height - 1 &&
    col > 0 &&
    col < maze.width - 1 &&
    row % 2 === 1 &&
    col % 2 === 1
  )
}

export function isEditableWallCell(maze: MazeData, cell: number) {
  if (cell < 0 || cell >= maze.walls.length) return false
  const row = Math.floor(cell / maze.width)
  const col = cell % maze.width
  return (
    row > 0 &&
    row < maze.height - 1 &&
    col > 0 &&
    col < maze.width - 1 &&
    (row + col) % 2 === 1
  )
}

export function isEditableCellForTool(
  maze: MazeData,
  cell: number,
  tool: EditTool | null,
) {
  if (!tool) return false
  return tool === "start" || tool === "end"
    ? isRoomCell(maze, cell)
    : isEditableWallCell(maze, cell)
}

export function getPathDecisionPoints(maze: MazeData, path: number[]) {
  const decisions = new Set<number>()
  for (const cell of path) {
    if (!isRoomCell(maze, cell)) continue
    const row = Math.floor(cell / maze.width)
    const col = cell % maze.width
    let degree = 0
    for (const [dr, dc] of [
      [-1, 0],
      [1, 0],
      [0, -1],
      [0, 1],
    ]) {
      const next = (row + dr) * maze.width + col + dc
      if (!maze.walls[next]) degree++
    }
    if (degree >= 3) decisions.add(cell)
  }
  return [...decisions]
}

interface MazeResponse {
  ok: boolean
  error?: string
  width: number
  height: number
  start: number
  end: number
  seed: number
  rows: string[]
  path?: string
}

interface ControlledMazeResponse extends MazeResponse {
  targetDifficulty: number
  difficulty: number
  difficultyError: number
  difficultyCandidates: number
  endpointDistance: number
  pathSteps: number
  decisions: number
  tortuosity: number
}

interface SolveResponse {
  ok: boolean
  error?: string
  found: boolean
  visited: number
  peak: number
  elapsedUs: number
  path: number[]
  directions: string
  events: SearchEvent[]
}

interface ExploreResponse {
  ok: boolean
  error?: string
  found: boolean
  moves: number
  revisits: number
  observed: number
  replans: number
  pruned: number
  shortest: number
  path: number[]
  directions: string
}

const ENGINE_GENERATORS: Record<GeneratorAlgorithm, string> = {
  "recursive-backtracker": "recursive",
  "binary-tree": "binary-tree",
  sidewinder: "sidewinder",
  "simplified-prim": "prim",
  wilson: "wilson",
  eller: "eller",
}

function parseResponse<T extends { ok: boolean; error?: string }>(text: string): T {
  const result = JSON.parse(text) as T
  if (!result.ok) throw new Error(result.error || "C++ 算法引擎返回错误")
  return result
}

function decodeMaze(result: MazeResponse): MazeData {
  return {
    width: result.width,
    height: result.height,
    walls: result.rows
      .join("")
      .split("")
      .map((cell) => cell === "#"),
    start: result.start,
    end: result.end,
    seed: result.seed,
  }
}

function wallString(maze: MazeData) {
  return maze.walls.map((wall) => (wall ? "1" : "0")).join("")
}

export function createMaze(
  width: number,
  height: number,
  seed: number,
  generator: GeneratorAlgorithm = "recursive-backtracker",
) {
  const result = parseResponse<MazeResponse>(
    getMazeEngine().generate(width, height, seed, ENGINE_GENERATORS[generator]),
  )
  return decodeMaze(result)
}

export function createControlledMaze(
  width: number,
  height: number,
  seed: number,
  targetDifficulty: number,
  candidateCount: number,
): ControlledMazeResult {
  const result = parseResponse<ControlledMazeResponse>(
    getMazeEngine().generateControlled(
      width,
      height,
      seed,
      targetDifficulty,
      candidateCount,
    ),
  )
  return {
    maze: decodeMaze(result),
    difficulty: {
      target: result.targetDifficulty,
      actual: result.difficulty,
      error: result.difficultyError,
      candidates: result.difficultyCandidates,
      endpointDistance: result.endpointDistance,
      pathSteps: result.pathSteps,
      decisions: result.decisions,
      tortuosity: result.tortuosity,
    },
  }
}

export function solveMaze(
  maze: MazeData,
  algorithm: MazeAlgorithm,
): SearchResult {
  const resolvedAlgorithm = normalizeSearchAlgorithm(algorithm)
  const result = parseResponse<SolveResponse>(
    getMazeEngine().solve(
      maze.width,
      maze.height,
      wallString(maze),
      maze.start,
      maze.end,
      resolvedAlgorithm,
    ),
  )
  return {
    algorithm: resolvedAlgorithm,
    path: result.path,
    events: result.events,
    directions: result.directions,
    found: result.found,
    visitedCount: result.visited,
    peakFrontier: result.peak,
    elapsedMs: result.elapsedUs / 1000,
  }
}

export function exploreMaze(
  maze: MazeData,
  algorithm: ExplorationAlgorithm,
): ExplorationResult {
  const result = parseResponse<ExploreResponse>(
    getMazeEngine().explore(
      maze.width,
      maze.height,
      wallString(maze),
      maze.start,
      maze.end,
      algorithm,
    ),
  )
  return {
    algorithm,
    path: result.path,
    directions: result.directions,
    found: result.found,
    moves: result.moves,
    revisits: result.revisits,
    observed: result.observed,
    replans: result.replans,
    pruned: result.pruned,
    shortest: result.shortest,
  }
}

export function updateMazeCell(
  maze: MazeData,
  cell: number,
  tool: EditTool,
): MazeData {
  if (cell === maze.start || cell === maze.end) return maze

  if (tool === "start") {
    return isRoomCell(maze, cell) && !maze.walls[cell]
      ? { ...maze, start: cell }
      : maze
  }
  if (tool === "end") {
    return isRoomCell(maze, cell) && !maze.walls[cell]
      ? { ...maze, end: cell }
      : maze
  }
  if (!isEditableWallCell(maze, cell)) return maze
  const walls = [...maze.walls]
  walls[cell] = !walls[cell]
  return { ...maze, walls }
}

export function validateMaze(maze: MazeData) {
  const result = JSON.parse(
    getMazeEngine().validate(
      maze.width,
      maze.height,
      wallString(maze),
      maze.start,
      maze.end,
    ),
  ) as { ok: boolean; error?: string }
  return result.ok ? "" : result.error || "迷宫不满足格表示法约束"
}

export function applyDirections(
  maze: MazeData,
  start: number,
  directions: string,
) {
  const result = parseResponse<{
    ok: boolean
    error?: string
    position: number
    cells: number[]
  }>(
    getMazeEngine().applyPath(
      maze.width,
      maze.height,
      wallString(maze),
      start,
      maze.end,
      directions,
    ),
  )
  return { position: result.position, cells: result.cells }
}

export function computeVisibleCells(maze: MazeData, position: number) {
  const result = parseResponse<{
    ok: boolean
    error?: string
    cells: number[]
  }>(
    getMazeEngine().visible(
      maze.width,
      maze.height,
      wallString(maze),
      maze.start,
      maze.end,
      position,
    ),
  )
  return new Set(result.cells)
}

export function mazeToAscii(maze: MazeData, path: string) {
  const result = parseResponse<{ ok: boolean; error?: string; ascii: string }>(
    getMazeEngine().toAscii(
      maze.width,
      maze.height,
      wallString(maze),
      maze.start,
      maze.end,
      path,
    ),
  )
  return result.ascii
}

export function parseMazeAscii(text: string): ParsedMaze {
  const result = parseResponse<MazeResponse>(
    getMazeEngine().parseAscii(text),
  )
  return {
    maze: decodeMaze(result),
    path: result.path ?? "",
  }
}
