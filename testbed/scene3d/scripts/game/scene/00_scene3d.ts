// Driver for testbed/scene3d.
//   shot:     a ground slab, a ring of rotated boxes and a tower under the sun; one screenshot.
//   shot-alt: the sun from the other side, so the picture must differ.
//   stress:   100,000 boxes in view; prints the average frame interval and the module's CPU time.

declare const testHost: { screenshot(path: string): void; wall_ms(): number };

const SHOT_FRAME = 20;
const SHOT_END = 30;
const STRESS_BOXES = 100000;
const STRESS_WARMUP = 30;
const STRESS_FRAMES = 120;

let started = false;
let frame = 0;
let finished = false;
let stressStart = 0;
let stressPrepare = 0;

function boxArray(count: number): Float32Array {
  return new Float32Array(count * scene3d.BOX_FLOATS);
}

function putBox(data: Float32Array, i: number, pos: number[], half: number[], quat: number[], color: number[]): void {
  const o = i * scene3d.BOX_FLOATS;
  data.set(pos, o);
  data.set(half, o + 3);
  data.set(quat, o + 6);
  data.set(color, o + 10);
}

function buildShotScene(): void {
  const count = 1 + 12 + 5;
  const data = boxArray(count);
  let i = 0;
  putBox(data, i++, [0, -0.25, 0], [20, 0.25, 20], [0, 0, 0, 1], [0.4, 0.5, 0.38, 1]);
  for (let k = 0; k < 12; k++) {
    const a = (k / 12) * Math.PI * 2;
    // Each box of the ring turns about the y axis to face the centre.
    putBox(data, i++, [Math.cos(a) * 6, 0.6, Math.sin(a) * 6], [0.9, 0.6, 0.3],
      [0, Math.sin(-a / 2), 0, Math.cos(-a / 2)], [0.5 + 0.5 * Math.cos(a), 0.55, 0.5 + 0.5 * Math.sin(a), 1]);
  }
  for (let k = 0; k < 5; k++) {
    const s = 1.2 - k * 0.2;
    putBox(data, i++, [0, s + k * 1.6, 0], [s, s * 0.6, s], [0, Math.sin(k * 0.2), 0, Math.cos(k * 0.2)], [0.9, 0.85 - k * 0.1, 0.3 + k * 0.12, 1]);
  }
  scene3d.set_boxes(data, count);
  scene3d.set_shadow_range(14);
  scene3d.set_camera(10, 7, 12, 0, 2, 0);
}

function buildStressScene(): void {
  const data = boxArray(STRESS_BOXES);
  const side = Math.ceil(Math.sqrt(STRESS_BOXES / 4));
  for (let i = 0; i < STRESS_BOXES; i++) {
    const layer = i % 4, cell = (i - layer) / 4;
    const x = (cell % side) - side / 2, z = Math.floor(cell / side) - side / 2;
    putBox(data, i, [x * 1.5, 0.4 + layer * 1.0, z * 1.5], [0.4, 0.4, 0.4], [0, 0, 0, 1],
      [0.3 + 0.7 * ((cell % 7) / 6), 0.3 + 0.7 * ((cell % 5) / 4), 0.4 + 0.15 * layer, 1]);
  }
  scene3d.set_boxes(data, STRESS_BOXES);
  scene3d.set_shadow_range(160);
  scene3d.set_camera(175, 140, 220, 0, 0, 0, 55, 1, 1000);
}

StartupFlow.registerStartupSteps([
  function* () {
    yield;
    const mode = globalThis.__RUN_MODE__;
    if (mode === "stress") buildStressScene();
    else buildShotScene();
    if (mode === "shot-alt") scene3d.set_sun(-0.5, 0.6, -0.4, 0.75, 0.75, 0.75, 0.3);
    else scene3d.set_sun(0.4, 0.8, 0.3, 0.75, 0.75, 0.75, 0.3);
    started = true;
    jtask.log(`[scene3d] startup finished (mode=${mode})`);
  },
]);

FrameStageCallbacks.register(
  function (_dt: number) {
    if (!started || finished) return;
    frame += 1;
    const mode = globalThis.__RUN_MODE__;
    const stats = scene3d.stats();
    if (mode === "stress") {
      if (frame === STRESS_WARMUP) stressStart = testHost.wall_ms();
      if (frame > STRESS_WARMUP) stressPrepare += stats.prepare_ms;
      if (frame === STRESS_WARMUP + STRESS_FRAMES) {
        finished = true;
        const interval = (testHost.wall_ms() - stressStart) / STRESS_FRAMES;
        if (stats.drawn !== STRESS_BOXES) {
          jtask.log.error(`[scene3d] FAIL stress drew ${stats.drawn} of ${STRESS_BOXES}`);
          app_quit(1);
          return;
        }
        jtask.log(`[scene3d] PASS stress boxes=${stats.boxes} drawn=${stats.drawn} shadow_casters=${stats.shadow_casters} frame_interval_ms=${interval.toFixed(2)} prepare_ms=${(stressPrepare / STRESS_FRAMES).toFixed(2)}`);
        app_quit(0);
      }
      return;
    }
    if (frame === SHOT_FRAME) testHost.screenshot(`shot_${mode}.png`);
    if (frame === SHOT_END) {
      finished = true;
      if (stats.boxes !== 18 || stats.drawn !== 18) {
        jtask.log.error(`[scene3d] FAIL ${JSON.stringify(stats)}`);
        app_quit(1);
        return;
      }
      jtask.log(`[scene3d] PASS frames=${frame} boxes=${stats.boxes} drawn=${stats.drawn} shadow_casters=${stats.shadow_casters}`);
      app_quit(0);
    }
  },
  FrameStagePriority.TICK,
  "Scene3d.Frame",
);
