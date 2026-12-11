// Minimal headless startup verification script (core + headless only).

const TARGET_FRAMES = 120;
let startupFinished = false;
let framesAfterStartup = 0;
let quitIssued = false;

StartupFlow.registerStartupSteps([
  function* () {
    yield;
    if (globalThis.__RUN_MODE__ === "fail") {
      throw new Error("[boot-headless] intentional startup failure test");
    }
    startupFinished = true;
    jtask.log("[boot-headless] startup step finished");
  },
]);

FrameStageCallbacks.register(
  function (_dt: number) {
    if (!startupFinished || quitIssued) return;

    framesAfterStartup += 1;
    if (framesAfterStartup === 1 || framesAfterStartup === TARGET_FRAMES) {
      const mem = diag.memoryUsage();
      if (!(mem.memory_used_size > 0 && mem.malloc_size >= mem.memory_used_size)) {
        throw new Error(
          "[boot-headless] invalid diag.memoryUsage(): used=" +
            String(mem.memory_used_size) +
            " malloc=" +
            String(mem.malloc_size),
        );
      }
      if (framesAfterStartup === TARGET_FRAMES) {
        quitIssued = true;
        jtask.log(
          "[boot-headless] PASS frames=" +
            String(framesAfterStartup) +
            " mem_used=" +
            String(mem.memory_used_size),
        );
        app_quit(0);
      }
    }
  },
  FrameStagePriority.TICK,
  "BootHeadless.Tick",
);
