// Driver for testbed/splat-neutral. The host (src/main.c) builds the scene and draws it every
// frame; this script picks the sun for the run mode, asks for one screenshot and quits.
//   shot:     the sun of the expected image.
//   shot-alt: the sun on the other side, so the picture must differ.

declare const neutralScene: {
  sun(phase: number): void;
  stats(): { splats: number; splats_drawn: number; art_w: number; art_h: number; scale: number };
};

declare const testHost: {
  screenshot(path: string): void;
};

const SUN_PHASE: Record<string, number> = { shot: 0.4, "shot-alt": 0.62 };
const SHOT_FRAME = 30;
const TARGET_FRAMES = 45;

let startupFinished = false;
let frame = 0;
let finished = false;

function fail(message: string): void {
  finished = true;
  jtask.log.error(`[splat-neutral] FAIL ${message}`);
  app_quit(1);
}

StartupFlow.registerStartupSteps([
  function* () {
    yield;
    startupFinished = true;
    jtask.log(`[splat-neutral] startup finished (mode=${globalThis.__RUN_MODE__})`);
  },
]);

FrameStageCallbacks.register(
  function (_dt: number) {
    if (!startupFinished || finished) return;
    frame += 1;
    const mode = globalThis.__RUN_MODE__;
    const phase = SUN_PHASE[mode];
    if (phase === undefined) {
      fail("unknown mode " + mode);
      return;
    }
    if (frame === 1) neutralScene.sun(phase);
    if (frame < 3) return;
    // The counters describe the frame before this one.
    const stats = neutralScene.stats();
    if (stats.splats <= 0 || stats.splats_drawn !== stats.splats || stats.art_w !== 320 || stats.art_h !== 180 || stats.scale !== 2) {
      fail(`frame ${frame}: ${JSON.stringify(stats)}`);
      return;
    }
    if (frame === SHOT_FRAME) testHost.screenshot(`shot_${mode}.png`);
    if (frame === TARGET_FRAMES) {
      finished = true;
      jtask.log(
        `[splat-neutral] PASS frames=${frame} splats=${stats.splats} art=${stats.art_w}x${stats.art_h} scale=${stats.scale} sun_phase=${phase}`,
      );
      app_quit(0);
    }
  },
  FrameStagePriority.WORLD_LAYER_1,
  "SplatNeutral.Frame",
);
