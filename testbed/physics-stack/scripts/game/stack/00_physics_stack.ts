// Driver for testbed/physics-stack: 1,000 loose boxes in 40 towers of 25 on a fixed floor, each
// tower slightly out of line so the stacks settle and some topple. Runs 600 fixed steps, ten a
// frame, and prints a hash of the final state, how many boxes are still moving, and the slowest
// and average step. The Makefile runs it twice and requires the same hash.
const TOWERS = 40;
const PER_TOWER = 25;
const STEPS = 600;

let started = false;
let done = false;
let slowest = 0;
let total = 0;
let activeAtPeak = 0;

StartupFlow.registerStartupSteps([
  function* () {
    yield;
    physics.reset();
    physics.add_box(0, -0.5, 0, 0, 0, 0, 1, 60, 0.5, 60, false);
    for (let t = 0; t < TOWERS; t++) {
      const x = (t % 8) * 3 - 10.5, z = Math.floor(t / 8) * 3 - 6;
      for (let i = 0; i < PER_TOWER; i++) {
        // A lean that grows with the tower index: the first towers stand, the last ones fall.
        const lean = (t / TOWERS) * 0.035 * i;
        physics.add_box(x + lean, 0.5 + i * 1.0, z, 0, 0, 0, 1, 0.5, 0.5, 0.5, true);
      }
    }
    started = true;
    jtask.log(`[physics-stack] startup finished: ${physics.stats().bodies} bodies`);
  },
]);

FrameStageCallbacks.register(
  function (_dt: number) {
    if (!started || done) return;
    for (let i = 0; i < 10 && physics.step_count() < STEPS; i++) {
      physics.update(physics.STEP_SECONDS, 1);
      const stats = physics.stats();
      slowest = Math.max(slowest, stats.last_step_ms);
      total += stats.last_step_ms;
      activeAtPeak = Math.max(activeAtPeak, stats.active_bodies);
    }
    if (physics.step_count() < STEPS) return;
    done = true;
    const stats = physics.stats();
    if (stats.bodies !== TOWERS * PER_TOWER + 1) {
      jtask.log.error(`[physics-stack] FAIL ${JSON.stringify(stats)}`);
      app_quit(1);
      return;
    }
    jtask.log(`[physics-stack] PASS steps=${STEPS} bodies=${stats.bodies} most_active=${activeAtPeak} still_active=${stats.active_bodies} ` +
      `avg_step_ms=${(total / STEPS).toFixed(2)} slowest_step_ms=${slowest.toFixed(2)} hash=${physics.state_hash()}`);
    app_quit(0);
  },
  FrameStagePriority.TICK,
  "PhysicsStack.Frame",
);
