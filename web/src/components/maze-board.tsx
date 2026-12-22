import type { PointerEvent } from "react"

import { cn } from "@/lib/utils"
import {
  isEditableCellForTool,
  isEditableWallCell,
  isRoomCell,
  type EditTool,
  type MazeData,
} from "@/lib/maze"

interface MazeBoardProps {
  maze: MazeData
  tool: EditTool | null
  player: number
  showPlayer?: boolean
  visibleCells?: Set<number> | null
  exploredCells?: Set<number> | null
  searchVisited?: Set<number> | null
  searchFrontier?: Set<number> | null
  searchBacktracked?: Set<number> | null
  searchCurrent?: number | null
  path: number[]
  decisionPoints?: number[]
  showPath: boolean
  onEdit: (cell: number) => void
  className?: string
}

const CELL_SIZE = 16

export function MazeBoard({
  maze,
  tool,
  player,
  showPlayer = true,
  visibleCells = null,
  exploredCells = null,
  searchVisited = null,
  searchFrontier = null,
  searchBacktracked = null,
  searchCurrent = null,
  path,
  decisionPoints = [],
  showPath,
  onEdit,
  className,
}: MazeBoardProps) {
  const width = maze.width * CELL_SIZE
  const height = maze.height * CELL_SIZE
  const expandedPath: number[] = []
  for (const cell of path) {
    if (expandedPath.length > 0) {
      const previous = expandedPath[expandedPath.length - 1]
      const difference = Math.abs(cell - previous)
      if (difference === 2 || difference === maze.width * 2) {
        expandedPath.push((previous + cell) / 2)
      }
    }
    expandedPath.push(cell)
  }
  const pathCells = new Set(expandedPath)
  const pathPoints = expandedPath
    .map((cell) => {
      const row = Math.floor(cell / maze.width)
      const col = cell % maze.width
      return `${col * CELL_SIZE + CELL_SIZE / 2},${row * CELL_SIZE + CELL_SIZE / 2}`
    })
    .join(" ")

  const handlePointerDown = (event: PointerEvent, cell: number) => {
    event.preventDefault()
    onEdit(cell)
  }

  const handlePointerEnter = (event: PointerEvent, cell: number) => {
    if (event.buttons !== 1) return
    if (tool !== "wall") return
    onEdit(cell)
  }

  return (
    <svg
      viewBox={`0 0 ${width} ${height}`}
      role="img"
      aria-label={`${maze.width} 乘 ${maze.height} 迷宫画板`}
      className={cn(
        "h-full w-full touch-none select-none overflow-hidden rounded-sm bg-[#fbfbfb]",
        className,
      )}
    >
      <g shapeRendering="crispEdges">
        {maze.walls.map((isWall, cell) => {
          const row = Math.floor(cell / maze.width)
          const col = cell % maze.width
          const editable = isEditableCellForTool(maze, cell, tool)
          const fadeEditableWall =
            tool === "wall" && isWall && isEditableWallCell(maze, cell)
          const isVisible = visibleCells === null || visibleCells.has(cell)
          const isExplored = exploredCells === null || exploredCells.has(cell)
          const isSearchBacktracked =
            searchBacktracked !== null && searchBacktracked.has(cell)
          const isSearchVisited =
            searchVisited !== null && searchVisited.has(cell)
          const isSearchFrontier =
            searchFrontier !== null && searchFrontier.has(cell)
          const isPathCell = showPath && pathCells.has(cell)
          const pathFill = isRoomCell(maze, cell) ? "#ffedd5" : "#fdba74"

          return (
            <rect
              key={cell}
              x={col * CELL_SIZE}
              y={row * CELL_SIZE}
              width={CELL_SIZE}
              height={CELL_SIZE}
              fill={
                !isExplored
                  ? "#d4d4d8"
                  : isWall
                    ? isVisible
                      ? "#000000"
                      : "#52525b"
                    : isPathCell
                      ? pathFill
                      : isSearchBacktracked
                        ? "#fecaca"
                        : isSearchVisited
                          ? "#bfdbfe"
                          : isSearchFrontier
                            ? "#fde68a"
                            : isVisible
                              ? "#fbfbfb"
                              : "#e4e4e7"
              }
              stroke={
                !isExplored
                  ? "#d4d4d8"
                  : isWall
                    ? isVisible
                      ? "#27272a"
                      : "#52525b"
                    : "#e9e9eb"
              }
              strokeWidth={isWall ? 0.35 : 0.25}
              opacity={fadeEditableWall ? 0.70 : 1}
              className={editable ? "cursor-crosshair" : undefined}
              pointerEvents={tool && !editable ? "none" : undefined}
              onPointerDown={
                editable
                  ? (event) => handlePointerDown(event, cell)
                  : undefined
              }
              onPointerEnter={
                editable
                  ? (event) => handlePointerEnter(event, cell)
                  : undefined
              }
            />
          )
        })}
      </g>

      {showPath && path.length > 1 ? (
        <>
          <polyline
            points={pathPoints}
            fill="none"
            stroke="#ffffff"
            strokeWidth={CELL_SIZE * 0.48}
            strokeLinecap="round"
            strokeLinejoin="round"
          />
          <polyline
            points={pathPoints}
            fill="none"
            stroke="#f97316"
            strokeWidth={CELL_SIZE * 0.25}
            strokeLinecap="round"
            strokeLinejoin="round"
          />
        </>
      ) : null}

      {decisionPoints.map((cell) => {
        const row = Math.floor(cell / maze.width)
        const col = cell % maze.width
        return (
          <g key={cell} pointerEvents="none">
            <circle
              cx={col * CELL_SIZE + CELL_SIZE / 2}
              cy={row * CELL_SIZE + CELL_SIZE / 2}
              r={CELL_SIZE * 0.38}
              fill="#fff7ed"
              stroke="#c2410c"
              strokeWidth={1.8}
            />
            <circle
              cx={col * CELL_SIZE + CELL_SIZE / 2}
              cy={row * CELL_SIZE + CELL_SIZE / 2}
              r={CELL_SIZE * 0.15}
              fill="#c2410c"
            />
          </g>
        )
      })}

      {searchCurrent !== null ? (
        <circle
          pointerEvents="none"
          cx={(searchCurrent % maze.width) * CELL_SIZE + CELL_SIZE / 2}
          cy={
            Math.floor(searchCurrent / maze.width) * CELL_SIZE + CELL_SIZE / 2
          }
          r={CELL_SIZE * 0.24}
          fill="#1d4ed8"
          stroke="#ffffff"
          strokeWidth={1.6}
        />
      ) : null}

      <g pointerEvents="none">
        <circle
          cx={(maze.start % maze.width) * CELL_SIZE + CELL_SIZE / 2}
          cy={Math.floor(maze.start / maze.width) * CELL_SIZE + CELL_SIZE / 2}
          r={CELL_SIZE * 0.34}
          fill="#16a34a"
          stroke="#ffffff"
          strokeWidth={1.8}
        />
        {showPlayer ? (
          <circle
            cx={(player % maze.width) * CELL_SIZE + CELL_SIZE / 2}
            cy={Math.floor(player / maze.width) * CELL_SIZE + CELL_SIZE / 2}
            r={CELL_SIZE * 0.2}
            fill="#2563eb"
            stroke="#ffffff"
            strokeWidth={1.5}
          />
        ) : null}
        {exploredCells === null || exploredCells.has(maze.end) ? (
          <circle
            cx={(maze.end % maze.width) * CELL_SIZE + CELL_SIZE / 2}
            cy={Math.floor(maze.end / maze.width) * CELL_SIZE + CELL_SIZE / 2}
            r={CELL_SIZE * 0.34}
            fill="#dc2626"
            stroke="#ffffff"
            strokeWidth={1.8}
          />
        ) : null}
      </g>
    </svg>
  )
}
