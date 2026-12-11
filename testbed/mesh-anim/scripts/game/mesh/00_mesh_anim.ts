// Driver for testbed/mesh-anim.
//   scene (default): every frame submits several thousand instanced cubes in batches plus a
//     few hundred single mesh draws, while the host animates and draws one ozz skinned actor.
//     Checks, from the engine's own per-frame counters, that every request was drawn, and that
//     the actor's pose advances.
//   shot / shot-alt (window host only): the scene mode, with the actor's pose held at a fixed
//     time and one screenshot saved to shot_<mode>.png. The two modes differ only in the pose.
//   overflow-mesh / overflow-instanced / overflow-instances (F5): submit one request more than
//     a per-frame draw queue holds. The process must stop there and name the queue and limit.

declare const graphics: {
  create_mesh(
    positions: Float32Array,
    colors: Float32Array | null,
    uvs: Float32Array | null,
    indices: Int32Array,
    shaderType: number,
  ): number;
  create_quad_mesh(): number;
  draw_mesh_at(meshId: number, x: number, y: number, z: number, textureId: number, layer: number): void;
  draw_mesh_instanced(
    meshId: number,
    textureId: number,
    layer: number,
    transforms: Float32Array,
    colors: Float32Array | null,
    count: number,
  ): void;
};

declare const skinnedActor: {
  status(): { indices: number; updates: number; draws: number; joint: [number, number, number] };
  hold(seconds: number): void;
};

declare const testHost: {
  screenshot(path: string): void;
};

const MESH_QUEUE_LIMIT = 16384;
const INSTANCED_REQUEST_LIMIT = 1024;
const INSTANCE_POOL_LIMIT = 8192;

const INSTANCE_BATCHES = 6;
const INSTANCES_PER_BATCH = 1000;
const SINGLE_MESH_DRAWS = 300;
const TARGET_FRAMES = 90;
const POSE_FRAME_A = 10;
const POSE_FRAME_B = 40;
// Both after POSE_FRAME_B, so the pose check still sees the animation advance.
const SHOT_HOLD_FRAME = 50;
const SHOT_FRAME = 70;
const SHOT_POSE_SECONDS: Record<string, number> = { shot: 0.5, "shot-alt": 0.9 };
const NO_TEXTURE = -1;

let cubeMesh = -1;
let quadMesh = -1;
let tileMesh = -1;
let batchTransforms: Float32Array[] = [];
let batchColors: Float32Array[] = [];
let startupFinished = false;
let frame = 0;
let finished = false;
let poseA: [number, number, number] | null = null;

function createCubeMesh(): number {
  const positions = new Float32Array(8 * 3);
  const colors = new Float32Array(8 * 4);
  for (let i = 0; i < 8; i++) {
    const x = i & 1, y = (i >> 1) & 1, z = (i >> 2) & 1;
    positions.set([x - 0.5, y - 0.5, z - 0.5], i * 3);
    colors.set([0.3 + 0.7 * x, 0.3 + 0.7 * y, 0.3 + 0.7 * z, 1], i * 4);
  }
  const indices = new Int32Array([
    0, 2, 1, 1, 2, 3, // z = -0.5
    4, 5, 6, 5, 7, 6, // z = +0.5
    0, 1, 4, 1, 5, 4, // y = -0.5
    2, 6, 3, 3, 6, 7, // y = +0.5
    0, 4, 2, 2, 4, 6, // x = -0.5
    1, 3, 5, 3, 7, 5, // x = +0.5
  ]);
  return graphics.create_mesh(positions, colors, null, indices, 0);
}

// A vertex-coloured floor tile for the single mesh draws: the engine's unit quad is textured
// and shows nothing without a texture.
function createTileMesh(): number {
  const h = 0.4;
  const positions = new Float32Array([-h, 0, -h, -h, 0, h, h, 0, h, h, 0, -h]);
  const colors = new Float32Array([
    0.85, 0.75, 0.45, 1,
    0.55, 0.5, 0.35, 1,
    0.85, 0.75, 0.45, 1,
    0.95, 0.9, 0.7, 1,
  ]);
  // Same winding as the engine's unit quad (faces +y).
  return graphics.create_mesh(positions, colors, null, new Int32Array([0, 3, 2, 0, 2, 1]), 0);
}

function buildInstanceBatch(batch: number, count: number): [Float32Array, Float32Array] {
  const transforms = new Float32Array(count * 16);
  const colors = new Float32Array(count * 4);
  const side = Math.ceil(Math.sqrt(count));
  for (let i = 0; i < count; i++) {
    const o = i * 16;
    const scale = 0.12;
    transforms[o] = scale;
    transforms[o + 5] = scale;
    transforms[o + 10] = scale;
    transforms[o + 15] = 1;
    transforms[o + 12] = ((i % side) - side / 2) * 0.25;
    transforms[o + 13] = batch * 0.5;
    transforms[o + 14] = (Math.floor(i / side) - side / 2) * 0.25;
    colors.set([((batch + 1) % 3) / 2, ((batch + 2) % 3) / 2, (i % 7) / 6, 1], i * 4);
  }
  return [transforms, colors];
}

function fail(reason: string): void {
  finished = true;
  jtask.log.error("[mesh-anim] FAILED: " + reason);
  app_quit(1);
}

function drawScene(): void {
  for (let b = 0; b < INSTANCE_BATCHES; b++) {
    graphics.draw_mesh_instanced(cubeMesh, NO_TEXTURE, 0, batchTransforms[b], batchColors[b], INSTANCES_PER_BATCH);
  }
  for (let i = 0; i < SINGLE_MESH_DRAWS; i++) {
    graphics.draw_mesh_at(tileMesh, (i % 20) - 10, -0.2, Math.floor(i / 20) - 7, NO_TEXTURE, 0);
  }
}

function checkScene(): void {
  // Counters describe the frame before this one.
  const dc = diag.dcBreakdown();
  if (dc.inst !== INSTANCE_BATCHES || dc.mesh0 !== SINGLE_MESH_DRAWS) {
    fail(
      `frame ${frame}: drew ${dc.inst} instanced requests and ${dc.mesh0} meshes, ` +
        `submitted ${INSTANCE_BATCHES} and ${SINGLE_MESH_DRAWS}`,
    );
    return;
  }
  const actor = skinnedActor.status();
  if (actor.indices <= 0 || actor.updates < frame - 1 || actor.draws < frame - 1) {
    fail(`frame ${frame}: skinned actor ${JSON.stringify(actor)}`);
    return;
  }
  if (frame === POSE_FRAME_A) {
    poseA = actor.joint;
  }
  if (frame === POSE_FRAME_B) {
    const a = poseA as [number, number, number];
    const moved = Math.hypot(actor.joint[0] - a[0], actor.joint[1] - a[1], actor.joint[2] - a[2]);
    if (!(moved > 1e-4) || !actor.joint.every(Number.isFinite)) {
      fail(`skinned actor pose did not advance between frames ${POSE_FRAME_A} and ${POSE_FRAME_B}: ${JSON.stringify(a)} -> ${JSON.stringify(actor.joint)}`);
      return;
    }
    jtask.log(`[mesh-anim] skinned actor joint moved ${moved.toFixed(4)} units over ${POSE_FRAME_B - POSE_FRAME_A} frames`);
  }
  const shotPose = SHOT_POSE_SECONDS[globalThis.__RUN_MODE__];
  if (shotPose !== undefined) {
    if (frame === SHOT_HOLD_FRAME) skinnedActor.hold(shotPose);
    if (frame === SHOT_FRAME) testHost.screenshot(`shot_${globalThis.__RUN_MODE__}.png`);
  }
  if (frame === TARGET_FRAMES) {
    finished = true;
    jtask.log(
      `[mesh-anim] PASS frames=${frame} instances_per_frame=${INSTANCE_BATCHES * INSTANCES_PER_BATCH} ` +
        `instanced_requests=${dc.inst} mesh_draws=${dc.mesh0} ` +
        `actor_indices=${actor.indices} actor_draws=${actor.draws}`,
    );
    app_quit(0);
  }
}

function overflow(mode: string): void {
  if (mode === "overflow-mesh") {
    for (let i = 0; i < MESH_QUEUE_LIMIT + 1; i++) {
      graphics.draw_mesh_at(quadMesh, i % 128, 0, Math.floor(i / 128), NO_TEXTURE, 0);
    }
  } else if (mode === "overflow-instanced") {
    for (let i = 0; i < INSTANCED_REQUEST_LIMIT + 1; i++) {
      graphics.draw_mesh_instanced(cubeMesh, NO_TEXTURE, 0, batchTransforms[0], batchColors[0], 1);
    }
  } else if (mode === "overflow-instances") {
    const [transforms, colors] = buildInstanceBatch(0, INSTANCE_POOL_LIMIT + 1);
    graphics.draw_mesh_instanced(cubeMesh, NO_TEXTURE, 0, transforms, colors, INSTANCE_POOL_LIMIT + 1);
  } else {
    fail("unknown mode " + mode);
    return;
  }
  // Reaching this line means the request past the limit was accepted or dropped.
  finished = true;
  jtask.log.error(`[mesh-anim] OVERFLOW NOT DETECTED mode=${mode}`);
  app_quit(0);
}

StartupFlow.registerStartupSteps([
  function* () {
    yield;
    for (let b = 0; b < INSTANCE_BATCHES; b++) {
      const [transforms, colors] = buildInstanceBatch(b, INSTANCES_PER_BATCH);
      batchTransforms.push(transforms);
      batchColors.push(colors);
    }
    startupFinished = true;
    jtask.log(`[mesh-anim] startup finished (mode=${globalThis.__RUN_MODE__})`);
  },
]);

FrameStageCallbacks.register(
  function (_dt: number) {
    if (!startupFinished || finished) return;
    frame += 1;
    if (cubeMesh < 0) {
      // Mesh buffers are GPU resources: they can only be created on the thread that renders.
      cubeMesh = createCubeMesh();
      quadMesh = graphics.create_quad_mesh();
      tileMesh = createTileMesh();
    }
    coord.push_world_space();
    const mode = globalThis.__RUN_MODE__ || "scene";
    if (mode === "scene" || mode in SHOT_POSE_SECONDS) {
      if (frame >= 3) checkScene();
      if (!finished) drawScene();
    } else if (frame === 3) {
      overflow(mode);
    }
  },
  FrameStagePriority.WORLD_LAYER_1,
  "MeshAnim.Draw",
);
