// Driver for testbed/server-headless: 200 loose boxes on a fixed floor, simulated for 10,000
// fixed steps by SimStepCallbacks on a host without renderer or audio. A box is thrown into the
// pile every 500 steps so the world never falls asleep for good.
const STEPS = 10000;
let ready = false;
let done = false;
let stepSecondsSeen = 0;

StartupFlow.registerStartupSteps([
  function* () {
    yield;
    physics.reset();
    physics.add_box(0, -0.5, 0, 0, 0, 0, 1, 40, 0.5, 40, false);
    for (let i = 0; i < 200; i++) {
      const col = i % 10, row = Math.floor(i / 10);
      physics.add_box(col * 1.05 - 5 + (row % 2) * 0.3, 0.5 + row * 1.0, 0, 0, 0, 0, 1, 0.5, 0.5, 0.5, true);
    }
    ready = true;
    jtask.log("[server-headless] startup finished");
  },
]);

SimStepCallbacks.register(function (stepSeconds: number) {
  if (!ready || done) return;
  stepSecondsSeen = stepSeconds;
  const n = physics.step_count();
  if (n % 500 === 0) {
    const thrown = physics.add_box(-12, 3 + (n / 500) % 5, 0, 0, 0, 0, 1, 0.5, 0.5, 0.5, true);
    physics.set_velocity(thrown, 18, 2, 0);
  }
  physics.update(stepSeconds, 1);
  if (physics.step_count() < STEPS) return;
  done = true;
  const stats = physics.stats();
  const fine = SimStepCallbacks.steps >= STEPS && Math.abs(stepSecondsSeen - 1 / 60) < 1e-9 &&
    typeof graphics === "undefined" && typeof scene3d === "undefined" && typeof draw === "undefined";
  if (!fine) {
    jtask.log.error(`[server-headless] FAIL sim_steps=${SimStepCallbacks.steps} step=${stepSecondsSeen} graphics=${typeof graphics}`);
    app_quit(1);
    return;
  }
  jtask.log(`[server-headless] PASS steps=${physics.step_count()} bodies=${stats.bodies} hash=${physics.state_hash()}`);
  app_quit(0);
}, "ServerHeadless.Step");
