// HighGround online lobby: the public rooms' list (a Cloudflare Worker and one Durable Object).
//
// A host whose room is public announces it every 30 s (POST /rooms); a room not announced for 75 s is gone, and a
// host that closes its room takes it away (DELETE /rooms/<code>). Players list the rooms (GET /rooms.txt for the game,
// GET /rooms for JSON, / for a page). The rooms are also kept in the object's storage, so that they outlive the
// object being taken out of memory (Cloudflare may do it at any time).
//
// The room code is what a player types to join (it holds the host's address): a public room shows it to anyone.
//
// Calls: a router lets a player's packets in only once its own PC has sent some to that player. A guest who gets no
// answer leaves its address for the room (POST /calls/<code>); the waiting host, whose request for them is kept open
// (GET /calls/<code>), then sends to it at the same time as the guest does. Calls are kept in memory only.

const ROOM_TTL_MS = 75_000;
const MAX_ROOMS = 200;
const MAX_ROOMS_PER_ADDRESS = 3;
const CALL_TTL_MS = 20_000; // a call nobody took (the guest gives up by then)
const CALL_WAIT_MS = 20_000; // how long a host's request is kept open at most
const MAX_CALLS_PER_ROOM = 4;
const MAX_CALLED_ROOMS = 200;
const MAX_CALLS_PER_ADDRESS = 6; // in CALL_TTL_MS
const MAX_LISTENERS = 200;
const MAX_LISTENERS_PER_ADDRESS = 4;
const CODE_ALPHABET = /^[0-9ACE-HJ-NP-RT-Z]{15}$/; // the game's room codes: base 31, no B, D, I, O, S

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (request.method === "OPTIONS")
      return new Response(null, { headers: cors() });
    if (!url.pathname.startsWith("/rooms") && !url.pathname.startsWith("/calls/") && url.pathname !== "/")
      return new Response("not found", { status: 404, headers: cors() });
    const lobby = env.LOBBY.get(env.LOBBY.idFromName("lobby"));
    return lobby.fetch(request);
  },
};

function cors() {
  return {
    "Access-Control-Allow-Origin": "*",
    "Access-Control-Allow-Methods": "GET, POST, DELETE, OPTIONS",
    "Access-Control-Allow-Headers": "Content-Type",
  };
}

// Text the game shows: printable ASCII, no tabs or line breaks (the game's list is one room a line, tab-separated).
function clean(value, most) {
  return String(value ?? "")
    .replace(/[^\x20-\x7e]/g, "")
    .trim()
    .slice(0, most);
}

// "a.b.c.d:port" of the public internet: a host must not be sent calling its own network, or nowhere.
export function publicEndpoint(value) {
  const m = /^(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3}):(\d{1,5})$/.exec(String(value ?? ""));
  if (!m) return "";
  const [a, b, c, d, port] = m.slice(1).map(Number);
  if (a > 255 || b > 255 || c > 255 || d > 255 || port < 1024 || port > 65535) return "";
  if (a === 0 || a === 10 || a === 127 || a >= 224 || (a === 100 && b >= 64 && b < 128) || (a === 169 && b === 254) ||
      (a === 172 && b >= 16 && b < 32) || (a === 192 && b === 168))
    return "";
  return `${a}.${b}.${c}.${d}:${port}`;
}

function escapeHtml(text) {
  return text.replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" })[c]);
}

export class Lobby {
  constructor(state, env) {
    this.storage = state.storage;
    this.calls = new Map(); // code -> [{ endpoint, nonce, address, at }], not taken yet
    this.callers = []; // { address, at }: who called lately
    this.listeners = new Map(); // code -> Set of { address, answer }: the hosts' requests kept open
    this.rooms = new Map(); // code -> { code, name, mode, arena, players, slots, version, game, address, seen }
    state.blockConcurrencyWhile(async () => {
      const stored = await this.storage.list({ prefix: "room:" });
      for (const room of stored.values())
        if (room && room.code) this.rooms.set(room.code, room);
    });
  }

  prune() {
    const now = Date.now();
    const gone = [];
    for (const [code, room] of this.rooms)
      if (now - room.seen > ROOM_TTL_MS) {
        this.rooms.delete(code);
        gone.push("room:" + code);
      }
    if (gone.length) this.storage.delete(gone);
  }

  list(version) {
    this.prune();
    return [...this.rooms.values()]
      .filter((r) => !version || r.version === version)
      .sort((a, b) => a.players - b.players || b.seen - a.seen);
  }

  pruneCalls() {
    const since = Date.now() - CALL_TTL_MS;
    this.callers = this.callers.filter((c) => c.at > since);
    for (const [code, calls] of this.calls) {
      const kept = calls.filter((c) => c.at > since);
      if (kept.length) this.calls.set(code, kept);
      else this.calls.delete(code);
    }
  }

  // A guest's call: { endpoint: "a.b.c.d:port", nonce } (its public address, and its join's own number).
  async call(request, code, address, headers) {
    let body;
    try {
      body = await request.json();
    } catch {
      return new Response("bad json", { status: 400, headers });
    }
    const endpoint = publicEndpoint(body?.endpoint);
    const nonce = Number(body?.nonce);
    if (!endpoint || !Number.isInteger(nonce) || nonce < 0 || nonce > 0xffffffff)
      return new Response("bad call", { status: 400, headers });
    this.pruneCalls();
    const waiting = this.calls.get(code) ?? [];
    const again = waiting.find((c) => c.endpoint === endpoint);
    if (this.callers.filter((c) => c.address === address).length >= MAX_CALLS_PER_ADDRESS ||
        (!again && waiting.length >= MAX_CALLS_PER_ROOM) || (!waiting.length && this.calls.size >= MAX_CALLED_ROOMS))
      return new Response("too many calls", { status: 429, headers });
    this.callers.push({ address, at: Date.now() });
    const call = { endpoint, nonce, address, at: Date.now() };
    // a public room's calls go to the address that announced it only, as its removal does
    const owner = this.rooms.get(code)?.address;
    const hosts = [...(this.listeners.get(code) ?? [])].filter((l) => !owner || l.address === owner);
    if (hosts.length)
      for (const host of hosts) host.answer([call]);
    else
      this.calls.set(code, [...waiting.filter((c) => c !== again), call]);
    return new Response("ok", { headers });
  }

  // The host's wait for calls: those there already, else the next one, else nothing after CALL_WAIT_MS.
  async listen(code, address, headers) {
    this.prune();
    this.pruneCalls();
    const owner = this.rooms.get(code)?.address;
    if (owner && owner !== address)
      return new Response("not yours", { status: 403, headers });
    let calls = this.calls.get(code);
    if (calls) {
      this.calls.delete(code);
    } else {
      const all = [...this.listeners.values()].flatMap((s) => [...s]);
      if (all.length >= MAX_LISTENERS || all.filter((l) => l.address === address).length >= MAX_LISTENERS_PER_ADDRESS)
        return new Response("too many rooms", { status: 429, headers });
      calls = await new Promise((resolve) => {
        const listener = { address };
        const timer = setTimeout(() => listener.answer([]), CALL_WAIT_MS);
        listener.answer = (list) => {
          clearTimeout(timer);
          const set = this.listeners.get(code);
          set?.delete(listener);
          if (set && !set.size) this.listeners.delete(code);
          resolve(list);
        };
        if (!this.listeners.has(code)) this.listeners.set(code, new Set());
        this.listeners.get(code).add(listener);
      });
    }
    return new Response(calls.map((c) => `${c.endpoint}\t${c.nonce}`).join("\n"),
      { headers: { ...headers, "Content-Type": "text/plain; charset=utf-8", "Cache-Control": "no-store" } });
  }

  async fetch(request) {
    const url = new URL(request.url);
    const address = request.headers.get("CF-Connecting-IP") || "";
    const headers = cors();

    if (request.method === "POST" && url.pathname === "/rooms") {
      let body;
      try {
        body = await request.json();
      } catch {
        return new Response("bad json", { status: 400, headers });
      }
      const code = clean(body.code, 15).toUpperCase();
      if (!CODE_ALPHABET.test(code))
        return new Response("bad code", { status: 400, headers });
      this.prune();
      const existing = this.rooms.get(code);
      if (existing && existing.address !== address)
        return new Response("not yours", { status: 403, headers });
      if (!existing) {
        const mine = [...this.rooms.values()].filter((r) => r.address === address).length;
        if (mine >= MAX_ROOMS_PER_ADDRESS || this.rooms.size >= MAX_ROOMS)
          return new Response("too many rooms", { status: 429, headers });
      }
      const players = Math.max(1, Math.min(2, Number(body.players) | 0));
      const room = {
        code,
        name: clean(body.name, 24) || "PUBLIC ROOM",
        host: clean(body.host, 16),
        mode: clean(body.mode, 16) || "VERSUS",
        arena: clean(body.arena, 24),
        players,
        slots: 2,
        version: Math.max(0, Number(body.version) | 0), // the online protocol
        game: clean(body.game, 24), // the host's version of HighGround (0.4.2 and earlier do not say it)
        address,
        seen: Date.now(),
      };
      this.rooms.set(code, room);
      await this.storage.put("room:" + code, room);
      return new Response("ok", { headers });
    }

    if (request.method === "DELETE" && url.pathname.startsWith("/rooms/")) {
      const code = clean(url.pathname.slice("/rooms/".length), 15).toUpperCase();
      const room = this.rooms.get(code);
      if (room && room.address === address) {
        this.rooms.delete(code);
        await this.storage.delete("room:" + code);
      }
      return new Response("ok", { headers });
    }

    if (url.pathname.startsWith("/calls/")) {
      const code = url.pathname.slice("/calls/".length);
      if (!CODE_ALPHABET.test(code))
        return new Response("bad code", { status: 400, headers });
      if (request.method === "POST")
        return this.call(request, code, address, headers);
      if (request.method === "GET")
        return this.listen(code, address, headers);
    }

    if (request.method === "GET" && url.pathname === "/rooms.txt") {
      const version = Number(url.searchParams.get("version")) | 0;
      const lines = this.list(version).map((r) =>
        [r.code, r.name, r.mode, r.arena, r.players, r.slots, r.host || "", r.game || ""].join("\t"));
      return new Response(lines.join("\n"), { headers: { ...headers, "Content-Type": "text/plain; charset=utf-8" } });
    }

    if (request.method === "GET" && url.pathname === "/rooms") {
      const version = Number(url.searchParams.get("version")) | 0;
      const rooms = this.list(version).map(({ address, seen, ...r }) => r);
      return Response.json(rooms, { headers });
    }

    if (request.method === "GET" && url.pathname === "/") {
      const rows = this.list(0)
        .map((r) => `<tr><td>${escapeHtml(r.name)}</td><td>${escapeHtml(r.host || "")}</td><td>${r.players}/${r.slots}</td><td>${escapeHtml(r.mode)}</td>` +
          `<td>${escapeHtml(r.arena)}</td><td>${escapeHtml(r.game || "-")}</td></tr>`)
        .join("");
      const page = `<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1"><title>HighGround Rooms</title>
<meta http-equiv="refresh" content="15">
<style>body{font-family:system-ui,sans-serif;background:#0d1117;color:#e6edf3;margin:0;padding:24px}
h1{font-size:20px}table{border-collapse:collapse;width:100%;max-width:720px}
td,th{padding:8px 12px;border-bottom:1px solid #30363d;text-align:left}th{color:#8b949e;font-weight:600}</style>
</head><body><h1>HighGround public rooms</h1>
<table><tr><th>Room</th><th>Host</th><th>Players</th><th>Mode</th><th>Arena</th><th>Version</th></tr>${rows ||
        '<tr><td colspan="6">No public room right now.</td></tr>'}</table>
<p style="color:#8b949e">Join from the game: Online &gt; Public Rooms. You need the same version as the host.</p></body></html>`;
      return new Response(page, { headers: { ...headers, "Content-Type": "text/html; charset=utf-8" } });
    }

    return new Response("not found", { status: 404, headers });
  }
}
