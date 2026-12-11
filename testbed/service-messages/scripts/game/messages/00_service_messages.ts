// Driver for testbed/service-messages:
//   Phase 1 (F2): 8 worker services concurrently exchange messages with shared
//                 references, ancestor cycles, and >32-ref overflow tables
//                 (10,000 outbound + ~10,000 inbound = 20,000 unpacks per service).
//   Phase 2 (F14): empty arrays preserve Array identity/type across pack/unpack;
//                  unsupported types (Symbol, BigInt, Function) throw on pack;
//                  malformed TYPE_REF bounds (id == ref_count) fail cleanly.
//   Phase 3 (F3): a 9th service with jtask.memlimit(16 MiB) allocates endlessly,
//                 gets terminated and reported, and the 8 peer services continue
//                 exchanging cyclic/shared-ref messages afterwards.
//   Phase 4 (F8): 100 file loads are requested from the loader service at once and
//                 every reply is held until all have arrived, then each buffer is
//                 collected and compared byte for byte; handles are single-use and
//                 unknown handles are rejected; the 8 peer services read and collect
//                 files directly on their own worker threads at the same time.
//   Startup  (F8): the engine loader routine (load_for_game -> file_loaded) delivers
//                  a summary file and its follow-up files, including a missing one.

declare const seriTest: {
  checkMalformedBounds(): boolean;
};

declare const loader: {
  read(path: string): { handle: number; size: number } | undefined;
  take_string(handle: number): string;
  write_string(path: string, content: string): number;
};

interface LoadFixture {
  path: string;
  text: string;
  bytes: number;
}

interface LoadReply {
  handle: number;
  size: number;
}

const PEER_COUNT = 8;
const ROUNDS_PER_PEER = 10000; // 10,000 requests + 10,000 responses = 20,000 unpacks per service
const POST_OOM_ROUNDS = 500;
const MEMHOG_LIMIT_BYTES = 16 * 1024 * 1024;
const LOAD_FILE_COUNT = 100;
const LOAD_PEER_ROUNDS = 300; // per peer, 3 files per round = 900 direct read/collect cycles
const ROUTINE_BASE = "f8_routine_";
const ROUTINE_ITEM_COUNT = 6;
const ROUTINE_MISSING_INDEX = 3;

let driverStarted = false;
const routineSeen: number[] = [];
let routineSummarySeen = false;

Loader.registerSummaryHandler({
  name: "summary.json",
  handler: function (data: unknown) {
    const summary = data as { kind: string; count: number };
    if (summary.kind !== "f8-routine-summary" || summary.count !== ROUTINE_ITEM_COUNT) {
      throw new Error("[service-messages] F8 routine: corrupted summary " + JSON.stringify(data));
    }
    routineSummarySeen = true;
    for (let i = 0; i < summary.count; i++) {
      Loader.addFile(Loader.basePath() + "item_" + i + ".json", function (item: unknown) {
        const entry = item as { index: number; payload: string };
        if (entry.index !== i || entry.payload !== routinePayload(i)) {
          throw new Error("[service-messages] F8 routine: item " + i + " got " + JSON.stringify(item));
        }
        routineSeen.push(i);
      });
    }
  },
});

function routinePayload(i: number): string {
  return ("routine-" + i + "-数据;").repeat(50 + i * 400);
}

function writeFixture(path: string, text: string, bytes: number): void {
  const written = loader.write_string(path, text);
  if (written !== bytes) {
    throw new Error(`[service-messages] F8 fixture ${path}: wrote ${written} bytes, expected ${bytes}`);
  }
}

function writeRoutineFixtures(): void {
  const summary = JSON.stringify({ kind: "f8-routine-summary", count: ROUTINE_ITEM_COUNT });
  writeFixture(ROUTINE_BASE + "summary.json", summary, summary.length);
  for (let i = 0; i < ROUTINE_ITEM_COUNT; i++) {
    if (i === ROUTINE_MISSING_INDEX) continue; // never written: the routine must skip it and go on
    const text = JSON.stringify({ index: i, payload: routinePayload(i) });
    // Each repeat holds two CJK characters, 3 bytes apiece in UTF-8.
    writeFixture(ROUTINE_BASE + "item_" + i + ".json", text, text.length + (50 + i * 400) * 4);
  }
}

function verifyRoutineResult(): void {
  const expected: number[] = [];
  for (let i = 0; i < ROUTINE_ITEM_COUNT; i++) {
    if (i !== ROUTINE_MISSING_INDEX) expected.push(i);
  }
  if (!routineSummarySeen || routineSeen.join(",") !== expected.join(",")) {
    throw new Error(
      `[service-messages] F8 routine: summary=${routineSummarySeen} handled=[${routineSeen.join(",")}] expected=[${expected.join(",")}]`,
    );
  }
  jtask.log("[service-messages] F8 loader routine (summary + follow-up files + missing file) PASS");
}

function expectTypeError(label: string, fn: () => unknown): void {
  let threw = false;
  try {
    fn();
  } catch (err) {
    if (!(err instanceof TypeError)) {
      throw new Error(
        `[service-messages] expected TypeError for ${label}, got: ${String(err)}`,
      );
    }
    threw = true;
  }
  if (!threw) {
    throw new Error(`[service-messages] expected TypeError for ${label}, but call succeeded`);
  }
}

function runParallelPeerBurst(peerAddrs: number[], rounds: number): void {
  const tasks = peerAddrs.map((addr, idx) => ({
    id: `peer-${idx}`,
    func: () => jtask.call(addr, "run_burst", rounds)[0],
  }));
  for (const [task, res] of jtask.parallel(tasks)) {
    if (res.error) {
      throw new Error(
        `[service-messages] parallel burst failed on ${String(task.id)}: ${String(res.error)}`,
      );
    }
  }
}

function verifyF14Protocol(peerAddr: number): void {
  const sharedEmpty: unknown[] = [];
  const nestedEmpty: unknown[] = [[], { innerEmpty: [], innerObj: {} }];
  const [echoed] = jtask.call(peerAddr, "echo_shapes", {
    topEmpty: [],
    sharedEmptyA: sharedEmpty,
    sharedEmptyB: sharedEmpty,
    plainEmptyObj: {},
    nested: nestedEmpty,
  }) as [
    {
      topEmpty: unknown[];
      sharedEmptyA: unknown[];
      sharedEmptyB: unknown[];
      plainEmptyObj: Record<string, unknown>;
      nested: [unknown[], { innerEmpty: unknown[]; innerObj: Record<string, unknown> }];
    },
  ];

  if (!Array.isArray(echoed.topEmpty) || echoed.topEmpty.length !== 0) {
    throw new Error("[service-messages] F14 failed: empty array unpacked as non-array");
  }
  if (
    !Array.isArray(echoed.sharedEmptyA) ||
    echoed.sharedEmptyA.length !== 0 ||
    echoed.sharedEmptyA !== echoed.sharedEmptyB
  ) {
    throw new Error("[service-messages] F14 failed: shared empty array lost identity or type");
  }
  if (Array.isArray(echoed.plainEmptyObj) || Object.keys(echoed.plainEmptyObj).length !== 0) {
    throw new Error("[service-messages] F14 failed: empty object corrupted");
  }
  if (
    !Array.isArray(echoed.nested) ||
    !Array.isArray(echoed.nested[0]) ||
    echoed.nested[0].length !== 0 ||
    !Array.isArray(echoed.nested[1].innerEmpty) ||
    echoed.nested[1].innerEmpty.length !== 0 ||
    Array.isArray(echoed.nested[1].innerObj)
  ) {
    throw new Error("[service-messages] F14 failed: nested empty arrays/objects corrupted");
  }

  // Unsupported types must throw TypeError rather than silently writing null/{}
  expectTypeError("Symbol top-level", () => jtask.pack(Symbol("unsupported")));
  expectTypeError("BigInt top-level", () => jtask.pack(12345678901234567890n));
  expectTypeError("Function top-level", () => jtask.pack(function unsupportedFn() {}));
  expectTypeError("Nested Symbol property", () => jtask.pack({ ok: 1, bad: Symbol("nested") }));
  expectTypeError("Nested Function property", () => jtask.pack({ ok: 1, fn: () => 42 }));

  if (!seriTest.checkMalformedBounds()) {
    throw new Error("[service-messages] F2 bounds check returned false");
  }
  jtask.log("[service-messages] F14 + F2 malformed-bounds checks PASS");
}

function verifyF3Memlimit(peerAddrs: number[]): void {
  const [hogAddr] = jtask.spawn("memhog_service") as [number];
  const [limitInfo] = jtask.call(hogAddr, "set_limit", MEMHOG_LIMIT_BYTES) as [
    { prev: number; limit: number },
  ];
  if (limitInfo.prev !== 0 || limitInfo.limit !== MEMHOG_LIMIT_BYTES) {
    throw new Error(
      `[service-messages] unexpected memlimit return: prev=${limitInfo.prev} limit=${limitInfo.limit}`,
    );
  }
  const [pong] = jtask.call(hogAddr, "ping", 41) as [number];
  if (pong !== 42) {
    throw new Error(`[service-messages] memhog ping failed before OOM: ${pong}`);
  }

  // Trigger runaway allocation: memhog_service must hit its 16 MiB limit, terminate,
  // and reject the in-flight RPC without killing the process or sibling services.
  let oomRejected = false;
  try {
    jtask.call(hogAddr, "allocate_forever");
  } catch (err) {
    oomRejected = true;
    jtask.log("[service-messages] memhog in-flight call rejected as expected: " + String(err));
  }
  if (!oomRejected) {
    throw new Error("[service-messages] F3 failed: memhog allocate_forever returned without error");
  }

  // Wait briefly if root is finishing close_service, then confirm hogAddr is dead.
  let confirmedDead = false;
  for (let attempt = 0; attempt < 50; attempt++) {
    try {
      jtask.call(hogAddr, "ping", 1);
    } catch (_err) {
      confirmedDead = true;
      break;
    }
    jtask.sleep(1);
  }
  if (!confirmedDead) {
    throw new Error("[service-messages] F3 failed: memhog_service remained alive after exceeding 16 MiB");
  }

  // Confirm all 8 sibling services continue exchanging cyclic/shared-ref messages normally.
  runParallelPeerBurst(peerAddrs, POST_OOM_ROUNDS);
  jtask.log("[service-messages] F3 16 MiB memlimit isolation + sibling survival PASS");
}

function textDigest(text: string): number {
  let h = 0x811c9dc5;
  for (let i = 0; i < text.length; i++) {
    h = Math.imul(h ^ text.charCodeAt(i), 0x01000193) >>> 0;
  }
  return h;
}

function buildLoadFixtures(): LoadFixture[] {
  const fixtures: LoadFixture[] = [];
  for (let i = 0; i < LOAD_FILE_COUNT; i++) {
    // Every 10th file is larger than 1 MiB, so buffers of very different sizes are outstanding together.
    const repeat = i % 10 === 9 ? 60000 + i * 13 : 4 + i;
    const unit = `[${i}:数据-${(i * 2654435761) >>> 0}]`;
    const text = JSON.stringify({ index: i, payload: unit.repeat(repeat) });
    const bytes = text.length + repeat * 4; // two CJK characters per unit, 3 bytes apiece in UTF-8
    const path = `f8_load_${i}.json`;
    writeFixture(path, text, bytes);
    fixtures.push({ path, text, bytes });
  }
  return fixtures;
}

function expectRejectedHandle(label: string, handle: number): void {
  let message_text = "";
  try {
    loader.take_string(handle);
  } catch (err) {
    message_text = String(err);
  }
  if (message_text.indexOf("loader.take_string") < 0) {
    throw new Error(`[service-messages] F8 failed: ${label} handle ${handle} was not rejected (${message_text})`);
  }
}

function verifyF8ConcurrentLoads(peerAddrs: number[]): void {
  const loaderId = message.get_service("loader");
  if (!loaderId) {
    throw new Error("[service-messages] F8 failed: loader service not registered");
  }
  const fixtures = buildLoadFixtures();

  const replies: (LoadReply | undefined)[] = [];
  const tasks = fixtures.map((fixture, index) => ({
    id: index,
    func: () => jtask.call(loaderId, "load", { path: fixture.path })[0],
  }));
  for (const [task, res] of jtask.parallel(tasks)) {
    if (res.error) {
      throw new Error(`[service-messages] F8 load request ${String(task.id)} failed: ${String(res.error)}`);
    }
    replies[task.id as number] = res[0] as LoadReply;
  }

  // All 100 buffers are outstanding now. Collect them last-to-first.
  for (let i = LOAD_FILE_COUNT - 1; i >= 0; i--) {
    const reply = replies[i];
    if (!reply || typeof reply.handle !== "number" || reply.size !== fixtures[i].bytes) {
      throw new Error(
        `[service-messages] F8 failed: file ${i} reply ${JSON.stringify(reply)} expected size ${fixtures[i].bytes}`,
      );
    }
    const text = loader.take_string(reply.handle);
    if (text !== fixtures[i].text) {
      throw new Error(
        `[service-messages] F8 failed: file ${i} content mismatch (got ${text.length} chars starting ${JSON.stringify(text.slice(0, 40))})`,
      );
    }
  }

  expectRejectedHandle("already collected", (replies[0] as LoadReply).handle);
  expectRejectedHandle("zero", 0);
  expectRejectedHandle("negative", -1);
  expectRejectedHandle("never issued", 2 ** 40);
  expectRejectedHandle("NaN", NaN);

  for (const removed of ["get_string", "get_size", "free"]) {
    if (removed in loader) {
      throw new Error(`[service-messages] F8 failed: loader.${removed} is still exposed`);
    }
  }

  const [missing] = jtask.call(loaderId, "load", { path: "f8_load_missing.json" });
  if (missing != null || loader.read("f8_load_missing.json") !== undefined) {
    throw new Error("[service-messages] F8 failed: missing file did not report absence");
  }

  // Direct read + collect on 8 worker threads at once (the pending table is shared process state).
  const small = fixtures
    .filter((_fixture, index) => index % 10 !== 9)
    .map((fixture) => ({
      path: fixture.path,
      bytes: fixture.bytes,
      length: fixture.text.length,
      digest: textDigest(fixture.text),
    }));
  const burst = peerAddrs.map((addr, idx) => ({
    id: `peer-${idx}`,
    func: () => jtask.call(addr, "load_burst", small, LOAD_PEER_ROUNDS)[0],
  }));
  for (const [task, res] of jtask.parallel(burst)) {
    if (res.error) {
      throw new Error(`[service-messages] F8 direct load burst failed on ${String(task.id)}: ${String(res.error)}`);
    }
    if (res[0] !== LOAD_PEER_ROUNDS * 3) {
      throw new Error(`[service-messages] F8 direct load burst on ${String(task.id)} verified ${String(res[0])} files`);
    }
  }
  jtask.log(
    `[service-messages] F8 ${LOAD_FILE_COUNT} concurrent loads + ${PEER_COUNT}x${LOAD_PEER_ROUNDS * 3} cross-thread loads PASS`,
  );
}

function runSuite(): void {
  const mode = globalThis.__RUN_MODE__ || "full";
  jtask.log(`[service-messages] starting suite (mode=${mode}, peers=${PEER_COUNT})`);

  const peerAddrs: number[] = [];
  for (let i = 0; i < PEER_COUNT; i++) {
    const [addr] = jtask.spawn("peer_service") as [number];
    peerAddrs.push(addr);
  }
  for (let i = 0; i < PEER_COUNT; i++) {
    jtask.call(peerAddrs[i], "configure", i, peerAddrs);
  }

  if (mode === "load-only") {
    verifyRoutineResult();
    verifyF8ConcurrentLoads(peerAddrs);
    jtask.log(`[service-messages] ALL CHECKS PASSED peers=${PEER_COUNT} mode=${mode}`);
    jtask.mainthread_run(function () {
      app_quit(0);
    });
    return;
  }

  // Phase 1: 8-service concurrent shared-ref + cyclic message pressure test (F2)
  runParallelPeerBurst(peerAddrs, ROUNDS_PER_PEER);

  if (mode !== "f2-only") {
    // Phase 2: empty array preservation + unsupported type errors + bounds (F14 & F2.4)
    verifyF14Protocol(peerAddrs[0]);

    // Phase 3: 16 MiB service memory limit termination & sibling survival (F3)
    verifyF3Memlimit(peerAddrs);

    // Phase 4: per-read file buffers handed over with the message (F8)
    verifyRoutineResult();
    verifyF8ConcurrentLoads(peerAddrs);
  }

  let totalUnpacked = 0;
  const expectedPerPeer =
    mode === "f2-only" ? ROUNDS_PER_PEER * 2 : (ROUNDS_PER_PEER + POST_OOM_ROUNDS) * 2;
  for (let i = 0; i < PEER_COUNT; i++) {
    const [st] = jtask.call(peerAddrs[i], "stats") as [
      { peer: number; completedCalls: number; handledRequests: number; totalUnpacked: number },
    ];
    if (st.completedCalls < expectedPerPeer / 2) {
      throw new Error(
        `[service-messages] peer ${i} completedCalls=${st.completedCalls} < ${expectedPerPeer / 2}`,
      );
    }
    totalUnpacked += st.totalUnpacked;
  }

  jtask.log(
    `[service-messages] ALL CHECKS PASSED peers=${PEER_COUNT} total_unpacked=${totalUnpacked} mode=${mode}`,
  );
  jtask.mainthread_run(function () {
    app_quit(0);
  });
}

StartupFlow.registerStartupSteps([
  function* () {
    yield;
    if (driverStarted) return;
    driverStarted = true;
    if (globalThis.__RUN_MODE__ !== "f2-only") {
      writeRoutineFixtures();
      yield* G.loader_runRoutine(ROUTINE_BASE, null);
    }
    // Top-level test runner fork: uncaught fork exceptions in jtask only log to
    // the worker error stream without stopping the headless host, so propagate
    // any assertion failure directly to a non-zero process exit (app_quit(1)).
    jtask.fork(function () {
      try {
        runSuite();
      } catch (err) {
        jtask.log.error("[service-messages] SUITE FAILED: " + String(err));
        jtask.mainthread_run(function () {
          app_quit(1);
        });
        throw err;
      }
    });
  },
]);
