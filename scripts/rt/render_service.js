// The engine's render service.
//
// The frame loop only. Owns:
//   - jtask service registration ("render" + "game")
//   - BlockingTaskQueue.tick() per frame
//   - mainthread_run(render_frame), which dispatches to:
//       RenderFrameCallbacks.runAll(dt)   — game-side mainthread work
//       FrameStageCallbacks.runAll(dt)      — game-side host-thread chain
//   - imgui.begin_frame() if imgui is available
//   - RealTime.update(dt)
//   - file_loaded forwarding to G.loader_onFileLoaded
//   - stdin_command forwarding to G.handleExternalCommand
//
// Everything game-specific lives in the consumer's scripts/ tree and
// registers via:
//   - StartupFlow.registerStartupSteps([...])  for staged startup work
//   - RenderFrameCallbacks.register(fn, name)  for per-frame mainthread
//   - FrameStageCallbacks.register(fn, prio, name) for per-frame host work

const jtask = globalThis.jtask;
globalThis.__BP_VERBOSE__ = false;

/**
 * stdin/external 命令载荷：JSON 对象或原始字符串（字符串没有 cmd 字段，读到 undefined）。
 * @typedef {{ cmd?: string, path?: string, js?: string }} RenderServiceCommand
 * @typedef {RenderServiceCommand | (string & { cmd?: undefined, path?: undefined, js?: undefined })} RenderServiceExternalMsg
 * @typedef {{ _gc: { finalize(): void }, frame(generation: number, frame: number, sim_steps?: number, sim_step_seconds?: number): void, SERVICE_ID: number,
 *   external(msg: RenderServiceExternalMsg): void, stdin_command(msg: RenderServiceExternalMsg): void,
 *   file_loaded(msg: unknown): void }} RenderServiceTable
 */
/** @type {RenderServiceTable} */
const S = /** @type {RenderServiceTable} */ ({
  _gc: {
    finalize() {
      jtask.log("[render] exit");
    },
  },
});

let frame_count = 0;
let last_frame_time = 0;

function render_frame() {
  let dt = 0;
  try {
    const now = Number(message.now()) / 1000;
    if (last_frame_time === 0) last_frame_time = now;
    dt = now - last_frame_time;
    last_frame_time = now;

    frame_count++;
    RealTime.update(dt);

    if (typeof imgui !== 'undefined' && imgui.begin_frame) {
      imgui.begin_frame();
    }

    RenderFrameCallbacks.runAll(dt);

    FrameStageCallbacks.runAll(dt);

  } catch (e) {
    throw e;
  } finally {
    // Staged resources finish once, after all draw submissions, even when stages block.
    RenderFrameCallbacks.runAfter(dt);
  }
}

let rtt_frame_count = 0;
let rtt_total_us = 0;

S.frame = function (generation, frame, sim_steps, sim_step_seconds) {
  if (generation !== message.host_generation()) return;
  let success = false;
  try {
  rtt_frame_count++;

  const frame_t0 = RealTime.realtimeSinceStartupUs();

  BlockingTaskQueue.tick();

  // Fixed-step simulation (Engine_Config.sim_step_seconds): the steps that
  // have become due run before the frame's own callbacks. Without that
  // setting the host sends 0 steps.
  for (let i = 0, steps = sim_steps || 0; i < steps; i++) SimStepCallbacks.runAll(sim_step_seconds || 0);

  const logic_t1 = RealTime.realtimeSinceStartupUs();
  const logic_us = logic_t1 - frame_t0;
  if (globalThis.__BP_VERBOSE__ && logic_us > 50000) {
    jtask.log("[S.frame] SLOW logic: " + (logic_us / 1000).toFixed(1) + " ms");
  }

  const rtt_start = RealTime.realtimeSinceStartupUs();
  const ret = jtask.mainthread_run(() => message.render_frame(render_frame));
  const rtt_end = RealTime.realtimeSinceStartupUs();

  const rtt_us = rtt_end - rtt_start;
  rtt_total_us += rtt_us;

  if (globalThis.__BP_VERBOSE__ && rtt_frame_count % 60 === 0) {
    // 堆占用由引擎内置 diag.memoryUsage()（diag_bindings.c，内部 JS_ComputeMemoryUsage）提供，
    // 不依赖消费者注册的扩展绑定。
    const m = diag.memoryUsage();
    const mem = (m.memory_used_size / 1024 / 1024).toFixed(2) + "MB";
    jtask.log.info("[RTT] Frame " + rtt_frame_count + " | RTT: " + rtt_us + "us | Avg: " + (rtt_total_us / rtt_frame_count).toFixed(1) + "us | Mem: " + mem);
  }

  success = ret.success;
  if (!ret.success) jtask.log.error("[render] mainthread_run failed: " + ret.error);
  } finally {
    message.frame_result(generation, frame, success);
  }
};

S.SERVICE_ID = 0;

S.external = function (msg) {
  if (msg.cmd === "frame") {
    throw new Error("frame requests require the host generation/frame protocol");
    return;
  }
  // stdin 行经 js_runtime_handle_external_command 打成 "external" 消息, 载荷是原始字符串
  if (typeof msg === "string") {
    S.stdin_command(msg);
  }
};

S.stdin_command = function (msg) {
  /** @type {RenderServiceExternalMsg} */
  let parsed = msg;
  if (typeof msg === "string") {
    try {
      parsed = JSON.parse(msg);
    } catch (e) {
      return;
    }
  }
  if (!parsed || !parsed.cmd) return;

  // 引擎内建命令: 任何模式的活体实例都可经 stdin 驱动(诊断/取证), 无需游戏侧注册
  if (parsed.cmd === "screenshot") {
    const path = parsed.path || "/tmp/engine_screenshot.png";
    jtask.mainthread_run(function () {
      render.screenshot(path);
      jtask.log("[render] stdin screenshot → " + path);
    });
    return;
  }
  if (parsed.cmd === "quit") {
    jtask.log("[render] stdin quit");
    jtask.mainthread_run(function () {
      app_quit(0);
    });
    return;
  }
  if (parsed.cmd === "eval") {
    const src = parsed.js || "";
    jtask.mainthread_run(function () {
      let out;
      try {
        out = String(eval(src));
      } catch (e) {
        out = "eval error: " + /** @type {Error} */ (e).message;
      }
      jtask.log("[render] stdin eval → " + out);
    });
    return;
  }

  if (typeof G.handleExternalCommand === "function") {
    G.handleExternalCommand(/** @type {Parameters<typeof G.handleExternalCommand>[0]} */ (parsed));
  }
};

S.file_loaded = function (msg) {
  if (typeof G.loader_onFileLoaded === "function") {
    G.loader_onFileLoaded(/** @type {Parameters<typeof G.loader_onFileLoaded>[0]} */ (msg));
  }
};

const self_id = jtask.self();

jtask.fork(function () {
  const generation = message.host_generation();
  let success = false;
  try {
    message.register_service("render", self_id);
    message.register_service("game", self_id);
    const modules = jtask.mainthread_run(function () {
      message.inject_render_modules();
      message.load_mod_scripts();
    });
    if (!modules.success) throw new Error(String(modules.error));
    const firstFrame = jtask.mainthread_run(() => message.render_frame(render_frame));
    if (!firstFrame.success) throw new Error(String(firstFrame.error));
    success = true;
  } finally {
    // Both host segments have returned to the worker before publishing ready.
    message.set_ready(generation, success);
  }
});

G.__SERVICE__ = S;
