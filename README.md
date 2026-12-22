# 迷宫生成与自动寻路可视化系统

一个把迷宫编辑、生成、完整地图寻路与第一人称有限视野探索放在同一工作台中的课程设计项目。

算法核心使用 C++17 编写，经 WASM 供 React 前端调用，同时由原生程序执行可复现实验。

## 项目预览

![地图编辑与标准生成](image/workbench.png)

## 功能列表

- **地图编辑与数据交换**：在地图画布上设置墙、起点和终点，支持 ASCII 文本导入、导出以及路径叠加显示。
- **六种迷宫生成算法**：提供 Binary Tree、Sidewinder、Recursive Backtracker、Simplified Prim、Wilson 和 Eller，并使用固定随机种子复现结果。
- **目标难度控制**：通过剪枝 DFS 将完美迷宫分解为解路径与侧枝，以二者边长之比计算结构难度，并从 Wilson 候选池选择接近目标难度的迷宫。
- **完整地图寻路**：支持 BFS、DFS 和 A*，展示已访问节点、前沿、回溯位置和最终路径。
- **第一人称有限视野**：维护未知、已知通路和已知墙体三类认知状态，提供右手法则、剪枝探索、视野 A*、加权 A*、反向价值估计等探索策略。
- **手动行走与过程回放**：支持方向键或 WASD 行走，暂停、重播、前后单步以及 0.5×、1×、2×、4× 四档速度。
- **统一算法核心**：浏览器工作台与原生实验程序共用同一套 C++ 算法实现，避免演示和实验出现逻辑差异。
- **可复现实验程序**：批量测量生成结构、生成性能、完整寻路性能和有限视野探索代价，并保留原始 CSV 观测值。

## 开发依赖

| 依赖 | 版本或要求 | 用途 |
| --- | --- | --- |
| Windows PowerShell | 5.1 或 PowerShell 7 | 执行 `scripts/` 下的开发、构建、测试和实验脚本 |
| Git | 建议 2.30 及以上 | 首次构建 WASM 时获取本地 Emscripten SDK |
| Node.js | `^20.19.0` 或 `>=22.12.0` | 运行 Vite 8.4.1、TypeScript 与前端检查工具 |
| npm | 随受支持的 Node.js 安装 | 按照 `package-lock.json` 安装依赖并执行前端脚本 |
| 现代浏览器 | 支持 WebAssembly 与 ES 模块 | 打开开发服务器或预览生产构建 |
| C++ 编译器 | 支持 C++17 | 编译算法核心、单元测试与原生实验程序 |
| CMake | 3.20 及以上 | 配置原生程序和 Emscripten 构建目录 |
| Ninja | 可用的当前版本 | CMake 使用的构建后端 |
| Emscripten | 由项目脚本安装的最新版 | 将 C++ 算法核心编译为 WASM |

原生构建在 Windows 上优先使用 MSVC，也可使用满足 C++17 要求的其他编译器。`algo/build-wasm.ps1` 会在首次构建 WASM 时通过 Git 将 emsdk 下载到已被忽略的 `.tools/emsdk`，并自动安装 Emscripten 及其附带的 Node.js、Python 运行时，因此首次构建需要连接 GitHub。

前端依赖无需手动逐个安装。`web/package-lock.json` 已锁定 React 19.3、TypeScript 7.0、Vite 8.4、Tailwind CSS 4.3、Radix/shadcn、Lucide 和 oxlint 等包；启动 Web 开发环境时若缺少 `node_modules`，脚本会先按照锁文件自动安装依赖。

## 目录

| 路径 | 内容 |
| --- | --- |
| `algo/` | C++17 算法核心、单元测试、实验程序、辅助分析与 WASM 接口 |
| `web/` | React、TypeScript、Vite、Tailwind CSS 与 shadcn/ui 前端 |
| `docs/` | [算法与数据结构程序设计报告.md](docs/算法与数据结构程序设计报告.md) |
| `image/` | 项目和报告统一使用的平铺图片目录 |
| `output/` | `expt.exe` 直接输出的原始实验 CSV |
| `scripts/` | Web、原生构建、测试和实验的 PowerShell 脚本 |

项目报告正文与提交的实验报告保持一致，仅保留技术内容与图片，不包含报告封面、姓名、学号、指导教师等个人信息。

## 快速开始

以下命令均从项目根目录 `E:\projects\maze` 执行。多步骤的构建与运行命令封装在 `scripts/` 中，详细输出由脚本负责检查。

编译、运行 C++ 测试

```powershell
.\scripts\cpp-tests.ps1
```

编译、运行 C++ 实验

```powershell
.\scripts\cpp-experiments.ps1
```

构建 WASM

```powershell
.\scripts\build-wasm.ps1
```

运行 Web 开发环境

```powershell
.\scripts\dev-web.ps1
```

## 实验输出

`expt.exe` 直接写入 `output/`，不再创建额外子目录：

- `generation.csv`：540 张迷宫的结构、难度、生成时间和堆峰值。
- `search.csv`：BFS、DFS、A* 与对照搜索在三种尺寸上的性能记录。
- `limited.csv`：五种直接执行探索策略的移动数、重复访问、观察格和归一化代价。
- `tuning.csv`、`exploration_tuning.csv`、`reverse_tuning.csv`、`exploration_value.csv`：开发阶段的权重扫描与参数记录，不作为正式报告中的主实验结论。

CSV 保留原始观测列，归一化代价、重复访问率和覆盖率可以从原始列重新计算。正式报告只采用 `generation.csv`、`search.csv`、`limited.csv` 中的主实验汇总。
