// Driver for testbed/net-loopback: one listener and two connections to it over 127.0.0.1, all
// in this one script. Each client sends 10,000 packets to the server and the server sends
// 10,000 to each client; sizes run from 5 bytes to 3,004, with every thousandth packet 200,000
// bytes. Every packet must arrive whole, unchanged and in order. Then one client closes and the
// server must hear of it, and the server closes the other and that client must hear of it.
const PACKETS = 10000;
const PER_FRAME = 250;

function packetSize(who: number, seq: number): number {
  return seq % 1000 === 999 ? 200000 : 5 + ((seq * 7919 + who * 13) % 3000);
}
function makePacket(who: number, seq: number): Uint8Array {
  const bytes = new Uint8Array(packetSize(who, seq));
  for (let i = 5; i < bytes.length; i++) bytes[i] = (seq + i * 31 + who) & 255;
  bytes[0] = who;
  new DataView(bytes.buffer).setUint32(1, seq, true);
  return bytes;
}
// Returns the sender of the packet, or throws when it is not packet `seq` of its sender.
function checkPacket(data: ArrayBuffer, expectedSeq: (who: number) => number): number {
  const bytes = new Uint8Array(data);
  const who = bytes[0], seq = new DataView(data).getUint32(1, true);
  if (seq !== expectedSeq(who)) throw new Error(`sender ${who}: got packet ${seq}, expected ${expectedSeq(who)}`);
  if (bytes.length !== packetSize(who, seq)) throw new Error(`sender ${who} packet ${seq}: ${bytes.length} bytes`);
  for (let i = 5; i < bytes.length; i++)
    if (bytes[i] !== ((seq + i * 31 + who) & 255)) throw new Error(`sender ${who} packet ${seq}: byte ${i} is wrong`);
  return who;
}

type Peer = { conn: number; sent: number; received: number; open: boolean };
let listener = -1;
const clients: Peer[] = [];                 // the two connecting ends; senders 1 and 2
const serverSide = new Map<number, { who: number; sent: number; received: number }>();  // accepted ends
let phase = "start";
let warnings = 0;
let finished = false;

function fail(text: string): void {
  if (finished) return;
  finished = true;
  jtask.log.error("[net-loopback] FAIL " + text);
  app_quit(1);
}

StartupFlow.registerStartupSteps([
  function* () {
    yield;
    listener = net.listen("127.0.0.1", 0);
    const port = net.port(listener);
    if (listener < 0 || port <= 0) {
      fail("cannot listen");
      return;
    }
    for (let i = 0; i < 2; i++) clients.push({ conn: net.connect("127.0.0.1", port), sent: 0, received: 0, open: false });
    phase = "exchange";
    jtask.log(`[net-loopback] listening on port ${port}`);
  },
]);

FrameStageCallbacks.register(
  function (_dt: number) {
    if (phase === "start" || finished) return;
    try {
      for (const e of net.poll()) {
        const client = clients.find((c) => c.conn === e.id);
        if (e.type === "accept") {
          serverSide.set(e.id, { who: 0, sent: 0, received: 0 });
        } else if (e.type === "connect") {
          client!.open = true;
        } else if (e.type === "warning") {
          warnings += 1;
        } else if (e.type === "data" && client) {
          // From the server: sender 0, one sequence per client.
          checkPacket(e.data, () => client.received);
          client.received += 1;
        } else if (e.type === "data") {
          const side = serverSide.get(e.id)!;
          side.who = checkPacket(e.data, () => side.received);
          side.received += 1;
        } else if (e.type === "close") {
          if (phase === "client-closes" && serverSide.has(e.id) && serverSide.get(e.id)!.who === 1) {
            serverSide.delete(e.id);
            // Now the server closes the other connection.
            for (const id of serverSide.keys()) net.close(id);
            phase = "server-closes";
          } else if (phase === "server-closes" && client === clients[1]) {
            finished = true;
            jtask.log(`[net-loopback] PASS packets_each_way=${PACKETS} per connection, backlog_warnings=${warnings}`);
            app_quit(0);
          } else {
            throw new Error(`unexpected close of ${e.id} in phase ${phase}`);
          }
        }
      }
      if (phase !== "exchange") return;
      for (let i = 0; i < 2; i++) {
        const c = clients[i];
        for (let n = 0; c.open && n < PER_FRAME && c.sent < PACKETS; n++, c.sent++)
          if (!net.send(c.conn, makePacket(i + 1, c.sent))) throw new Error("send refused");
      }
      for (const [id, side] of serverSide)
        for (let n = 0; n < PER_FRAME && side.sent < PACKETS; n++, side.sent++)
          if (!net.send(id, makePacket(0, side.sent))) throw new Error("send refused");
      const sides = [...serverSide.values()];
      if (sides.length === 2 && sides.every((s) => s.received === PACKETS && s.sent === PACKETS) &&
          clients.every((c) => c.received === PACKETS)) {
        if (net.send(clients[0].conn, new Uint8Array(net.MAX_PACKET + 1))) throw new Error("an oversized packet was accepted");
        net.close(clients[0].conn);
        phase = "client-closes";
      }
    } catch (e) {
      fail(String(e));
    }
  },
  FrameStagePriority.TICK,
  "NetLoopback.Frame",
);
