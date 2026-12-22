export interface MazeEngine {
  generate(
    width: number,
    height: number,
    seed: number,
    algorithm: string,
  ): string
  generateControlled(
    width: number,
    height: number,
    seed: number,
    targetDifficulty: number,
    candidateCount: number,
  ): string
  parseAscii(text: string): string
  toAscii(
    width: number,
    height: number,
    walls: string,
    start: number,
    end: number,
    path: string,
  ): string
  validate(
    width: number,
    height: number,
    walls: string,
    start: number,
    end: number,
  ): string
  solve(
    width: number,
    height: number,
    walls: string,
    start: number,
    end: number,
    algorithm: string,
  ): string
  visible(
    width: number,
    height: number,
    walls: string,
    start: number,
    end: number,
    position: number,
  ): string
  applyPath(
    width: number,
    height: number,
    walls: string,
    start: number,
    end: number,
    path: string,
  ): string
  explore(
    width: number,
    height: number,
    walls: string,
    start: number,
    end: number,
    algorithm: string,
  ): string
}

let loading: Promise<MazeEngine> | null = null
let engine: MazeEngine | null = null

export function loadMazeEngine() {
  if (engine) {
    if (
      typeof engine.explore === "function" &&
      typeof engine.generateControlled === "function"
    )
      return Promise.resolve(engine)
    engine = null
    loading = null
  }
  if (loading) return loading

  loading = (async () => {
    const base = import.meta.env.BASE_URL
    const version = `${Date.now()}`
    const module = await import(
      /* @vite-ignore */ `${base}wasm/maze.js?v=${version}`
    )
    const create = module.default as (options: object) => Promise<MazeEngine>
    const loaded = await create({
      locateFile: (file: string) => `${base}wasm/${file}?v=${version}`,
    })
    if (
      typeof loaded.explore !== "function" ||
      typeof loaded.generateControlled !== "function"
    ) {
      throw new Error("WASM 算法版本过旧，请强制刷新页面")
    }
    engine = loaded
    return loaded
  })().catch((error) => {
    loading = null
    throw error
  })

  return loading
}

export function getMazeEngine() {
  if (
    !engine ||
    typeof engine.explore !== "function" ||
    typeof engine.generateControlled !== "function"
  )
    throw new Error("C++ 算法引擎尚未就绪，请刷新页面")
  return engine
}
