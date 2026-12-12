
// 消费者追加的业务别名优先级经 FrameStagePriorityExtension 声明；GROUPS 在下方紧接着挂上
type EngineFrameStageGroup = { min: number; max: number; name: string };
const _FrameStagePriorityLiteral = {

    BLOCKING_TASK_CHECK: 10,

    INPUT_EARLY: 100,
    HOTKEY: 110,
    INPUT: 120,
    INPUT_LATE: 190,

    TICK_PRE: 200,
    TICK: 210,
    TICK_POST: 220,
    SELECTOR: 250,

    RENDER_SETUP: 300,
    COORD_CLIP_SPACE: 310,
    COORD_WORLD_SPACE: 320,

    WORLD_LAYER_1: 400,
    WORLD_LAYER_2: 500,
    WORLD_LAYER_3: 550,
    SELECTION_OVERLAY: 560,
    WORLD_LAYER_4: 570,

    COORD_SCREEN_SPACE: 600,

    HUD: 700,
    UI_TEXT: 750,
    GUI: 800,
    GUI_OVERLAY: 850,
    DEBUG_OVERLAY: 890,

    FRAME_END: 900,
    DIAGNOSTICS: 950,
};
const FrameStagePriority = _FrameStagePriorityLiteral as typeof _FrameStagePriorityLiteral
    & { GROUPS: Record<string, EngineFrameStageGroup> } & FrameStagePriorityExtension;
globalThis.FrameStagePriority = FrameStagePriority;

FrameStagePriority.GROUPS = {
    BLOCKING:     { min: 0,   max: 99,  name: "Blocking" },
    INPUT:        { min: 100, max: 199, name: "Input" },
    LOGIC:        { min: 200, max: 299, name: "Logic" },
    RENDER_SETUP: { min: 300, max: 399, name: "RenderSetup" },
    WORLD_RENDER: { min: 400, max: 599, name: "WorldRender" },
    SCREEN_SETUP: { min: 600, max: 699, name: "ScreenSetup" },
    SCREEN_RENDER:{ min: 700, max: 899, name: "ScreenRender" },
    FRAME_END:    { min: 900, max: 999, name: "FrameEnd" },
};

type EngineFrameStageItem = { callback: (dt: number) => void; priority: number; name: string };
globalThis.FrameStageCallbacks = {
    _list: [] as EngineFrameStageItem[],
    _sorted: false,

    register: function(callback: (dt: number) => void, priority: number, name?: string) {
        if (typeof callback !== 'function') {
            jtask.log("[FrameStageCallbacks] ERROR: callback must be a function");
            return;
        }
        if (typeof priority !== 'number') {
            jtask.log("[FrameStageCallbacks] ERROR: priority must be a number");
            return;
        }
        this._list.push({ callback, priority, name: name || "(anonymous)" });
        this._sorted = false;
        if (globalThis.__BP_VERBOSE__) {
            jtask.log("[FrameStageCallbacks] +" + (name || "anon") + " @" + priority);
        }
    },

    unregister: function(callback: (dt: number) => void) {
        const idx = this._list.findIndex((item: EngineFrameStageItem) => item.callback === callback);
        if (idx !== -1) {
            const removed = this._list.splice(idx, 1)[0];
            if (globalThis.__BP_VERBOSE__) {
                jtask.log("[FrameStageCallbacks] -" + removed.name);
            }
        }
    },

    _blocked: false,

    block: function() {
        this._blocked = true;
    },

    isBlocked: function() {
        return this._blocked;
    },

    runAll: function(dt: number) {
        this._blocked = false;

        if (!this._sorted) {
            this._list.sort((a: EngineFrameStageItem, b: EngineFrameStageItem) => a.priority - b.priority);
            this._sorted = true;
        }
        for (let i = 0; i < this._list.length; i++) {
            const item = this._list[i];
            try {
                item.callback(dt);

                if (this._blocked) {
                    if (globalThis.__BP_VERBOSE__) {
                        jtask.log("[FrameStageCallbacks] blocked by " + item.name);
                    }
                    return;
                }
            } catch (e) {
                jtask.log.error("[FrameStageCallbacks] ERROR " + item.name + ": " + (e as Error).message + "\n" + ((e as Error).stack || ""));
            }
        }
    },

    clear: function() {
        this._list = [];
        this._sorted = false;
    },

    dump: function() {
        if (!this._sorted) {
            this._list.sort((a: EngineFrameStageItem, b: EngineFrameStageItem) => a.priority - b.priority);
            this._sorted = true;
        }
        jtask.log("[FrameStageCallbacks] === " + this._list.length + " callbacks ===");
        for (const item of this._list) {
            let group = "?";
            for (const k in FrameStagePriority.GROUPS) {
                const g = FrameStagePriority.GROUPS[k];
                if (item.priority >= g.min && item.priority <= g.max) {
                    group = g.name;
                    break;
                }
            }
            jtask.log("  [" + item.priority + "] " + item.name + " (" + group + ")");
        }
    }
};

if (typeof BlockingTaskQueue !== 'undefined') {
    FrameStageCallbacks.register(function(dt: number) {
        if (BlockingTaskQueue.isBlocking) {
            coord.push_screen_space();
            BlockingTaskQueue.drawProgress();
            FrameStageCallbacks.block();
        }
    }, FrameStagePriority.BLOCKING_TASK_CHECK, "BlockingTaskQueue.BlockCheck");
}

// ============================================================================
// RenderFrameCallbacks — mainthread render-frame hooks. Defined here in
// bedrock so games can register callbacks at module-load time, before
// rt/render_service.js (which is bundled last) actually runs the loop.
// See rt/render_service.js for the consumer (calls runAll(dt) inside
// render_frame, before FrameStageCallbacks.runAll).
// ============================================================================
type EngineRenderFrameCallback = { fn: (dt: number) => void; name: string };
globalThis.RenderFrameCallbacks = {
  _list: [] as EngineRenderFrameCallback[],
  _after: [] as EngineRenderFrameCallback[],
  register: function(fn: (dt: number) => void, name?: string) {
    if (typeof fn !== 'function') {
      throw new Error("[RenderFrameCallbacks] callback must be a function");
    }
    this._list.push({ fn: fn, name: name || "anonymous" });
  },
  registerAfter: function(fn: (dt: number) => void, name?: string) {
    if (typeof fn !== 'function') throw new Error("[RenderFrameCallbacks] callback must be a function");
    this._after.push({fn, name: name || "anonymous"});
  },
  runAll: function(dt: number) { this._run(this._list, dt); },
  runAfter: function(dt: number) { this._run(this._after, dt); },
  _run: function(callbacks: EngineRenderFrameCallback[], dt: number) {
    for (const cb of callbacks) {
      try {
        cb.fn(dt);
      } catch (e) {
        // 主线程渲染 ctx 的 jtask.log 可能没有 .error 子函数(那是 jtask
        // service 侧 jslib 加的)——catch 里再抛会杀死整个帧循环且零日志
        // (渲染契约 P1 验收时的"静默卡死")。此处必须用兜底链路喊出来。
        const msg = "[RenderFrameCallbacks] '" + cb.name + "' threw: " +
          ((e && (e as Error).message) || String(e)) + "\n" + ((e && (e as Error).stack) || "");
        try {
          if (jtask.log && typeof jtask.log.error === 'function') jtask.log.error(msg);
          else jtask.log(msg);
        } catch (_) {
          if (typeof print === 'function') print(msg);
        }
      }
    }
  },
};

// ============================================================================
// SimStepCallbacks — fixed-step simulation hooks. With
// Engine_Config.sim_step_seconds set, rt/render_service.js calls runAll(step)
// once for every step that has become due, before the frame's callbacks; the
// step length in seconds is the same on every call. Without that setting they
// are never called.
// ============================================================================
type EngineSimStepCallback = { fn: (stepSeconds: number) => void; name: string };
globalThis.SimStepCallbacks = {
  _list: [] as EngineSimStepCallback[],
  steps: 0,  // steps run so far
  register: function(fn: (stepSeconds: number) => void, name?: string) {
    if (typeof fn !== 'function') {
      throw new Error("[SimStepCallbacks] callback must be a function");
    }
    this._list.push({ fn: fn, name: name || "anonymous" });
  },
  runAll: function(stepSeconds: number) {
    this.steps += 1;
    for (const cb of this._list) {
      try {
        cb.fn(stepSeconds);
      } catch (e) {
        jtask.log.error("[SimStepCallbacks] '" + cb.name + "' threw: " +
          ((e && (e as Error).message) || String(e)) + "\n" + ((e && (e as Error).stack) || ""));
      }
    }
  },
};

if (globalThis.__BP_VERBOSE__) {
    jtask.log("[FrameStageCallbacks] loaded");
}
