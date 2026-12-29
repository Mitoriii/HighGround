"""Two copies of the game on this PC play an online match against each other, by themselves, and are compared.

    python tools/online_test.py [scenario ...] [--list] [--build build] [--gamedata <folder>] [--fps 60]

The host opens a room through the menus, the guest joins it by address (through a small relay here that can hold,
shuffle and lose packets, as a connection does), both press Ready, pick their fighters and the arena on the game's own
screens, and scripted players fight (movement, jumps, attacks, blocks, Force powers) until the match ends. Nothing
leaves this PC (no lobby, no STUN, no UPnP). Each copy has its own folder (<build>\\online-test\\host and \\guest:
settings, saves, logs), its GameData a link to the game's files: remove that link (rmdir) before deleting a folder.

Both games write their fighters at every frame (SWROTS_ONLINE_TRACE, src/net/onlinetrace.h) with the number of the
host's state they are at; the guest is compared with what the host was at that very state. A BIG difference:
  - a crash, a lost connection, an error in a log, or a round, a winner or an end of the match that is not the same;
  - during a fight, for more than half a second: a health apart by more than 1, or a fighter more than 30 units (less
    than half a fighter's height) from all the host's places of the last 20 states;
  - the same animation on both less than 90 % of the fight (an animation the host had in its last 20 states counts).
With --routers, only the connection is tried: each game is behind a make-believe router that lets a packet in only once
its own game has sent some to that place; the guest has the room's code, and a lobby and a STUN server here do what the
real ones do. With calls (net/lobby.h) the guest must get in; with a lobby that has none it must not.

With --back, only the room's Back: alone in the room, then with both players, the host's and the guest's: No stays (and
Ready works after it), Yes ends the room for both.

The report, both logs, the traces and the screenshots taken at the same states go to <build>\\online-test\\results.
Exit code 1 when a scenario has a big difference.
"""
import argparse
import csv
import heapq
import http.server
import json
import os
import random
import re
import select
import shutil
import socket
import struct
import subprocess
import sys
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TO_MENU = "9:online boot;11:online boot;14:online boot;16:unlockprofile"  # (the copy's profile: every fighter)
HOST_ROOM = "@main_menu;4:Down;4.7:Down;5.4:A;7.6:A;@online_roomsettings;%s@online_room;@online_room;9:X;"


def scenario(mode="versus", host=0, guest=0, arena=0, lag=0, jitter=0, loss=0.0, rounds=2, clock=60, seconds=240):
    """host, guest: how many times Right is pressed on the fighters' screen; arena: on the arenas' (a mission: Down).
    lag: a round trip in ms; jitter: up to that much more each way; loss: the share of packets lost each way."""
    return dict(mode=mode, host=host, guest=guest, arena=arena, lag=lag, jitter=jitter, loss=loss, rounds=rounds,
                clock=clock, seconds=seconds)


SCENARIOS = {
    "versus-local": scenario(),
    "versus-50ms": scenario(host=1, guest=2, arena=1, lag=50, jitter=5, loss=0.005),
    "versus-150ms": scenario(host=2, guest=1, arena=2, lag=150, jitter=15, loss=0.02),
    "versus-arena": scenario(host=3, guest=4, arena=3, lag=100, jitter=30, loss=0.01),
    "versus-powers": scenario(host=2, guest=1),  # (Dooku and his lightning on both sides)
    "versus-powers-100ms": scenario(host=2, guest=1, lag=100, jitter=10, loss=0.01),
    "coop-local": scenario(mode="coop", seconds=100),
    "coop-100ms": scenario(mode="coop", arena=1, lag=100, jitter=10, loss=0.01, seconds=100),
}


class Relay(threading.Thread):
    """The guest's packets to the host and back, each held `lag`/2 ms and up to `jitter` more, some lost."""

    def __init__(self, host_port, lag, jitter, loss):
        super().__init__(daemon=True)
        self.a, self.b = (socket.socket(socket.AF_INET, socket.SOCK_DGRAM) for _ in range(2))
        for s in (self.a, self.b):
            s.bind(("127.0.0.1", 0))
            s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)
        self.port, self.host = self.a.getsockname()[1], ("127.0.0.1", host_port)
        self.lag, self.jitter, self.loss = lag / 2000.0, jitter / 1000.0, loss
        self.guest, self.sent, self.lost, self.over = None, 0, 0, False

    def run(self):
        held, n, rng = [], 0, random.Random(1)
        while not self.over:
            wait = max(0.0, min(0.05, held[0][0] - time.perf_counter())) if held else 0.05
            for s in select.select([self.a, self.b], [], [], wait)[0]:
                try:
                    data, sender = s.recvfrom(65536)
                except ConnectionResetError:  # (Windows: the game at the other end is closed)
                    continue
                if s is self.a:
                    self.guest = sender
                if rng.random() < self.loss:
                    self.lost += 1
                    continue
                n += 1
                heapq.heappush(held, (time.perf_counter() + self.lag + rng.random() * self.jitter, n, s is self.a, data))
            while held and held[0][0] <= time.perf_counter():
                _, _, up, data = heapq.heappop(held)
                self.sent += 1
                if up:
                    self.b.sendto(data, self.host)
                elif self.guest:
                    self.a.sendto(data, self.guest)
        self.a.close()
        self.b.close()


class Routers(threading.Thread):
    """Two games' routers, a STUN server and a lobby. Each game's public address is a port here; what comes to it reaches
    the game only when the game has sent to where it comes from."""

    def __init__(self, host_port, calls):
        super().__init__(daemon=True)
        self.outside = {}
        for role in ("host", "guest"):
            self.outside[role] = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            self.outside[role].bind(("127.0.0.1", 0))
        self.stun = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.stun.bind(("127.0.0.1", 0))
        self.inside = {"host": ("127.0.0.1", host_port), "guest": None}
        self.opened = {"host": False, "guest": False}  # the game has sent to the other's public address
        self.kept_out, self.passed, self.over = 0, 0, False
        self.called = threading.Condition()
        self.waiting, self.asked = [], 0
        routers = self

        class Lobby(http.server.BaseHTTPRequestHandler):
            def answer(self, status, text=""):
                self.send_response(status)
                self.send_header("Content-Length", str(len(text)))
                self.end_headers()
                self.wfile.write(text.encode())

            def do_POST(self):
                body = self.rfile.read(int(self.headers.get("Content-Length", 0)))
                if not self.path.startswith("/calls/") or not calls:
                    return self.answer(404)
                call = json.loads(body)
                with routers.called:
                    routers.asked += 1
                    routers.waiting.append(f"{call['endpoint']}\t{call['nonce']}")
                    routers.called.notify_all()
                self.answer(200, "ok")

            def do_GET(self):
                if not self.path.startswith("/calls/") or not calls:
                    return self.answer(404)
                with routers.called:
                    routers.called.wait_for(lambda: routers.waiting, 20)
                    text, routers.waiting = "\n".join(routers.waiting), []
                self.answer(200, text)

            def log_message(self, *_):
                pass

        self.lobby = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Lobby)
        self.lobby.daemon_threads = True
        threading.Thread(target=self.lobby.serve_forever, daemon=True).start()

    def port(self, role):
        return self.outside[role].getsockname()[1]

    def code(self):
        """The host's room code as MakeRoomCode writes it, without an address on a home network."""
        bits = (0x7F000001 << 34 | self.port("host") << 18) << 6  # 66 bits, then 6 to fill the check's 9 bytes
        crc = 0x5A
        for byte in bits.to_bytes(9, "big"):
            crc ^= byte
            for _ in range(8):
                crc = ((crc << 1) ^ 0x07 if crc & 0x80 else crc << 1) & 0xFF
        n, text = (bits >> 6) << 7 | (crc & 0x7F), ""
        for _ in range(15):
            n, digit = divmod(n, 31)
            text = "0123456789ACEFGHJKLMNPQRTUVWXYZ"[digit] + text
        return text

    def run(self):
        names = {self.outside["host"]: "host", self.outside["guest"]: "guest", self.stun: "stun"}
        while not self.over:
            for s in select.select(list(names), [], [], 0.05)[0]:
                try:
                    data, sender = s.recvfrom(65536)
                except ConnectionResetError:
                    continue
                role = "host" if sender == self.inside["host"] else "guest"
                if s is self.stun:
                    if role == "guest":
                        self.inside["guest"] = sender
                    value = struct.pack(">BBHI", 0, 1, self.port(role) ^ 0x2112, 0x7F000001 ^ 0x2112A442)
                    s.sendto(struct.pack(">HHI", 0x0101, 12, 0x2112A442) + data[8:20] + struct.pack(">HH", 0x20, 8) + value,
                             sender)
                    continue
                to = names[s]
                if to == role:
                    continue
                if role == "guest":
                    self.inside["guest"] = sender
                self.opened[role] = True
                if self.opened[to] and self.inside[to]:
                    self.passed += 1
                    self.outside[role].sendto(data, self.inside[to])
                else:
                    self.kept_out += 1
        for s in names:
            s.close()
        self.lobby.shutdown()


def connect(args, calls):
    s = scenario()
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as k:
        k.bind(("127.0.0.1", 0))
        host_port = k.getsockname()[1]
    routers = Routers(host_port, calls)
    routers.start()
    folders = {"host": setup(args, "host", host_port, s), "guest": setup(args, "guest", 0, s)}
    logs = {r: os.path.join(f, "logs", f"swrots.{r}.log") for r, f in folders.items()}
    env = dict(SWROTS_ONLINE_STUN="1", SWROTS_ONLINE_LOBBY=f"http://127.0.0.1:{routers.lobby.server_address[1]}")
    for folder in folders.values():
        with open(os.path.join(folder, "settings.ini"), "a") as f:
            f.write(f"StunServer=127.0.0.1:{routers.stun.getsockname()[1]}\n")
    games, end, began = {}, "nothing after 100 s", time.time()
    try:
        games["host"] = start(folders["host"], "host", TO_MENU, HOST_ROOM.split("@online_room;")[0] % "3:Up;4:A;",
                              args.play_from, args.shots, env)
        games["guest"] = start(folders["guest"], "guest", f"{TO_MENU};27:online join {routers.code()}", "",
                               args.play_from, args.shots, env)
        while time.time() - began < 100 and end.startswith("nothing"):
            time.sleep(0.5)
            text = read(logs["guest"])
            if any(g.poll() is not None for g in games.values()):
                end = "CRASH"
            elif "the host's profile is here" in text:
                end = "joined"
            elif "no answer from the host" in text:
                end = "no answer"
    finally:
        for g in games.values():  # these two alone
            if g.poll() is None:
                g.kill()
                g.wait()
        routers.over = True
    out = os.path.join(args.results, "routers-" + ("calls" if calls else "none"))
    os.makedirs(out, exist_ok=True)
    for log in logs.values():
        if os.path.exists(log):
            shutil.copy2(log, out)
    good = end == ("joined" if calls else "no answer")
    print(f"=== {os.path.basename(out)}: {'as expected' if good else 'WRONG'}: {end} "
          f"({routers.asked} calls, {routers.kept_out} packets kept out, {routers.passed} let in)")
    sys.stdout.flush()
    return good


def back(args, leaver):
    """Back in the room: the host alone (No), then `leaver` with both players in (No, Ready and not, then Yes)."""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as k:
        k.bind(("127.0.0.1", 0))
        host_port = k.getsockname()[1]
    folders = {"host": setup(args, "host", host_port, scenario()), "guest": setup(args, "guest", 0, scenario())}
    logs = {r: os.path.join(f, "logs", f"swrots.{r}.log") for r, f in folders.items()}
    # (late presses: a screen's first pictures can hold the game up to 9 s, and a press then is lost)
    alone = HOST_ROOM.split("@online_room;")[0] % "10:Up;11:A;" + "@online_room;5:B;7:Shot=alone;7.5:A;"
    asks = "@online_room;%s12:X;14:B;16:Shot=question;16.5:A;19:X;21:Shot=ready;22:B;24:Left;25:Shot=yes;25.5:A;"
    stays = "@online_room;"
    after = "@main_menu;5:Shot=after"
    host = alone + (asks % "" + after if leaver == "host" else stays + "@online_room;5:Shot=after")  # (its room again)
    # (none of the guest's rows can be chosen: Up and Down must not lose its Back and X)
    guest = (asks % "10:Down;10.5:Down;11:Up;" if leaver == "guest" else stays) + after
    games, end, began = {}, "nothing after 150 s", time.time()
    try:
        games["host"] = start(folders["host"], "host", TO_MENU, host, args.play_from, args.shots)
        games["guest"] = start(folders["guest"], "guest", f"{TO_MENU};44:online join 127.0.0.1:{host_port}", guest,
                               args.play_from, args.shots)
        while time.time() - began < 150 and end.startswith("nothing"):
            time.sleep(0.5)
            if any(g.poll() is not None for g in games.values()):
                end = "CRASH"
            elif "Online menu: Leave Room" in read(logs[leaver]):
                until = time.time() + 25  # both back to their menus (the host whose guest left: to its room)
                while time.time() < until and not all(
                        os.path.exists(os.path.join(f, "screenshots", "after.png")) for f in folders.values()):
                    time.sleep(0.5)
                time.sleep(2)
                end = "left" if all(g.poll() is None for g in games.values()) else "CRASH after it"
    finally:
        for g in games.values():  # these two alone
            if g.poll() is None:
                g.kill()
                g.wait()
    texts = {r: read(log) for r, log in logs.items()}
    asked = {r: texts[r].count("asked whether to " + w) for r, w in (("host", "close"), ("guest", "leave"))}
    stayed = {r: texts[r].count("staying in the room") for r in texts}
    due = {"host": 1, "guest": 0}
    good = end == "left" and stayed == {r: due[r] + (r == leaver) for r in due} and \
        asked == {r: due[r] + 2 * (r == leaver) for r in due} and texts[leaver].count("Online: ready") == 2 and \
        "both players ready" not in texts["host"]
    out = os.path.join(args.results, "back-" + leaver)
    for role, folder in folders.items():
        os.makedirs(os.path.join(out, role), exist_ok=True)
        shutil.copy2(logs[role], out)
        shots = os.path.join(folder, "screenshots")
        for f in os.listdir(shots) if os.path.isdir(shots) else ():
            shutil.copy2(os.path.join(shots, f), os.path.join(out, role))
    print(f"=== back-{leaver}: {'as expected' if good else 'WRONG'}: {end} (asked {asked}, stayed {stayed})")
    sys.stdout.flush()
    return good


def setup(args, role, port, s):
    gamedata = getattr(args, role + "_gamedata", None)  # another release of the game: a folder of its own for it
    folder = os.path.join(args.work, role + ("-" + os.path.basename(os.path.dirname(gamedata)) if gamedata else ""))
    os.makedirs(folder, exist_ok=True)
    source = os.path.join(args.build, "bin")
    for name in ("swrots.exe", "core.dll", "controls.ini"):
        if os.path.exists(os.path.join(source, name)):
            shutil.copy2(os.path.join(source, name), folder)
    if not os.path.exists(os.path.join(folder, "saves")) and os.path.exists(os.path.join(source, "saves")):
        shutil.copytree(os.path.join(source, "saves"), os.path.join(folder, "saves"))
    if not os.path.exists(os.path.join(folder, "GameData")):
        subprocess.run(["cmd", "/c", "mklink", "/J", os.path.join(folder, "GameData"), gamedata or args.gamedata], check=True,
                       stdout=subprocess.DEVNULL)
    with open(os.path.join(folder, "settings.ini"), "w") as f:
        f.write(f"[Display]\nWidth=960\nHeight=540\nFullscreen=0\nVSync=0\n[Game]\nFpsLimit={args.fps}\n[Online]\n"
                f"Port={port}\nName={role.upper()}\nPublicRoom=0\nRoomMode={int(s['mode'] == 'coop')}\nRoomArena=0\n"
                f"RoomRounds={s['rounds']}\nRoomTime={s['clock']}\nRoomRematch=0\n")
    shutil.rmtree(os.path.join(folder, "screenshots"), ignore_errors=True)  # (this test's own, of its last run)
    return folder


def presses(first, count, button):
    return "".join(f"{first + 0.5 * i:.1f}:{button};" for i in range(count)), first + 0.5 * count + 0.5


def scripts(s):
    # Host Game's settings are left as settings.ini has them: Up from the first row is Create Room
    host = HOST_ROOM % "3:Up;4:A;"
    guest = "@online_room;9:X;"
    if s["mode"] == "coop":
        move, then = presses(4, s["arena"], "Down")
        host += f"@select_challenge;{move}{then}:A"
    else:
        move, then = presses(4, s["host"], "Right")
        host += f"@select_jedi;{move}{then}:A;"
        move, then = presses(3, s["arena"], "Right")
        host += f"@select_arena;{move}{then}:Shot=arena;{then + 0.5}:A"
        move, then = presses(4, s["guest"], "Right")
        guest += f"@select_jedi;{move}{then}:A"
    return host, guest


def start(folder, name, commands, buttons, play_from, shots, more=None):
    env = dict(os.environ, SWROTS_BACKGROUND="1", SWROTS_NO_AUDIO="1", SWROTS_NO_DIALOGS="1", SWROTS_TEST_NOMOVIES="1",
               SWROTS_ONLINE_STUN="0", SWROTS_ONLINE_UPNP="0", SWROTS_ONLINE_LOBBY="http://127.0.0.1:9",
               SWROTS_INSTANCE=name, SWROTS_COMMANDS=commands, SWROTS_TEST_BUTTONS=buttons,
               SWROTS_TEST_INPUT=f"{play_from}:level", SWROTS_ONLINE_TRACE=str(shots))
    env.update(more or {})
    for old in (f"swrots.{name}.log", f"online-trace.{name}.csv"):
        if os.path.exists(os.path.join(folder, "logs", old)):
            os.remove(os.path.join(folder, "logs", old))
    return subprocess.Popen([os.path.join(folder, "swrots.exe"), "--play"], cwd=folder, env=env)


def read(path):
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            return f.read()
    except OSError:
        return ""


def play(args, name, s):
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as k:
        k.bind(("127.0.0.1", 0))
        host_port = k.getsockname()[1]
    relay = Relay(host_port, s["lag"], s["jitter"], s["loss"])
    relay.start()
    folders = {"host": setup(args, "host", host_port, s), "guest": setup(args, "guest", 0, s)}
    logs = {r: os.path.join(f, "logs", f"swrots.{r}.log") for r, f in folders.items()}
    host_script, guest_script = scripts(s)
    began, games, why = time.time(), {}, "the time given is over"
    try:
        games["host"] = start(folders["host"], "host", TO_MENU, host_script, args.play_from, args.shots)
        games["guest"] = start(folders["guest"], "guest", f"{TO_MENU};27:online join 127.0.0.1:{relay.port}",
                               guest_script, args.play_from + 0.7, args.shots)
        fight_at = None
        while time.time() - began < s["seconds"] + 150:
            time.sleep(1)
            crashed = [f"{r} (exit code {g.returncode & 0xFFFFFFFF:#x})" for r, g in games.items() if g.poll() is not None]
            if crashed:
                why = "CRASH: " + ", ".join(crashed)
                break
            text = read(logs["host"])
            if fight_at is None and "Online: the duel starts" in text:
                fight_at = time.time()
            if fight_at is None and time.time() - began > 170:
                why = "NO MATCH: the match had not started after 170 s"
                break
            if fight_at and time.time() - fight_at > s["seconds"]:
                break
            if "the match won by player" in text or "mission is over" in text:
                time.sleep(12)  # both back to the room
                why = "the match ended" if all(g.poll() is None for g in games.values()) else "CRASH at the match's end"
                break
    finally:
        for g in games.values():  # these two alone
            if g.poll() is None:
                g.kill()
                g.wait()
        relay.over = True
    out = os.path.join(args.results, name)
    for role, folder in folders.items():
        os.makedirs(os.path.join(out, role), exist_ok=True)
        for f in (logs[role], os.path.join(folder, "logs", f"online-trace.{role}.csv")):
            if os.path.exists(f):
                shutil.copy2(f, out)
        shots = os.path.join(folder, "screenshots")
        for f in os.listdir(shots) if os.path.isdir(shots) else ():
            shutil.copy2(os.path.join(shots, f), os.path.join(out, role))
    return out, why, relay


# --- The comparison ---------------------------------------------------------------------------------------------------

def rows(path):
    if not os.path.exists(path):
        return []
    with open(path, newline="") as f:
        result = []
        for r in csv.DictReader(f):
            try:
                result.append({k: (v if k == "role" else float(v)) for k, v in r.items()})
            except (TypeError, ValueError):  # the last line, cut as the game was ended
                pass
        return result


def longest(flags):
    """The longest time (ms) a difference stayed, and the host's state it began at, from (ms, state, differs)."""
    best, at, since, first = 0.0, None, None, None
    for ms, state, differs in flags:
        if not differs:
            since = None
            continue
        if since is None:
            since, first = ms, state
        if ms - since >= best:
            best, at = ms - since, first
    return best, at


def rounds(trace):
    """Each fight as (the one down at its end: 1, 2, 0 none; its last healths)."""
    found, fighting = [], False
    for r in trace:
        if r["round"] == 4:
            fighting = True
        elif fighting and r["round"] > 4:
            fighting = False
            down = [i for i in (1, 2) if r[f"dead{i}"] or r[f"health{i}"] <= 0]
            found.append(down[0] if len(down) == 1 else 0)
    return found


def powers(host, guest, column):
    """The host's lightnings or thrown sabers (rows from 0 to 1): how many, how many of them the guest showed within
    1.5 s, and how many the guest showed that are none of the host's."""
    def begun(trace):
        return [(b["ms"], i) for i in (1, 2) for a, b in zip(trace, trace[1:])
                if b.get(f"{column}{i}") and not a.get(f"{column}{i}")]
    here, there = begun(host), begun(guest)
    shown = 0
    for ms, i in here:
        found = next((x for x in there if x[1] == i and -100 <= x[0] - ms <= 1500), None)
        if found:
            there.remove(found)
            shown += 1
    return dict(host=len(here), shown=shown, guest_alone=len(there))


def compare(out, why, relay, s):
    host, guest = (rows(os.path.join(out, f"online-trace.{r}.csv")) for r in ("host", "guest"))
    texts = {r: read(os.path.join(out, f"swrots.{r}.log")) for r in ("host", "guest")}
    big, r = [], dict(end=why, frames=0, relay=f"{relay.sent} packets, {relay.lost} lost")
    if "CRASH" in why or "NO MATCH" in why:
        big.append(why)
    for role, text in texts.items():
        for line in text.splitlines():
            if re.search(r"\[(ERR|ERROR|FTL|FATAL)\]|desync|parted|did not answer|connection was lost", line) and \
                    "STUN" not in line and "XAudio2" not in line:  # (the sound is off here)
                big.append(f"{role}'s log: {line[:160]}")
    launch = re.findall(r"the host starts '(.*)'? \(launch", texts["host"])
    launch = [x for x in launch if re.search(r"(?:^| )map:\S", x)]
    r["match"] = " / ".join(re.findall(r"(?:v_c1|v_c2| map|^map):(\S+)", launch[0])) if launch else "?"
    if not host or not guest:
        return r, big + ["no trace of the two games"]
    by_state = {}
    for h in host:  # (a new level starts its states' numbers on: they do not repeat)
        by_state[int(h["state"])] = h
    if s["mode"] == "coop":  # (a mission has no rounds: all of it, but its first two seconds)
        for x in host + guest:
            x["round"] = 4 if x["state"] > 120 else 0
    fight = 4
    pairs = [(g, by_state[int(g["state"])]) for g in guest if int(g["state"]) in by_state]
    fighting = [(g, h) for g, h in pairs if g["round"] == fight and h["round"] == fight]
    r["frames"], r["seconds"] = len(fighting), round(sum(
        min(100.0, b[0]["ms"] - a[0]["ms"]) for a, b in zip(fighting, fighting[1:])) / 1000)
    for i in (1, 2):
        health, place, same, worst_health, apart = [], [], 0, 0.0, []
        for g, h in fighting:
            n = int(g["state"])
            past = [by_state[k] for k in range(n - 20, n + 1) if k in by_state]
            d = min(((g[f"x{i}"] - p[f"x{i}"]) ** 2 + (g[f"y{i}"] - p[f"y{i}"]) ** 2 + (g[f"z{i}"] - p[f"z{i}"]) ** 2) ** 0.5
                    for p in past)
            dh = min(abs(g[f"health{i}"] - p[f"health{i}"]) for p in past[-3:])
            same += any(g[f"seq{i}"] == p[f"seq{i}"] for p in past)
            worst_health = max(worst_health, dh)
            apart.append(d)
            health.append((g["ms"], n, dh > 1))
            place.append((g["ms"], n, d > 30))
        if not apart:
            continue
        apart_sorted = sorted(apart)
        hl, pl = longest(health), longest(place)
        r[f"P{i}"] = dict(place_mean=round(sum(apart) / len(apart), 2), place_99=round(apart_sorted[int(len(apart) * .99)], 1),
                          place_worst=round(apart_sorted[-1], 1), place_big_ms=round(pl[0]), place_big_at=pl[1],
                          health_worst=round(worst_health, 1), health_big_ms=round(hl[0]), health_big_at=hl[1],
                          same_animation=round(100 * same / len(apart), 1))
        if hl[0] > 500:
            big.append(f"player {i}'s health apart for {hl[0]:.0f} ms from state {hl[1]}")
        if pl[0] > 500:
            big.append(f"player {i} more than 30 units away for {pl[0]:.0f} ms from state {pl[1]}")
        if same < 0.9 * len(apart):
            big.append(f"player {i}: the same animation only {100 * same / len(apart):.0f} % of the fight")
    # how late the guest shows the host's states, and the longest it stood without a new one
    late = sorted(g["ms"] - h["ms"] for g, h in fighting)
    if late:
        r["behind_ms"] = [round(late[len(late) // 2]), round(late[int(len(late) * .99)])]
        gap, last = 0.0, None
        for g in guest:
            if g["round"] != fight:  # (between two rounds)
                last = None
                continue
            if last is None or g["state"] != last["state"]:
                if last is not None:
                    gap = max(gap, g["ms"] - last["ms"])
                last = g
        r["longest_wait_ms"] = round(gap)
        r["ping"] = round(sorted(g["ping"] for g, _ in fighting)[len(fighting) // 2])
    for role, trace in (("host", host), ("guest", guest)):
        steps = sorted(b["ms"] - a["ms"] for a, b in zip(trace, trace[1:]) if b["ms"] - a["ms"] < 1000)
        r[f"{role}_fps"] = round(1000 / (sum(steps) / len(steps)), 1)
    r["lightnings"], r["thrown_sabers"] = powers(host, guest, "bolts"), powers(host, guest, "saber")
    for what in ("lightnings", "thrown_sabers"):
        if r[what]["host"] >= 4 and r[what]["shown"] < 0.75 * r[what]["host"]:
            big.append(f"{what}: {r[what]['shown']} of the host's {r[what]['host']} shown by the guest")
    r["props"] = dict(broken_on_host=len(re.findall(r"prop \d+ \(.*\) gone\r?\n", texts["host"])),
                      broken_as_the_host=len(re.findall(r"broken as on the host's game\r?\n", texts["guest"])),
                      only_taken_away=len(re.findall(r"gone on the host's game: taken away", texts["guest"])),
                      broken_on_guest_alone=len(re.findall(r"broken here alone", texts["guest"])))
    if s["mode"] == "versus":
        r["rounds_lost_by"] = dict(host=rounds(host), guest=rounds(guest))
        if rounds(host) != rounds(guest):
            big.append(f"the rounds are not the same: {rounds(host)} on the host, {rounds(guest)} on the guest")
    identity = re.findall(r"identity: (.*)", texts["guest"])
    if identity:
        r["characters"] = identity
        for k, line in enumerate(identity):
            alike = [float(x) for x in re.findall(r"([\d.]+)% (?:there here|alive alike|the same)", line)]
            if int(line.split()[0]) > 100 and min(alike) < 80:
                big.append(f"the mission's characters, 10 s number {k + 1}: {line[:150]}")
    if not fighting:
        big.append("no frame of a fight on both")
    return r, big


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("scenarios", nargs="*", metavar="scenario")
    p.add_argument("--list", action="store_true")
    p.add_argument("--build", default=os.path.join(ROOT, "build"))
    p.add_argument("--gamedata", help="the game's files (default: where <build>\\bin\\GameData leads)")
    p.add_argument("--host-gamedata", type=os.path.abspath, help="the host's own game files (another release of the game)")
    p.add_argument("--guest-gamedata", type=os.path.abspath, help="the guest's")
    p.add_argument("--fps", type=int, default=60)
    p.add_argument("--play-from", type=float, default=3, help="seconds after a level's start the scripted fight begins")
    p.add_argument("--shots", type=int, default=900, help="a screenshot of both games every so many states (60 a second)")
    p.add_argument("--again", metavar="results", help="only compares a finished run's files again")
    p.add_argument("--routers", action="store_true", help="only tries to connect, each game behind a make-believe router")
    p.add_argument("--back", action="store_true", help="only tries Back in the room, the host's then the guest's")
    args = p.parse_args()
    if args.list:
        for name, s in SCENARIOS.items():
            print(f"{name:14} {s}")
        return 0
    args.build = os.path.abspath(args.build)
    args.gamedata = args.gamedata or os.path.realpath(os.path.join(args.build, "bin", "GameData"))
    args.work = os.path.join(args.build, "online-test")
    args.results = args.again or os.path.join(args.work, "results", time.strftime("%Y%m%d-%H%M%S"))
    if args.routers:
        good = [connect(args, calls) for calls in (True, False)]
        print("results:", args.results)
        return 0 if all(good) else 1
    if args.back:
        good = [back(args, leaver) for leaver in ("host", "guest")]
        print("results:", args.results)
        return 0 if all(good) else 1
    failed = 0
    for name in args.scenarios or list(SCENARIOS):
        s = SCENARIOS[name]
        if args.again:
            old = json.loads(read(os.path.join(args.results, name, "report.json")))
            relay = Relay(1, 0, 0, 0)
            out, why = os.path.join(args.results, name), old["end"]
        else:
            out, why, relay = play(args, name, s)
        report, big = compare(out, why, relay, s)
        report["big_differences"] = big
        with open(os.path.join(out, "report.json"), "w", encoding="utf-8") as f:
            json.dump(report, f, indent=1)
        failed += bool(big)
        print(f"=== {name}: {'BIG DIFFERENCES' if big else 'alike'}")
        for k, v in report.items():
            print(f"  {k}: {v}")
        sys.stdout.flush()
    print("results:", args.results)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
