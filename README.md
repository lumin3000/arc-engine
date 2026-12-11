# arc-engine

基于 sokol_gfx + QuickJS + jtask 的游戏引擎，供多个项目并行复用。二维部分是精灵批、SDF 文本和 ImGui；三维部分是通用网格、ozz 骨骼动画和等距视角下的 splat 渲染（`src/bedrock/splat/`）。

## 特性

- **C 层渲染**：sokol_gfx 驱动，跨平台（macOS/Windows/Linux/WASM）
- **JS 游戏逻辑**：QuickJS 解释执行，jtask 协程调度
- **即时 GUI**：Dear ImGui 集成
- **资源管线**：atlas 打包、字体 SDF、音频（miniaudio）
- **热加载**：开发期无重启迭代

## 架构

```
src/bedrock/         引擎核心（gfx/input/sound/utils/js_runtime）
src/bindings/        JS→C 通用绑定（batch/draw/graphics/input/font/imgui/diag/engine）
src/shader/          GLSL 着色器源
scripts/bedrock/     引擎 JS 骨架（time/types/loader/game/find/startup ...）
scripts/render/      渲染封装
scripts/tick/        tick 系统
scripts/rt/          jtask 服务（start/loader/render）
testbed/             引擎自己的测试项目（见下）
external/            第三方依赖
```

## 接入方式

消费者（游戏项目）通过 git submodule 接入：

```bash
git submodule add git@github.com:lumin3000/arc-engine.git external/arc-engine
```

游戏项目自身提供：
- `src/main.c` 调用 `engine_run(Engine_Config*)`
- `src/game/` 游戏专属 C 代码
- `scripts/game/<name>/` 游戏专属 JS 逻辑
- `res/` `data/` 资源

公开接口见 [docs/engine_api.md](docs/engine_api.md)；最小的可运行例子是 `testbed/boot-headless`。

## 测试项目

`testbed/` 下每个子目录是一个只选部分模块的最小使用方，自己退出并用退出码报告成败；`testbed/catalog.json` 登记它们测什么、要不要窗口、属于哪一档（`tier`：quick、slow、sanitizer）和时间预算（`budget_seconds`）。

```bash
testbed/run_all.sh --quick --since <上一个提交>   # 每次提交前：只跑快档，约半分钟
testbed/run_all.sh                               # 快档加慢档（出图的要窗口）
testbed/run_all.sh --all                         # 打标签前：再加检查器变体，线程检查器约 12 分钟
testbed/run_all.sh --headless-only               # 可与上面任一种合用，去掉要窗口的
```

- `--since <提交>`：工作区相对该提交改动了某个检查器条目 `watch` 清单里的路径（未提交的改动和子模块里的变化都算），就把那个条目加进来；没碰到则打印一行跳过。新增跨线程代码的人负责把路径加进 `watch`。
- 每个条目跑完打印实际秒数，超过预算 1.5 倍按失败处理，提示里会说明是超时不是测试失败。
- 着色器生成需要 `sokol-shdc`，不在 PATH 上时在命令前加 `SOKOL_SHDC=/path/to/sokol-shdc`。

引擎仓不带 `sokol-shdc`。它在 PATH 上时可以不写 `SOKOL_SHDC=`；从干净状态构建而两者都没有时，着色器生成这一步会失败。

## 引擎边界

- `bedrock/` **禁止** 依赖 `bindings/`（单向依赖）
- 引擎不认识任何游戏专有名词（grep 不到任何游戏专属概念）
- shader 的业务分支通过扩展点外挂，不在核心 shader 里硬编码

详见 [CLAUDE.md](CLAUDE.md)。

## 依赖

| 库 | 用途 | License |
|----|------|---------|
| sokol | 跨平台图形/窗口/音频 | zlib |
| QuickJS-ng | JS 运行时 | MIT |
| jtask | 协程任务调度 | 私有 |
| ltask | jtask 依赖 | MIT |
| Dear ImGui (cimgui) | 即时 GUI | MIT |
| stb | 图像/数据结构 | Public Domain |
| miniaudio | 音频设备与解码 | Public Domain / MIT-0 |

详见 [external/VERSIONS.md](external/VERSIONS.md)。
