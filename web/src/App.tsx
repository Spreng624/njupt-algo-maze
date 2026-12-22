import { WorkbenchPage } from "@/pages/workbench-page"
import { useMazeWorkspace } from "@/lib/use-maze-workspace"

function App() {
  const workspace = useMazeWorkspace()

  if (!workspace.engineReady) {
    return (
      <div className="flex h-screen items-center justify-center bg-white text-zinc-950">
        <div className={workspace.engineError ? "text-red-600" : "text-zinc-600"}>
          {workspace.engineError || "正在加载 C++ 算法引擎"}
        </div>
      </div>
    )
  }

  return (
    <div className="flex h-screen min-h-[620px] flex-col bg-white text-zinc-950">
      <header className="flex h-14 shrink-0 items-center border-b px-4">
        <div className="flex items-center gap-3">
          <span className="text-base font-semibold tracking-tight">
            迷宫工作台
          </span>
        </div>
      </header>

      <main className="min-h-0 flex-1 overflow-hidden">
        <WorkbenchPage workspace={workspace} />
      </main>
    </div>
  )
}

export default App
