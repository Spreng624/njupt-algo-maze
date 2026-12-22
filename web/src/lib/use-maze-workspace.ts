import { useEffect, useMemo, useState } from "react"

import {
  applyDirections,
  computeVisibleCells,
  createControlledMaze,
  createMaze,
  exploreMaze,
  isRoomCell,
  normalizeGridDimension,
  normalizeSearchAlgorithm,
  SEARCH_EVENT_BACKTRACK,
  SEARCH_EVENT_ENQUEUE,
  SEARCH_EVENT_VISIT,
  solveMaze,
  updateMazeCell,
  type EditTool,
  type DifficultyInfo,
  type ExplorationAlgorithm,
  type ExplorationResult,
  type GeneratorAlgorithm,
  type MazeData,
  type MazeAlgorithm,
  type SearchEvent,
  type SearchResult,
  type ViewMode,
} from "@/lib/maze"
import { loadMazeEngine } from "@/lib/maze-engine"

const EMPTY_MAZE: MazeData = {
  width: 31,
  height: 23,
  walls: Array.from({ length: 31 * 23 }, () => true),
  start: -1,
  end: -1,
  seed: 20261207,
}

export const speedOptions = {
  "0.5": 90,
  "1": 45,
  "2": 22,
  "4": 10,
}

function buildSearchAnimation(events: SearchEvent[], revealed: number) {
  const visited = new Set<number>()
  const frontier = new Set<number>()
  const backtracked = new Set<number>()
  let current: number | null = null
  let visitedCount = 0
  let frontierCount = 0

  for (const event of events.slice(0, revealed)) {
    current = event.cell
    visitedCount = event.visited
    if (event.kind === SEARCH_EVENT_ENQUEUE) {
      frontier.add(event.cell)
      if (event.edge >= 0) frontier.add(event.edge)
    } else if (event.kind === SEARCH_EVENT_VISIT) {
      frontier.delete(event.cell)
      backtracked.delete(event.cell)
      visited.add(event.cell)
      if (event.edge >= 0) {
        frontier.delete(event.edge)
        backtracked.delete(event.edge)
        visited.add(event.edge)
      }
    } else if (event.kind === SEARCH_EVENT_BACKTRACK) {
      frontier.delete(event.cell)
      backtracked.add(event.cell)
      if (event.edge >= 0) {
        frontier.delete(event.edge)
        backtracked.add(event.edge)
      }
    }
    frontierCount = event.frontier
  }

  return {
    visited,
    frontier,
    backtracked,
    current,
    visitedCount,
    frontierCount,
  }
}

function expandRoomPath(rooms: number[], width: number) {
  const cells: number[] = []
  for (const room of rooms) {
    if (cells.length > 0) {
      const previous = cells[cells.length - 1]
      const difference = Math.abs(room - previous)
      if (difference === 2 || difference === width * 2) {
        cells.push((previous + room) / 2)
      }
    }
    cells.push(room)
  }
  return cells
}

export function useMazeWorkspace() {
  const [maze, setMaze] = useState(EMPTY_MAZE)
  const [engineReady, setEngineReady] = useState(false)
  const [engineError, setEngineError] = useState("")
  const [tool, setTool] = useState<EditTool | null>(null)
  const [isMapEditable, setIsMapEditable] = useState(true)
  const [algorithm, setAlgorithm] = useState<MazeAlgorithm>("bfs")
  const [generator, setGenerator] =
    useState<GeneratorAlgorithm>("wilson")
  const [generationMode, setGenerationMode] = useState<
    "standard" | "controlled"
  >("standard")
  const [difficultyTarget, setDifficultyTargetState] = useState(50)
  const [difficultyInfo, setDifficultyInfo] =
    useState<DifficultyInfo | null>(null)
  const [width, setWidth] = useState("31")
  const [height, setHeight] = useState("23")
  const [seed, setSeed] = useState("")
  const [result, setResult] = useState<SearchResult | null>(null)
  const [searchEventIndex, setSearchEventIndex] = useState(0)
  const [searchPlaying, setSearchPlaying] = useState(false)
  const [speed, setSpeed] = useState<keyof typeof speedOptions>("1")

  useEffect(() => {
    const normalized = normalizeSearchAlgorithm(algorithm)
    if (normalized !== algorithm) setAlgorithm(normalized)
  }, [algorithm])
  const [manualMode, setManualMode] = useState(false)
  const [player, setPlayer] = useState(maze.start)
  const [path, setPath] = useState("")
  const [viewModeState, setViewModeState] = useState<ViewMode>("full")
  const [explorationAlgorithm, setExplorationAlgorithmState] =
    useState<ExplorationAlgorithm>("right-hand")
  const [explorationResult, setExplorationResult] =
    useState<ExplorationResult | null>(null)
  const [explorationStep, setExplorationStep] = useState(0)
  const [explorationPlaying, setExplorationPlaying] = useState(false)
  const [explorationError, setExplorationError] = useState("")
  const [solutionPreview, setSolutionPreview] = useState<SearchResult | null>(
    null,
  )
  const [solutionDetailsError, setSolutionDetailsError] = useState("")

  const manualView = useMemo(() => {
    if (!engineReady || maze.start < 0) {
      return { cells: [], position: maze.start }
    }
    return applyDirections(maze, maze.start, path)
  }, [engineReady, maze, path])
  const explorationCells = useMemo(
    () =>
      explorationResult
        ? expandRoomPath(
            explorationResult.path.slice(0, explorationStep + 1),
            maze.width,
          )
        : [],
    [explorationResult, explorationStep, maze.width],
  )
  const searchAnimation = useMemo(
    () => buildSearchAnimation(result?.events ?? [], searchEventIndex),
    [result, searchEventIndex],
  )
  const searchEventCount = result?.events.length ?? 0
  const searchCompleted =
    result !== null && searchEventCount > 0 && searchEventIndex >= searchEventCount
  const firstPersonView = useMemo(() => {
    if (viewModeState !== "first-person") {
      return {
        visibleCells: null,
        exploredCells: null,
        position: manualView.position,
      }
    }

    const cells = explorationResult ? explorationCells : manualView.cells
    const position =
      explorationResult && cells.length > 0
        ? cells[cells.length - 1]
        : manualView.position
    const exploredCells = new Set<number>()
    for (const visited of cells) {
      for (const cell of computeVisibleCells(maze, visited)) {
        exploredCells.add(cell)
      }
    }

    return {
      visibleCells: computeVisibleCells(maze, position),
      exploredCells,
      position,
    }
  }, [explorationCells, explorationResult, manualView, maze, viewModeState])

  useEffect(() => {
    let cancelled = false
    loadMazeEngine()
      .then(() => {
        if (cancelled) return
        const initial = createMaze(31, 23, 20261207, "wilson")
        setMaze(initial)
        setPlayer(initial.start)
        setEngineReady(true)
      })
      .catch((error) => {
        if (!cancelled) {
          setEngineError(
            error instanceof Error ? error.message : "C++ 算法引擎加载失败",
          )
        }
      })
    return () => {
      cancelled = true
    }
  }, [])

  useEffect(() => {
    if (
      !explorationPlaying ||
      !explorationResult ||
      explorationStep >= explorationResult.path.length - 1
    ) {
      return
    }

    const timer = window.setTimeout(() => {
      const nextStep = explorationStep + 1
      setExplorationStep(nextStep)
      if (nextStep >= explorationResult.path.length - 1)
        setExplorationPlaying(false)
    }, speedOptions[speed])

    return () => window.clearTimeout(timer)
  }, [explorationPlaying, explorationResult, explorationStep, speed])

  useEffect(() => {
    if (!searchPlaying || !result || searchEventCount === 0) return
    if (searchEventIndex >= searchEventCount) {
      setSearchPlaying(false)
      return
    }

    const eventsPerTick = Math.max(1, Math.ceil(searchEventCount / 120))
    const timer = window.setTimeout(() => {
      setSearchEventIndex((current) =>
        Math.min(current + eventsPerTick, searchEventCount),
      )
    }, speedOptions[speed])

    return () => window.clearTimeout(timer)
  }, [
    result,
    searchEventCount,
    searchEventIndex,
    searchPlaying,
    speed,
  ])

  useEffect(() => {
    if (!manualMode) return

    const handleKeyDown = (event: KeyboardEvent) => {
      const target = event.target as HTMLElement | null
      if (
        target?.closest("input, textarea, select, [contenteditable='true']")
      ) {
        return
      }

      const keys: Record<string, string> = {
        w: "w",
        a: "a",
        s: "s",
        d: "d",
        arrowup: "w",
        arrowleft: "a",
        arrowdown: "s",
        arrowright: "d",
      }
      const direction = keys[event.key.toLowerCase()]
      if (!direction) return
      event.preventDefault()

      const row = Math.floor(player / maze.width)
      const col = player % maze.width
      const rowDelta =
        direction === "w" ? -1 : direction === "s" ? 1 : 0
      const colDelta =
        direction === "a" ? -1 : direction === "d" ? 1 : 0
      const edgeRow = row + rowDelta
      const edgeCol = col + colDelta
      const nextRow = row + rowDelta * 2
      const nextCol = col + colDelta * 2

      if (
        nextRow < 0 ||
        nextRow >= maze.height ||
        nextCol < 0 ||
        nextCol >= maze.width
      ) {
        return
      }

      const next = nextRow * maze.width + nextCol
      const edge = edgeRow * maze.width + edgeCol
      if (!isRoomCell(maze, next) || maze.walls[edge] || maze.walls[next])
        return

      setPlayer(next)
      setPath((current) => current + direction)
      if (next === maze.end) setManualMode(false)
    }

    window.addEventListener("keydown", handleKeyDown)
    return () => window.removeEventListener("keydown", handleKeyDown)
  }, [manualMode, maze, player])

  const resetExploration = () => {
    setExplorationResult(null)
    setExplorationStep(0)
    setExplorationPlaying(false)
    setExplorationError("")
  }

  const resetSearch = () => {
    setResult(null)
    setSearchEventIndex(0)
    setSearchPlaying(false)
    setSolutionPreview(null)
    setSolutionDetailsError("")
    resetExploration()
  }

  const resetRuntime = () => {
    resetSearch()
    setPlayer(maze.start)
    setPath("")
    setManualMode(false)
  }

  const toggleSearchPlayback = () => {
    if (!result || searchEventCount === 0) return
    if (searchPlaying) {
      setSearchPlaying(false)
      return
    }
    if (searchCompleted) setSearchEventIndex(0)
    setSearchPlaying(true)
  }

  const stepSearchOnce = () => {
    if (!result || searchEventCount === 0) return
    setSearchPlaying(false)
    setSearchEventIndex((current) =>
      Math.min(current + 1, searchEventCount),
    )
  }

  const stepSearchBackOnce = () => {
    if (!result || searchEventCount === 0) return
    setSearchPlaying(false)
    setSearchEventIndex((current) => Math.max(0, current - 1))
  }

  const resetSearchPlayback = () => {
    setSearchPlaying(false)
    setSearchEventIndex(0)
  }

  const clearSolutionDetails = () => {
    setSolutionPreview(null)
    setSolutionDetailsError("")
  }

  const selectTool = (nextTool: EditTool | null) => {
    if (!isMapEditable) return
    setTool(nextTool)
  }

  const setMapEditable = (editable: boolean) => {
    setIsMapEditable(editable)
    if (!editable) setTool(null)
  }

  const editCell = (cell: number) => {
    if (!isMapEditable || !tool) return
    const nextMaze = updateMazeCell(maze, cell, tool)
    setMaze(nextMaze)
    setPlayer(nextMaze.start)
    setPath("")
    setManualMode(false)
    setDifficultyInfo(null)
    resetSearch()
  }

  const generate = () => {
    if (!isMapEditable) return
    const parsedWidth = normalizeGridDimension(Number.parseInt(width, 10))
    const parsedHeight = normalizeGridDimension(Number.parseInt(height, 10))
    const parsedSeed = Number.parseInt(seed, 10)
    setWidth(String(parsedWidth))
    setHeight(String(parsedHeight))
    const effectiveSeed = Number.isFinite(parsedSeed)
      ? parsedSeed
      : Date.now()
    const controlled =
      generationMode === "controlled"
        ? createControlledMaze(
            parsedWidth,
            parsedHeight,
            effectiveSeed,
            difficultyTarget,
            24,
          )
        : null
    const nextMaze =
      controlled?.maze ??
      createMaze(parsedWidth, parsedHeight, effectiveSeed, generator)
    setMaze(nextMaze)
    setDifficultyInfo(controlled?.difficulty ?? null)
    setPlayer(nextMaze.start)
    setPath("")
    setManualMode(false)
    resetSearch()
  }

  const setDifficultyTarget = (value: number) => {
    setDifficultyTargetState(Math.max(0, Math.min(100, value)))
  }

  const toggleSolutionDetails = () => {
    if (solutionPreview) {
      clearSolutionDetails()
      return
    }
    if (!isMapEditable) return

    try {
      const nextResult = result?.found ? result : solveMaze(maze, algorithm)
      if (!nextResult.found) {
        setSolutionDetailsError("当前迷宫未找到解路径")
        return
      }
      setSolutionPreview(nextResult)
      setSolutionDetailsError("")
      setTool(null)
    } catch (error) {
      setSolutionDetailsError(
        error instanceof Error ? error.message : "解路径生成失败",
      )
    }
  }

  const changeExplorationAlgorithm = (value: string) => {
    setExplorationAlgorithmState(value as ExplorationAlgorithm)
    resetSearch()
    setPlayer(maze.start)
    setPath("")
    setManualMode(true)
  }

  const beginExploration = (autoPlay: boolean, initialStep = 0) => {
    if (viewModeState !== "first-person") return
    try {
      const next = exploreMaze(maze, explorationAlgorithm)
      resetSearch()
      setExplorationResult(next)
      setExplorationStep(initialStep)
      setExplorationPlaying(autoPlay && next.path.length - 1 > initialStep)
      setPath(next.directions)
      setPlayer(maze.start)
      setManualMode(false)
    } catch (error) {
      resetSearch()
      setExplorationError(
        error instanceof Error ? error.message : "自动探索失败",
      )
    }
  }

  const runExploration = () => beginExploration(true)

  const toggleExplorationPlayback = () => {
    if (!explorationResult) {
      beginExploration(true)
      return
    }
    if (explorationPlaying) {
      setExplorationPlaying(false)
      return
    }
    if (explorationStep >= explorationResult.path.length - 1)
      setExplorationStep(0)
    setExplorationPlaying(true)
  }

  const stepExplorationOnce = () => {
    if (!explorationResult) {
      beginExploration(false, 1)
      return
    }
    setExplorationPlaying(false)
    setExplorationStep((current) =>
      Math.min(current + 1, explorationResult.path.length - 1),
    )
  }

  const stepExplorationBackOnce = () => {
    if (!explorationResult) return
    setExplorationPlaying(false)
    setExplorationStep((current) => Math.max(0, current - 1))
  }

  const resetExplorationPlayback = () => {
    setExplorationPlaying(false)
    setExplorationStep(0)
  }

  const run = () => {
    if (viewModeState !== "full") return
    setSolutionPreview(null)
    setSolutionDetailsError("")
    const nextResult = solveMaze(maze, algorithm)
    setResult(nextResult)
    setSearchEventIndex(0)
    setSearchPlaying(nextResult.events.length > 0)
    setPath(nextResult.directions)
    setPlayer(maze.start)
    setManualMode(false)
  }

  const changeAlgorithm = (value: string) => {
    setAlgorithm(normalizeSearchAlgorithm(value))
    setPath("")
    setPlayer(maze.start)
    setManualMode(false)
    resetSearch()
  }

  const startManual = () => {
    resetSearch()
    setPlayer(maze.start)
    setPath("")
    setManualMode(true)
  }

  const setViewMode = (value: string) => {
    const nextMode = value as ViewMode
    resetSearch()
    setPlayer(maze.start)
    setPath("")
    setManualMode(nextMode === "first-person")
    setViewModeState(nextMode)
  }

  const loadMaze = (nextMaze: MazeData, importedPath: string) => {
    if (!isMapEditable) return
    setMaze(nextMaze)
    setPlayer(nextMaze.start)
    setPath(importedPath)
    setManualMode(false)
    setDifficultyInfo(null)
    resetSearch()
  }

  return {
    maze,
    engineReady,
    engineError,
    tool,
    selectTool,
    isMapEditable,
    setMapEditable,
    algorithm,
    setAlgorithm: changeAlgorithm,
    generator,
    setGenerator,
    generationMode,
    setGenerationMode,
    difficultyTarget,
    setDifficultyTarget,
    difficultyInfo,
    width,
    setWidth,
    height,
    setHeight,
    seed,
    setSeed,
    result,
    searchEventIndex,
    searchEventCount,
    searchPlaying,
    searchCompleted,
    searchAnimation,
    searchProgress:
      searchEventCount > 0
        ? Math.min(100, (searchEventIndex / searchEventCount) * 100)
        : 0,
    toggleSearchPlayback,
    stepSearchBackOnce,
    stepSearchOnce,
    resetSearchPlayback,
    speed,
    setSpeed,
    manualMode,
    setManualMode,
    player,
    path,
    manualView,
    viewMode: viewModeState,
    setViewMode,
    explorationAlgorithm,
    setExplorationAlgorithm: changeExplorationAlgorithm,
    explorationResult,
    explorationCells,
    explorationStep,
    explorationPlaying,
    explorationCompleted:
      explorationResult !== null &&
      explorationStep >= explorationResult.path.length - 1,
    explorationError,
    explorationProgress:
      explorationResult && explorationResult.path.length > 1
        ? Math.min(
            100,
            (explorationStep / (explorationResult.path.length - 1)) * 100,
          )
        : 0,
    runExploration,
    toggleExplorationPlayback,
    stepExplorationBackOnce,
    stepExplorationOnce,
    resetExplorationPlayback,
    ...firstPersonView,
    startManual,
    loadMaze,
    solutionPreview,
    showSolutionDetails: solutionPreview !== null,
    solutionDetailsError,
    clearSolutionDetails,
    toggleSolutionDetails,
    generate,
    run,
    resetSearch,
    resetRuntime,
    editCell,
  }
}

export type MazeWorkspace = ReturnType<typeof useMazeWorkspace>
