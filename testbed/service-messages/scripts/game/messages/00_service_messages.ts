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

declare const seriTest: {
  checkMalformedBounds(): boolean;
};

const PEER_COUNT = 8;
const ROUNDS_PER_PEER = 10000; // 10,000 requests + 10,000 responses = 20,000 unpacks per service
const POST_OOM_ROUNDS = 500;
const MEMHOG_LIMIT_BYTES = 16 * 1024 * 1024;

let driverStarted = false;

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

  // Phase 1: 8-service concurrent shared-ref + cyclic message pressure test (F2)
  runParallelPeerBurst(peerAddrs, ROUNDS_PER_PEER);

  if (mode !== "f2-only") {
    // Phase 2: empty array preservation + unsupported type errors + bounds (F14 & F2.4)
    verifyF14Protocol(peerAddrs[0]);

    // Phase 3: 16 MiB service memory limit termination & sibling survival (F3)
    verifyF3Memlimit(peerAddrs);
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
