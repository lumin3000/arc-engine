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
scripts/colony/      殖民模拟框架（格子类型、会话与引用、tick 系统），colony 模块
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

引擎按模块编译：使用方在 Makefile 里写 `ARC_MODULES := core gfx ...` 并 `include` 引擎根的 `modules.mk`，在 `Engine_Config.modules` 里传 `arc_selected_modules()`。模块名、依赖和各变量见 `modules.mk` 开头和 [docs/engine_api.md](docs/engine_api.md) 的"模块清单和模块入口表"一节。

公开接口见 [docs/engine_api.md](docs/engine_api.md)；最小的可运行例子是 `testbed/boot-headless`，用模块清单构建的例子是 `testbed/sprite-ui`。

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

arc-engine 是**纯引擎**，不认识任何具体游戏。违反下列规则的提交必须拒绝：

### 禁止项

1. **bedrock/ 不得依赖任何 bindings/** — bedrock/js_runtime.c 不得 `#include` 任何 bindings/*.h。引擎 binding 通过 `Engine_Config.register_main_js_bindings` / `register_render_js_bindings` 两个函数指针注入，入口由消费者提供（通常直接传 `src/bindings/common_bindings.h` 的 `arc_register_main_js_bindings` / `arc_register_render_js_bindings`）。通用 binding 的注册时机依赖 jtask 对 `js_init_message_module` 的 weak-link — jtask 会在每个 worker ctx + bootstrap ctx 都调用它，registrar 就在其尾部执行，所有 worker 的 `globalThis.loader/graphics/...` 都从这条路径来。**任何游戏专属 binding 永远不得在 bedrock/ 或 bindings/ common_bindings 里出现**，只能由消费者在自己的 `Engine_Config.on_register_js_bindings` 里注册。
2. **引擎源码里禁止出现游戏专有名词** — 任何游戏专属概念（角色/单位/物体/地形/液体/武器/阶段/管理器名等）都不得出现在 src/ 或 scripts/ 的源码、注释、文件名、符号、枚举、字段中。判定标准：把这个词从仓里删掉对引擎语义有损失，就说明它是游戏概念。验证：
   ```bash
   grep -rE "<游戏专名清单>" src/ scripts/
   ```
   必须返回空。sprite 标识符由游戏通过 `engine_register_sprites()` 动态注册，引擎仅持有 `Sprite_Name_nil` 哨兵。
3. **shader 业务分支禁止硬编码** — 核心 shader (`src/shader/shader_core.glsl`) 通过 `@include user_fragment.glsl` 提供扩展点；引擎仓里的 `user_fragment.glsl` 是通用 stub（只处理 tex_index 0..3 + FLAG_background_pixels + col_override）。游戏在自己仓的 `src/shader/user_fragment.glsl` 写专属片段（自家渲染分支），构建时 Makefile 把游戏版 + engine 的 shader_utils.glsl + shader_core.glsl 拷到 `build/<platform>/shader_gen/` 再跑 sokol-shdc，sokol-shdc 的 `@include` 相对于 `_shader_core_c.glsl` 目录解析，找到游戏版 user_fragment。**引擎源码树不得被构建修改**。 splat 着色器同理：`src/shader/splat.glsl` 通过 `@include splat_user.glsl` 引入扩展点，引擎仓里的 `splat_user.glsl` 是空实现（每个钩子原样返回引擎的结果）；游戏在自己仓的 `src/shader/splat_user.glsl` 写专属分支，构建时把它和引擎的 `splat.glsl` 一起拷到暂存目录再编译。材质类别、网格标签、表面种类的具名常量在 `splat.glsl` 的 `@block splat_material`。
4. **禁止通过 extern 跨层调用绑定层符号** — 如 `extern int <game>_buf_load(void)`。需要的能力通过引擎提供的注册接口注入（如 `engine_register_view()`）。

### 允许项

- 新增通用绑定（batch/input/font 等）进 `bindings/`，前提是**名字不带游戏语义**
- 新增通用工具进 `bedrock/utils/`
- 扩展 `engine_register_*` 系列注册接口，让游戏侧注入定制数据

## 变更通过条件

提交到 arc-engine 的变更，必须通过：
0. 每次提交前 `testbed/run_all.sh --quick --since <上一个提交>` 全绿；打标签前 `testbed/run_all.sh --all` 全绿（引擎自己的测试项目，清单见 `testbed/catalog.json`）
1. 所有现有消费者 `make` 成功
2. 游戏行为无回归（视觉对照 + FrameProfiler 日志对照）
3. 上述 grep 规则全部通过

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
