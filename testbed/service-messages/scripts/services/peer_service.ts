// Worker service exercising concurrent message serialization with shared references,
// multi-level ancestor cycles, overflow reference tables (>32 shared objects),
// empty-array type preservation, and unsupported-type rejection.

interface SharedLeaf {
  tag: string;
  sender: number;
  target: number;
  seq: number;
  checksum: number;
}

interface CyclicLevel2 {
  depth: number;
  backRoot: CyclicMessage | null;
  backLevel1: CyclicLevel1 | null;
  selfLevel2: CyclicLevel2 | null;
  leafRef: SharedLeaf;
}

interface CyclicLevel1 {
  depth: number;
  child: CyclicLevel2;
  backRoot: CyclicMessage | null;
  pairRef: [SharedLeaf, { mask: number }];
}

interface FanoutSlot {
  id: number;
  token: number;
}

interface CyclicMessage {
  kind: string;
  sender: number;
  target: number;
  seq: number;
  self: CyclicMessage | null;
  level1: CyclicLevel1;
  sharedA: SharedLeaf;
  sharedB: SharedLeaf;
  pairB: [SharedLeaf, { mask: number }];
  ring: unknown[];
  fanoutA: FanoutSlot[] | null;
  fanoutB: FanoutSlot[] | null;
}

function createService() {
const jtaskRef = globalThis.jtask;

let myIndex = -1;
let peerAddrs: number[] = [];
let handledRequests = 0;
let completedCalls = 0;

function buildCyclicMessage(
  kind: string,
  sender: number,
  target: number,
  seq: number,
): CyclicMessage {
  const leaf: SharedLeaf = {
    tag: `${kind}:${sender}->${target}`,
    sender,
    target,
    seq,
    checksum: sender * 1000003 + target * 9176 + seq,
  };
  const pair: [SharedLeaf, { mask: number }] = [leaf, { mask: (seq ^ 0x5a5a5a) >>> 0 }];

  const level2: CyclicLevel2 = {
    depth: 2,
    backRoot: null,
    backLevel1: null,
    selfLevel2: null,
    leafRef: leaf,
  };
  const level1: CyclicLevel1 = {
    depth: 1,
    child: level2,
    backRoot: null,
    pairRef: pair,
  };

  let fanoutA: FanoutSlot[] | null = null;
  let fanoutB: FanoutSlot[] | null = null;
  // Every 64th message packs 40 shared objects (> MAX_REFERENCE=32) to exercise
  // overflow hash table lookup and dynamic reference table growth during unpack.
  if ((seq & 63) === 0) {
    fanoutA = [];
    fanoutB = [];
    for (let k = 0; k < 40; k++) {
      const slot: FanoutSlot = { id: k, token: seq * 97 + k };
      fanoutA.push(slot);
      fanoutB.push(slot);
    }
  }

  const ring: unknown[] = [];
  ring.push(ring);

  const root: CyclicMessage = {
    kind,
    sender,
    target,
    seq,
    self: null,
    level1,
    sharedA: leaf,
    sharedB: leaf,
    pairB: pair,
    ring,
    fanoutA,
    fanoutB,
  };

  root.self = root;
  level1.backRoot = root;
  level2.backRoot = root;
  level2.backLevel1 = level1;
  level2.selfLevel2 = level2;

  return root;
}

function verifyCyclicMessage(
  msg: CyclicMessage,
  expectedKind: string,
  expectedSender: number,
  expectedTarget: number,
  expectedSeq: number,
): void {
  if (!msg || typeof msg !== "object") {
    throw new Error(`Invalid message root at peer ${myIndex} seq=${expectedSeq}`);
  }
  if (
    msg.kind !== expectedKind ||
    msg.sender !== expectedSender ||
    msg.target !== expectedTarget ||
    msg.seq !== expectedSeq
  ) {
    throw new Error(
      `Header mismatch at peer ${myIndex}: got (${msg.kind},${msg.sender},${msg.target},${msg.seq}) ` +
        `expected (${expectedKind},${expectedSender},${expectedTarget},${expectedSeq})`,
    );
  }

  // Ancestor cycle identity checks across depths 0, 1, 2
  if (msg.self !== msg) {
    throw new Error(`Broken root.self cycle at peer ${myIndex} seq=${expectedSeq}`);
  }
  if (!msg.level1 || msg.level1.depth !== 1 || msg.level1.backRoot !== msg) {
    throw new Error(`Broken level1.backRoot cycle at peer ${myIndex} seq=${expectedSeq}`);
  }
  const l2 = msg.level1.child;
  if (!l2 || l2.depth !== 2 || l2.backRoot !== msg || l2.backLevel1 !== msg.level1 || l2.selfLevel2 !== l2) {
    throw new Error(`Broken level2 ancestor cycles at peer ${myIndex} seq=${expectedSeq}`);
  }
  if (!Array.isArray(msg.ring) || msg.ring.length !== 1 || msg.ring[0] !== msg.ring) {
    throw new Error(`Broken array self-cycle at peer ${myIndex} seq=${expectedSeq}`);
  }

  // Shared reference identity & value checks
  const leaf = msg.sharedA;
  const expectedChecksum = expectedSender * 1000003 + expectedTarget * 9176 + expectedSeq;
  if (
    !leaf ||
    msg.sharedB !== leaf ||
    l2.leafRef !== leaf ||
    !Array.isArray(msg.pairB) ||
    msg.level1.pairRef !== msg.pairB ||
    msg.pairB[0] !== leaf
  ) {
    throw new Error(`Broken shared object/array identity at peer ${myIndex} seq=${expectedSeq}`);
  }
  if (
    leaf.sender !== expectedSender ||
    leaf.target !== expectedTarget ||
    leaf.seq !== expectedSeq ||
    leaf.checksum !== expectedChecksum ||
    leaf.tag !== `${expectedKind}:${expectedSender}->${expectedTarget}`
  ) {
    throw new Error(`Corrupted shared leaf payload at peer ${myIndex} seq=${expectedSeq}`);
  }
  if (msg.pairB[1].mask !== ((expectedSeq ^ 0x5a5a5a) >>> 0)) {
    throw new Error(`Corrupted pair mask at peer ${myIndex} seq=${expectedSeq}`);
  }

  if ((expectedSeq & 63) === 0) {
    if (
      !Array.isArray(msg.fanoutA) ||
      !Array.isArray(msg.fanoutB) ||
      msg.fanoutA.length !== 40 ||
      msg.fanoutB.length !== 40
    ) {
      throw new Error(`Missing overflow fanout arrays at peer ${myIndex} seq=${expectedSeq}`);
    }
    for (let k = 0; k < 40; k++) {
      if (msg.fanoutA[k] !== msg.fanoutB[k]) {
        throw new Error(`Broken overflow shared ref [${k}] at peer ${myIndex} seq=${expectedSeq}`);
      }
      if (msg.fanoutA[k].id !== k || msg.fanoutA[k].token !== expectedSeq * 97 + k) {
        throw new Error(`Corrupted overflow slot [${k}] at peer ${myIndex} seq=${expectedSeq}`);
      }
    }
  } else if (msg.fanoutA !== null || msg.fanoutB !== null) {
    throw new Error(`Unexpected non-null fanout at peer ${myIndex} seq=${expectedSeq}`);
  }
}

const S = {
  configure(index: number, peers: number[]) {
    myIndex = index;
    peerAddrs = peers;
    handledRequests = 0;
    completedCalls = 0;
    return { ok: true, index: myIndex, count: peerAddrs.length };
  },

  exchange(payload: CyclicMessage) {
    verifyCyclicMessage(payload, "req", payload.sender, myIndex, payload.seq);
    handledRequests += 1;
    return buildCyclicMessage("resp", myIndex, payload.sender, payload.seq);
  },

  run_burst(rounds: number) {
    const peerCount = peerAddrs.length;
    if (peerCount < 2) {
      throw new Error("run_burst requires at least 2 peers");
    }
    for (let seq = 0; seq < rounds; seq++) {
      const offset = 1 + (seq % (peerCount - 1));
      const targetIndex = (myIndex + offset) % peerCount;
      const targetAddr = peerAddrs[targetIndex];
      const req = buildCyclicMessage("req", myIndex, targetIndex, seq);
      const [resp] = jtaskRef.call(targetAddr, "exchange", req) as [CyclicMessage];
      verifyCyclicMessage(resp, "resp", targetIndex, myIndex, seq);
      completedCalls += 1;
    }
    return {
      peer: myIndex,
      completedCalls,
      handledRequests,
    };
  },

  echo_shapes(input: {
    topEmpty: unknown[];
    sharedEmptyA: unknown[];
    sharedEmptyB: unknown[];
    plainEmptyObj: Record<string, unknown>;
    nested: unknown[];
  }) {
    if (!Array.isArray(input.topEmpty) || input.topEmpty.length !== 0) {
      throw new Error("peer received topEmpty as non-array or non-empty");
    }
    if (
      !Array.isArray(input.sharedEmptyA) ||
      input.sharedEmptyA.length !== 0 ||
      input.sharedEmptyA !== input.sharedEmptyB
    ) {
      throw new Error("peer lost shared empty array identity or type");
    }
    if (Array.isArray(input.plainEmptyObj) || Object.keys(input.plainEmptyObj).length !== 0) {
      throw new Error("peer corrupted plainEmptyObj");
    }
    return input;
  },

  // Reads three files, then collects them out of order, so several buffers owned by this
  // worker thread are pending while the other peers do the same.
  load_burst(files: { path: string; bytes: number; length: number; digest: number }[], rounds: number) {
    const loaderRef = globalThis.loader;
    let verified = 0;
    for (let round = 0; round < rounds; round++) {
      const picked = [0, 1, 2].map((k) => files[(myIndex * 11 + round * 3 + k) % files.length]);
      const handles = picked.map((file) => {
        const res = loaderRef.read(file.path);
        if (!res || res.size !== file.bytes) {
          throw new Error(`peer ${myIndex} read ${file.path}: ${JSON.stringify(res)} expected ${file.bytes} bytes`);
        }
        return res.handle;
      });
      for (const k of [2, 0, 1]) {
        const text = loaderRef.take_string(handles[k]);
        let h = 0x811c9dc5;
        for (let i = 0; i < text.length; i++) {
          h = Math.imul(h ^ text.charCodeAt(i), 0x01000193) >>> 0;
        }
        if (text.length !== picked[k].length || h !== picked[k].digest) {
          throw new Error(`peer ${myIndex} round ${round}: ${picked[k].path} content mismatch`);
        }
        verified += 1;
      }
    }
    return verified;
  },

  stats() {
    return {
      peer: myIndex,
      completedCalls,
      handledRequests,
      totalUnpacked: completedCalls + handledRequests,
    };
  },

  quit_peer() {
    jtaskRef.quit();
    return true;
  },
};

  return S;
}
