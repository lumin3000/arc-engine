// Service configured with a 16 MB runtime memory limit that intentionally allocates
// without bound to verify F3: JS_SetMemoryLimit terminates only this service while
// all sibling services keep running.

function createService() {
const jtaskRef = globalThis.jtask;

const retainedChunks: unknown[] = [];

const S = {
  set_limit(bytes: number) {
    const prev = jtaskRef.memlimit(bytes);
    return { prev, limit: bytes };
  },

  ping(x: number) {
    return x + 1;
  },

  allocate_forever() {
    // Allocate and retain ~256 KiB strings/arrays per step until exceeding 16 MiB.
    let step = 0;
    while (true) {
      step += 1;
      const chunk = "M".repeat(256 * 1024) + String(step);
      retainedChunks.push([step, chunk, { step }]);
    }
  },
};

  return S;
}
