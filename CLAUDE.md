# arc-engine - Claude Code 指南

## 引擎边界规则（最重要）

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

## 核心原则（继承自主项目）

### Fail-Fast 错误处理

| 级别 | API | 行为 |
|------|-----|------|
| FATAL | `fatal("msg")` | exit(1) |
| ERROR | `throw new Error()` | 帧中断 |
| WARN | `jtask.log.warn()` | 仅打印 |

本地单机游戏，错误立即暴露，禁止防御式编程掩盖错误。

### 开发规范

- 日志用 `jtask.log("[TAG] msg")`，禁止 `console.log`
- QJS 报错用 `JS_ThrowInternalError`
- 新增 `globalThis.XX` 前先 grep 查重
- 禁止破坏性 git 操作（`git checkout/reset/restore/clean -fd`）
- 禁止 `| grep` 过滤日志，必须 `2>&1 | tee /tmp/test.log` 保全量

## 构建

arc-engine 本身不直接构建可执行文件，依赖消费者的 Makefile 将引擎源码参与编译。

单独验证 jtask 可用：
```bash
cd external/jtask && make MODE=release
```

## 目录索引

| 目录 | 内容 |
|------|------|
| `src/bedrock/` | gfx/input/sound/utils/bridge/js_runtime，无业务逻辑 |
| `src/bindings/` | JS→C 通用绑定 |
| `src/shader/` | GLSL shader 源（提供扩展点） |
| `scripts/bedrock/` | Time/GameInit/Current/Game/Find 等引擎 JS 骨架 |
| `scripts/render/` | Matrix/Graphics/Material/Mesh/Camera JS 封装 |
| `scripts/tick/` | TickManager |
| `scripts/rt/` | jtask 服务（start/loader/render） |
| `external/` | 第三方库（submodule + 源码入仓混合） |
| `docs/engine_api.md` | 公开 API 列表 |

## 消费者

当前消费者列表由消费者侧自行维护，引擎不在文档中具名。

## 变更通过条件

提交到 arc-engine 的变更，必须通过：
0. 每次提交前 `testbed/run_all.sh --quick --since <上一个提交>` 全绿；打标签前 `testbed/run_all.sh --all` 全绿（引擎自己的测试项目，清单见 `testbed/catalog.json`）
1. 所有现有消费者 `make` 成功
2. 游戏行为无回归（视觉对照 + FrameProfiler 日志对照）
3. 上述 grep 规则全部通过
