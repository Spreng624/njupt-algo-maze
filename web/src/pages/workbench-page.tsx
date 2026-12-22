import { useMemo, useRef, useState, type ChangeEvent } from "react"
import {
  Blocks,
  CircleDot,
  Download,
  Flag,
  Pause,
  Play,
  RotateCcw,
  Route,
  Shuffle,
  StepBack,
  StepForward,
  Upload,
} from "lucide-react"

import { MazeBoard } from "@/components/maze-board"
import { Button } from "@/components/ui/button"
import { Input } from "@/components/ui/input"
import { Label } from "@/components/ui/label"
import { Progress } from "@/components/ui/progress"
import { Slider } from "@/components/ui/slider"
import {
  Select,
  SelectContent,
  SelectItem,
  SelectTrigger,
  SelectValue,
} from "@/components/ui/select"
import {
  Tabs,
  TabsContent,
  TabsList,
  TabsTrigger,
} from "@/components/ui/tabs"
import {
  ToggleGroup,
  ToggleGroupItem,
} from "@/components/ui/toggle-group"
import {
  getPathDecisionPoints,
  mazeToAscii,
  normalizeGridDimension,
  parseMazeAscii,
  validateMaze,
  type EditTool,
} from "@/lib/maze"
import {
  speedOptions,
  type MazeWorkspace,
} from "@/lib/use-maze-workspace"

const tools = [
  { value: "wall", label: "墙壁", icon: Blocks },
  { value: "start", label: "起点", icon: CircleDot },
  { value: "end", label: "终点", icon: Flag },
] as const

const searchAlgorithmNames = {
  dfs: "DFS",
  bfs: "BFS",
  astar: "A*",
  "pruned-dfs": "剪枝DFS",
} as const

const explorationAlgorithmNames = {
  "right-hand": "右手法则",
  "pruned-dfs": "右手法则（剪枝）",
  "limited-astar": "A*",
  "value-guided": "加权A*",
  "reverse-dp": "加权Dijkstra",
} as const

export function WorkbenchPage({ workspace }: { workspace: MazeWorkspace }) {
  const [activeTab, setActiveTab] = useState<"edit" | "solve">("edit")
  const [validationError, setValidationError] = useState("")
  const {
    maze,
    tool,
    result,
    searchEventCount,
    searchCompleted,
    searchAnimation,
    path,
    manualView,
    visibleCells,
    exploredCells,
    position: viewPosition,
    explorationResult,
    explorationCells,
    loadMaze,
    editCell,
    isMapEditable,
    showSolutionDetails,
    solutionPreview,
    solutionDetailsError,
    toggleSolutionDetails,
  } = workspace
  const decisionPoints = useMemo(
    () =>
      solutionPreview?.found
        ? getPathDecisionPoints(maze, solutionPreview.path)
        : [],
    [maze, solutionPreview],
  )
  const detailedSolution = Boolean(solutionPreview?.found)
  const searchPlaybackActive =
    result !== null && searchEventCount > 0 && !searchCompleted

  const changeTab = (value: string) => {
    workspace.clearSolutionDetails()
    workspace.resetRuntime()
    if (value === "solve") {
      const error = validateMaze(maze)
      if (error) {
        setValidationError(error)
        return
      }
      workspace.setMapEditable(false)
      workspace.setManualMode(false)
      setActiveTab("solve")
    } else {
      if (workspace.viewMode !== "full") workspace.setViewMode("full")
      workspace.setMapEditable(true)
      setActiveTab("edit")
    }
    setValidationError("")
  }

  return (
    <div className="flex h-full min-h-0 flex-row">
      <section className="flex min-h-0 min-w-0 flex-1 flex-col">
        <div className="flex min-h-0 flex-1 items-center justify-center overflow-auto bg-zinc-50 p-5 lg:p-6">
          <div className="w-full max-w-[860px] border-2 border-zinc-800 bg-white">
            <MazeBoard
              maze={maze}
              tool={isMapEditable ? tool : null}
              player={result ? maze.start : viewPosition}
              showPlayer={!detailedSolution && !searchPlaybackActive}
              visibleCells={detailedSolution ? null : visibleCells}
              exploredCells={detailedSolution ? null : exploredCells}
              searchVisited={
                detailedSolution ? null : searchAnimation.visited
              }
              searchFrontier={
                detailedSolution ? null : searchAnimation.frontier
              }
              searchBacktracked={
                detailedSolution ? null : searchAnimation.backtracked
              }
              searchCurrent={
                detailedSolution ? null : searchAnimation.current
              }
              path={
                solutionPreview
                  ? solutionPreview.path
                  : result
                    ? searchCompleted
                      ? result.path
                      : []
                    : explorationResult
                      ? explorationCells
                      : manualView.cells
              }
              decisionPoints={decisionPoints}
              showPath={
                detailedSolution ||
                (result
                  ? result.found && searchCompleted
                  : path.length > 1)
              }
              onEdit={isMapEditable ? editCell : () => undefined}
            />
          </div>
        </div>

      </section>

      <aside className="workbench-sidebar w-80 shrink-0 overflow-hidden border-l bg-white">
        <Tabs
          value={activeTab}
          onValueChange={changeTab}
          className="flex h-full flex-col gap-0"
        >
          <div className="border-b p-3">
            <TabsList className="grid w-full grid-cols-2">
              <TabsTrigger value="edit" className="text-sm">
                编辑
              </TabsTrigger>
              <TabsTrigger value="solve" className="text-sm">
                求解
              </TabsTrigger>
            </TabsList>
            {validationError ? (
              <p role="alert" className="mt-2 text-sm text-red-600">
                {validationError}
              </p>
            ) : null}
          </div>

          <TabsContent
            value="edit"
            className="mt-0 min-h-0 flex-1 overflow-y-auto"
          >
            <section className="border-b p-3">
              <h2 className="mb-2 text-sm font-semibold">编辑</h2>
              <EditControls tool={tool} setTool={workspace.selectTool} />
              <MapDataControls
                ascii={mazeToAscii(maze, path)}
                loadMaze={loadMaze}
                detailsActive={showSolutionDetails}
                detailsError={solutionDetailsError}
                toggleSolutionDetails={toggleSolutionDetails}
              />
            </section>

            <section className="border-b p-3">
              <h2 className="mb-2 text-sm font-semibold">生成</h2>
              <GenerateControls workspace={workspace} />
            </section>

          </TabsContent>

          <TabsContent
            value="solve"
            className="mt-0 min-h-0 flex-1 overflow-y-auto p-3"
          >
            <SolveControls workspace={workspace} />
          </TabsContent>
        </Tabs>
      </aside>
    </div>
  )
}

function EditControls({
  tool,
  setTool,
}: {
  tool: EditTool | null
  setTool: (tool: EditTool | null) => void
}) {
  return (
    <ToggleGroup
      type="single"
      value={tool ?? ""}
      onValueChange={(value) => {
        setTool(value ? (value as EditTool) : null)
      }}
      className="grid w-full grid-cols-3"
      spacing={2}
    >
      {tools.map(({ value, label, icon: Icon }) => (
        <ToggleGroupItem
          key={value}
          value={value}
          variant="outline"
          className="h-10 gap-2 text-sm"
        >
          <Icon className="size-4" />
          {label}
        </ToggleGroupItem>
      ))}
    </ToggleGroup>
  )
}

function GenerateControls({ workspace }: { workspace: MazeWorkspace }) {
  const {
    generator,
    setGenerator,
    generationMode,
    setGenerationMode,
    difficultyTarget,
    setDifficultyTarget,
    width,
    setWidth,
    height,
    setHeight,
    seed,
    setSeed,
    generate,
  } = workspace

  return (
    <div className="space-y-3">
      <div className="grid grid-cols-[64px_1fr] items-center gap-2">
        <Label className="text-sm">生成模式</Label>
        <ToggleGroup
          type="single"
          value={generationMode}
          onValueChange={(value) => {
            if (value) {
              setGenerationMode(value as "standard" | "controlled")
            }
          }}
          className="grid w-full grid-cols-2"
          spacing={2}
        >
          <ToggleGroupItem value="standard" variant="outline">
            标准生成
          </ToggleGroupItem>
          <ToggleGroupItem value="controlled" variant="outline">
            难度控制
          </ToggleGroupItem>
        </ToggleGroup>
      </div>

      {generationMode === "standard" ? (
        <div className="grid grid-cols-[64px_1fr] items-center gap-2">
          <Label className="text-sm">生成算法</Label>
          <Select
            value={generator}
            onValueChange={(value) =>
              setGenerator(value as MazeWorkspace["generator"])
            }
          >
            <SelectTrigger className="w-full" aria-label="生成算法">
              <SelectValue />
            </SelectTrigger>
            <SelectContent>
              <SelectItem value="recursive-backtracker">
                Recursive Backtracker
              </SelectItem>
              <SelectItem value="binary-tree">Binary Tree</SelectItem>
              <SelectItem value="sidewinder">Sidewinder</SelectItem>
              <SelectItem value="simplified-prim">Simplified Prim</SelectItem>
              <SelectItem value="wilson">Wilson</SelectItem>
              <SelectItem value="eller">Eller</SelectItem>
            </SelectContent>
          </Select>
        </div>
      ) : (
        <div className="rounded-md border bg-zinc-50 p-3">
          <div className="flex items-center justify-between">
            <span className="text-sm font-medium">目标难度</span>
            <span className="font-mono text-sm">{difficultyTarget}</span>
          </div>
          <Slider
            aria-label="目标难度"
            value={[difficultyTarget]}
            min={0}
            max={100}
            step={1}
            onValueChange={([value]) => setDifficultyTarget(value)}
            className="mt-3"
          />
        </div>
      )}

      <div className="grid grid-cols-[40px_1fr_40px_1fr] items-center gap-2">
        <Label htmlFor="maze-width" className="text-sm">
          宽
        </Label>
        <Input
          id="maze-width"
          aria-label="宽度"
          type="number"
          min={5}
          step={2}
          value={width}
          onChange={(event) => setWidth(event.target.value)}
          onBlur={() =>
            setWidth(
              String(
                normalizeGridDimension(Number.parseInt(width, 10)),
              ),
            )
          }
          className="font-mono"
        />
        <Label htmlFor="maze-height" className="text-sm">
          高
        </Label>
        <Input
          id="maze-height"
          aria-label="高度"
          type="number"
          min={5}
          step={2}
          value={height}
          onChange={(event) => setHeight(event.target.value)}
          onBlur={() =>
            setHeight(
              String(
                normalizeGridDimension(Number.parseInt(height, 10)),
              ),
            )
          }
          className="font-mono"
        />
      </div>

      <div className="grid grid-cols-[72px_1fr] items-center gap-2">
        <Label htmlFor="maze-seed" className="text-sm">
          随机种子
        </Label>
        <Input
          id="maze-seed"
          aria-label="随机种子"
          value={seed}
          onChange={(event) => setSeed(event.target.value)}
          placeholder="留空随机"
          className="font-mono"
        />
      </div>

      <Button className="w-full gap-2" onClick={generate}>
        <Shuffle className="size-4" />
        生成
      </Button>
    </div>
  )
}

function SolveControls({ workspace }: { workspace: MazeWorkspace }) {
  const {
    algorithm,
    setAlgorithm,
    run,
    result,
    searchEventIndex,
    searchEventCount,
    searchPlaying,
    searchCompleted,
    searchProgress,
    toggleSearchPlayback,
    stepSearchBackOnce,
    stepSearchOnce,
    resetSearchPlayback,
    path,
    speed,
    setSpeed,
    manualMode,
    setManualMode,
    startManual,
    viewMode,
    setViewMode,
  } = workspace

  return (
    <div className="space-y-3">
      <div className="grid grid-cols-[64px_1fr] items-center gap-2">
        <Label className="text-sm">地图模式</Label>
        <Select value={viewMode} onValueChange={setViewMode}>
          <SelectTrigger className="w-full" aria-label="地图模式">
            <SelectValue />
          </SelectTrigger>
          <SelectContent>
            <SelectItem value="full">全图</SelectItem>
            <SelectItem value="first-person">第一人称</SelectItem>
          </SelectContent>
        </Select>
      </div>

      <Button
        variant={manualMode ? "secondary" : "outline"}
        className="w-full"
        onClick={() => {
          if (manualMode) setManualMode(false)
          else startManual()
        }}
      >
        {manualMode ? "结束手动" : "手动行走"}
      </Button>
      <Input
        readOnly
        value={path}
        placeholder="WASD / 方向键"
        aria-label="行走路径"
        className="font-mono"
      />

      {viewMode === "first-person" ? (
        <FirstPersonControls workspace={workspace} />
      ) : null}

      {viewMode === "full" ? (
        <>
          <div className="grid grid-cols-[64px_1fr] items-center gap-2">
            <Label className="text-sm">求解算法</Label>
            <Select value={algorithm} onValueChange={setAlgorithm}>
              <SelectTrigger className="w-full" aria-label="求解算法">
                <SelectValue />
              </SelectTrigger>
              <SelectContent>
                {Object.entries(searchAlgorithmNames).map(([value, label]) => (
                  <SelectItem key={value} value={value}>
                    {label}
                  </SelectItem>
                ))}
              </SelectContent>
            </Select>
          </div>

          <Button className="w-full gap-2" onClick={run}>
            <Play className="size-4 fill-current" />
            {result ? "重新运行" : `运行 ${searchAlgorithmNames[algorithm]}`}
          </Button>

          <Button
            variant="outline"
            className="w-full gap-2"
            onClick={toggleSearchPlayback}
            disabled={!result || searchEventCount === 0}
          >
            {searchPlaying ? (
              <Pause className="size-4 fill-current" />
            ) : (
              <Play className="size-4 fill-current" />
            )}
            {searchPlaying
              ? "暂停过程"
              : searchCompleted
                ? "重播过程"
                : "播放过程"}
          </Button>

          <Progress value={searchProgress} />

          <div className="flex items-center gap-1.5">
            <Button
              variant="outline"
              size="icon"
              aria-label="回到搜索起点"
              onClick={resetSearchPlayback}
              disabled={!result}
            >
              <RotateCcw className="size-4" />
            </Button>
            <Button
              variant="outline"
              className="h-9 gap-1 px-2 text-sm"
              aria-label="向后一步"
              onClick={stepSearchBackOnce}
              disabled={!result || searchEventIndex === 0}
            >
              <StepBack className="size-4" />
              向后
            </Button>
            <Button
              variant="outline"
              className="h-9 gap-1 px-2 text-sm"
              aria-label="向前一步"
              onClick={stepSearchOnce}
              disabled={!result || searchCompleted}
            >
              <StepForward className="size-4" />
              向前
            </Button>
            <span className="ml-auto font-mono text-xs text-zinc-500">
              {searchEventIndex}/{searchEventCount}
            </span>
            <Select
              value={speed}
              onValueChange={(value) =>
                setSpeed(value as keyof typeof speedOptions)
              }
            >
              <SelectTrigger className="h-9 w-[64px]">
                <SelectValue />
              </SelectTrigger>
              <SelectContent align="end">
                <SelectItem value="0.5">0.5×</SelectItem>
                <SelectItem value="1">1×</SelectItem>
                <SelectItem value="2">2×</SelectItem>
                <SelectItem value="4">4×</SelectItem>
              </SelectContent>
            </Select>
          </div>

        </>
      ) : null}
    </div>
  )
}

function FirstPersonControls({ workspace }: { workspace: MazeWorkspace }) {
  const {
    explorationAlgorithm,
    setExplorationAlgorithm,
    explorationResult,
    explorationStep,
    explorationPlaying,
    explorationCompleted,
    explorationProgress,
    explorationError,
    runExploration,
    toggleExplorationPlayback,
    stepExplorationBackOnce,
    stepExplorationOnce,
    resetExplorationPlayback,
    speed,
    setSpeed,
  } = workspace

  const algorithmName = explorationAlgorithmNames[explorationAlgorithm]
  const handlePrimary = () => {
    if (!explorationResult || explorationCompleted) runExploration()
    else toggleExplorationPlayback()
  }

  return (
    <div className="space-y-3 border-t pt-3">
      <div>
        <Label className="mb-2 block text-base">探索算法</Label>
        <Select
          value={explorationAlgorithm}
          onValueChange={setExplorationAlgorithm}
        >
          <SelectTrigger className="w-full" aria-label="探索算法">
            <SelectValue />
          </SelectTrigger>
          <SelectContent>
            {Object.entries(explorationAlgorithmNames).map(([value, label]) => (
              <SelectItem key={value} value={value}>
                {label}
              </SelectItem>
            ))}
          </SelectContent>
        </Select>
      </div>

      <Button className="w-full gap-2" onClick={handlePrimary}>
        {explorationPlaying ? (
          <Pause className="size-4 fill-current" />
        ) : (
          <Play className="size-4 fill-current" />
        )}
        {explorationPlaying
          ? "暂停"
          : explorationCompleted
            ? "重新探索"
            : explorationResult
              ? "继续探索"
              : `运行${algorithmName}`}
      </Button>

      <Progress value={explorationProgress} />

      <div className="flex items-center gap-1.5">
        <Button
          variant="outline"
          size="icon"
          aria-label="回到探索起点"
          onClick={resetExplorationPlayback}
          disabled={!explorationResult}
        >
          <RotateCcw className="size-4" />
        </Button>
        <Button
          variant="outline"
          className="h-9 gap-1 px-2 text-sm"
          aria-label="向后一步"
          onClick={stepExplorationBackOnce}
          disabled={!explorationResult || explorationStep === 0}
        >
          <StepBack className="size-4" />
          向后
        </Button>
        <Button
          variant="outline"
          className="h-9 gap-1 px-2 text-sm"
          aria-label="向前一步"
          onClick={stepExplorationOnce}
        >
          <StepForward className="size-4" />
          向前
        </Button>
        <span className="ml-auto font-mono text-xs text-zinc-500">
          {explorationStep}/{Math.max(0, (explorationResult?.path.length ?? 1) - 1)}
        </span>
        <Select
          value={speed}
          onValueChange={(value) =>
            setSpeed(value as keyof typeof speedOptions)
          }
        >
          <SelectTrigger className="h-9 w-[64px]">
            <SelectValue />
          </SelectTrigger>
          <SelectContent align="end">
            <SelectItem value="0.5">0.5×</SelectItem>
            <SelectItem value="1">1×</SelectItem>
            <SelectItem value="2">2×</SelectItem>
            <SelectItem value="4">4×</SelectItem>
          </SelectContent>
        </Select>
      </div>

      {explorationError ? (
        <p role="alert" className="text-red-600">
          {explorationError}
        </p>
      ) : null}
    </div>
  )
}

function MapDataControls({
  ascii,
  loadMaze,
  detailsActive,
  detailsError,
  toggleSolutionDetails,
}: {
  ascii: string
  loadMaze: MazeWorkspace["loadMaze"]
  detailsActive: boolean
  detailsError: string
  toggleSolutionDetails: MazeWorkspace["toggleSolutionDetails"]
}) {
  const inputRef = useRef<HTMLInputElement>(null)
  const [error, setError] = useState("")

  const handleExport = () => {
    const blob = new Blob([ascii], { type: "text/plain;charset=utf-8" })
    const url = URL.createObjectURL(blob)
    const link = document.createElement("a")
    link.href = url
    link.download = "maze.txt"
    link.click()
    URL.revokeObjectURL(url)
  }

  const handleImport = async (event: ChangeEvent<HTMLInputElement>) => {
    const file = event.target.files?.[0]
    if (!file) return

    try {
      const parsed = parseMazeAscii(await file.text())
      loadMaze(parsed.maze, parsed.path)
      setError("")
    } catch (reason) {
      setError(reason instanceof Error ? reason.message : "导入失败")
    } finally {
      event.target.value = ""
    }
  }

  const message = error || detailsError

  return (
    <div className="mt-3 space-y-2">
      <div className="grid grid-cols-3 gap-2">
        <Button
          variant="outline"
          className="gap-2"
          onClick={() => inputRef.current?.click()}
        >
          <Upload className="size-4" />
          导入
        </Button>
        <Button variant="outline" className="gap-2" onClick={handleExport}>
          <Download className="size-4" />
          导出
        </Button>
        <Button
          variant={detailsActive ? "secondary" : "outline"}
          className="gap-2"
          aria-pressed={detailsActive}
          aria-label={detailsActive ? "隐藏解路径和决策点" : "显示解路径和决策点"}
          title={detailsActive ? "隐藏解路径和决策点" : "显示解路径和决策点"}
          onClick={toggleSolutionDetails}
        >
          <Route className="size-4" />
          路径
        </Button>
      </div>
      <input
        ref={inputRef}
        type="file"
        accept=".txt,.maze,text/plain"
        className="hidden"
        onChange={handleImport}
      />
      {message ? (
        <p role="alert" className="text-sm text-red-600">
          {message}
        </p>
      ) : null}
    </div>
  )
}
