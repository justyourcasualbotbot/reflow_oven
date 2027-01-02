#!/usr/bin/env python3
"""Connects the browser simulator to the C simulator, or to the real board.

Run it through scripts/test.sh --sim-ui. It needs nothing but Python's standard library.

  simulator (default)  starts reflow_ui_sim, lets its time pass, and passes commands on to it.
  --board              shows the text that the real board prints. View only, and sends nothing.
  --board --control    connects to the real board through reflow_link, so the page can command it.
                       Starting a run there switches the real heater output on.

The page reads GET /events (server-sent events; each message is a JSON list) and sends one text
command per POST /cmd. The bridge handles speed, pause, resume, tick and reset itself. Everything
else goes to reflow_ui_sim unchanged, so the firmware decides.
"""
import argparse
import collections
import errno
import http.server
import json
import os
import pathlib
import queue
import re
import select
import signal
import socket
import subprocess
import sys
import threading
import time

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[2]
PAGE_FILES = {
    "/": ("index.html", "text/html; charset=utf-8"),
    "/style.css": ("style.css", "text/css; charset=utf-8"),
    "/chart.js": ("chart.js", "text/javascript; charset=utf-8"),
    "/app.js": ("app.js", "text/javascript; charset=utf-8"),
}
SPEEDS = (1, 5, 10, 20)
TICK_S = 0.1
DEFAULT_PORT = 20740  # reserved for this page with portmap
ROLES = ("role guest", "role operator", "role admin")
LOOPBACK = ("127.0.0.1", "localhost")
LOCAL_NAMES = (*LOOPBACK, "[::1]")  # the last one: through a tunnel
COMMAND = re.compile(r"[a-z0-9_ .:+-]{1,400}")


class Hub:
    """Sends messages to every open page, and keeps enough to fill a page that opens later."""

    def __init__(self):
        self.lock = threading.Lock()
        self.clients = set()
        self.fixed = {}
        self.points = collections.deque(maxlen=7200)
        self.logs = collections.deque(maxlen=300)

    def publish(self, messages):
        if not messages:
            return
        text = json.dumps(messages, separators=(",", ":"))
        with self.lock:
            for msg in messages:
                self._remember(msg)
            for client in list(self.clients):
                try:
                    client.put_nowait(text)
                except queue.Full:
                    self.clients.discard(client)  # too slow; the browser connects again
                    client.gone = True

    def _remember(self, msg):
        kind = msg["type"]
        if kind == "frame":
            self.fixed["frame"] = msg
            if msg.get("pt"):
                self.points.append(msg)
        elif kind == "log":
            if msg["kind"] != "tick":
                self.logs.append(msg)
        elif kind == "reset":
            self.fixed.pop("frame", None)
            self.fixed.pop("profile", None)
            self.points.clear()
        else:
            self.fixed[kind] = msg

    def join(self):
        client = queue.Queue(maxsize=300)
        client.gone = False
        with self.lock:
            first = [{"type": "reset"}]
            first += [m for k, m in self.fixed.items() if k != "frame"]
            first += self.points
            first += self.logs
            if "frame" in self.fixed:
                first.append({**self.fixed["frame"], "pt": False})  # its point is in the list
            client.put_nowait(json.dumps(first, separators=(",", ":")))
            self.clients.add(client)
        return client

    def leave(self, client):
        with self.lock:
            self.clients.discard(client)


def log_msg(level, name, text, t=0, kind="sim"):
    return {"type": "log", "t": t, "kind": kind, "level": level, "name": name, "text": text}


class SimProcess:
    """One run of reflow_ui_sim: write a line, read the answer up to "done"."""

    def __init__(self, path):
        self.proc = subprocess.Popen(
            [str(path)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1
        )
        try:
            self.boot = self._read()
        except Exception:
            self.close()
            raise

    def _read(self):
        out = []
        for line in self.proc.stdout:
            line = line.strip()
            if not line.startswith("{"):
                if line:
                    out.append(log_msg("info", "Console", line, kind="event"))
                continue
            msg = json.loads(line)
            if "type" not in msg:
                raise ValueError(f"reflow_ui_sim sent {line}")
            if msg["type"] == "done":
                return out
            out.append(msg)
        raise RuntimeError(f"reflow_ui_sim stopped (exit code {self.proc.wait()})")

    def ask(self, line):
        try:
            self.proc.stdin.write(line + "\n")
            self.proc.stdin.flush()
        except OSError:
            pass  # _read() reports how it ended
        return self._read()

    def close(self):
        self.proc.kill()
        self.proc.wait()
        self.proc.stdout.close()
        try:
            self.proc.stdin.close()
        except OSError:
            pass  # it still held a line for the dead process


class SimSource:
    """The C simulator, kept in step with real time."""

    def __init__(self, hub, path):
        self.hub = hub
        self.path = path
        self.lock = threading.RLock()  # guards everything below
        self.speed = 10
        self.paused = False
        self.dead = False
        self.role = None
        self.sim = None
        self.stop = threading.Event()
        self.power_cycle()

    def start(self):
        threading.Thread(target=self._pace, daemon=True).start()

    def power_cycle(self):
        """A new process is a board that was switched off and on, with a cold oven."""
        with self.lock:
            self._drop_sim()
            self.hub.publish([{"type": "reset"}])
            try:
                self.sim = SimProcess(self.path)
                boot = self.sim.boot + (self.sim.ask(self.role) if self.role else [])
            except (OSError, RuntimeError, ValueError) as err:
                self._died(err)
                return
            if self.dead:
                self.dead = self.paused = False
            self.hub.publish(boot + [self._pacing()])

    def _drop_sim(self):
        if self.sim is not None:
            self.sim.close()
            self.sim = None

    def _pacing(self):
        return {"type": "pacing", "mode": "sim", "speed": self.speed, "paused": self.paused}

    def _died(self, err):
        self._drop_sim()
        self.dead = self.paused = True
        text = f"{err}. Press Reset to start it again."
        self.hub.publish([log_msg("err", "Simulator", text), self._pacing()])

    def _ask(self, line):
        with self.lock:
            if self.sim is None:
                return
            try:
                self.hub.publish(self.sim.ask(line))
            except (OSError, RuntimeError, ValueError) as err:
                self._died(err)

    def _pace(self):
        due = time.monotonic()
        while not self.stop.is_set():
            due = max(due + TICK_S, time.monotonic())  # after a hiccup, do not race to catch up
            time.sleep(max(0.0, due - time.monotonic()))
            with self.lock:
                if not self.paused:
                    self._ask(f"step {round(self.speed * TICK_S * 1000)}")

    def command(self, line):
        with self.lock:
            return self._command(line)

    def _command(self, line):
        words = line.split()
        line = " ".join(words)
        if words[0] == "speed":
            if len(words) != 2 or words[1] not in map(str, SPEEDS):
                return False
            self.speed = int(words[1])
        elif line == "pause":
            self.paused = True
        elif line == "resume":
            self.paused = self.dead
        elif line == "tick":
            self._ask("step 1000")
            return True
        elif line == "reset":
            self.power_cycle()
            return True
        else:
            if line in ROLES:
                self.role = line  # a power cycle does not change who is at the controls
            self._ask(line)
            if self.paused and words[0] != "step":
                # The firmware answers on its next turn, so a paused oven must take one.
                self._ask("step 100")
            return True
        self.hub.publish([self._pacing()])
        return True

    def close(self):
        self.stop.set()
        with self.lock:
            self._drop_sim()
            self.dead = self.paused = True


BOARD_LINE = re.compile(
    r"sensing: t=(?P<t>\d+)ms tc=(?:n/a|(?P<temp>-?[\d.]+)C cjc=(?P<cjc>-?[\d.]+)C"
    r" state=(?P<validity>\w+))"
    r" faults=0x(?P<mask>[0-9A-F]{4}) ssr=(?P<ssr>ON|OFF)"
    r"(?: phase=(?P<phase>\w+) set=(?P<set>-?[\d.]+)C duty=(?P<duty>\d+)%)?"
)


BOOT_BANNER = "reflow_oven: hello world"


class BoardParser:
    """Turns the console lines of the firmware into the messages the page knows."""

    def __init__(self):
        self.t = 0
        self.last = {}
        self.seen = False  # anything from the firmware yet
        self.banner = False  # the boot lines so far are only the banner

    def _restarted(self, t):
        self.t = t
        self.last = {}
        if not self.seen:
            return []
        return [{"type": "reset"}, log_msg("warn", "Board", "The board restarted.", t, "event")]

    def feed(self, line):
        m = BOARD_LINE.fullmatch(line)
        if m is None:
            if not line:
                return []
            level = "warn" if line.startswith("last reset") else "info"
            if "PANIC" in line or "error" in line.lower():
                level = "err"
            # The firmware prints the banner, then the reset cause. The banner may follow a line that
            # was cut off, or be lost itself.
            out = []
            banner = line.endswith(BOOT_BANNER)
            if banner or line.startswith("last reset"):
                if banner or not self.banner:
                    out = self._restarted(0)
                self.seen = True
                self.banner = banner
            return [*out, log_msg(level, "Console", line, self.t, "event")]
        out = self._restarted(int(m["t"])) if int(m["t"]) <= self.t else []
        self.seen = True
        self.banner = False
        self.t = int(m["t"])
        state = (m["phase"] or "idle").upper()
        sensor = m["validity"] or "NO SAMPLE"
        now = {"faults": f"0x{m['mask']}", "ssr": m["ssr"], "sensor": sensor, "state": state}
        for key, value in now.items():
            if self.last and self.last[key] != value:
                bad = (key, value) == ("ssr", "ON") or (key == "faults" and value != "0x0000")
                level = "err" if bad else "info"
                text = f"{key}: {self.last[key]} -> {value}"
                out.append(log_msg(level, "Board", text, self.t, "event"))
        self.last = now
        frame = {
            "type": "frame",
            "t": self.t,
            "pt": True,
            "temp": float(m["temp"]) if m["temp"] else None,
            "cjc": float(m["cjc"]) if m["cjc"] else None,
            "validity": sensor,
            "mask": int(m["mask"], 16),
            "ssr": m["ssr"] == "ON",
            "run": m["phase"] is not None,
            "state": state,
        }
        if m["phase"]:
            frame["set"] = float(m["set"])
            frame["duty"] = float(m["duty"])
        else:
            frame["duty"] = 0.0
        return [*out, frame]


def publish_board_mode(hub, path, mode):
    """The names and limits come from the simulator: it is built from the same firmware source."""
    sim = SimProcess(path)
    sim.close()
    boot = [m for m in sim.boot if m["type"] == "boot"]
    hub.publish([*boot, {"type": "pacing", "mode": mode, "speed": 1, "paused": False}])


class LinkSource:
    """The real board, watched and commanded through reflow_link (tests/sim/link_tool.c)."""

    def __init__(self, hub, path, device):
        self.hub = hub
        publish_board_mode(hub, path, "link")
        self.proc = subprocess.Popen(
            [str(pathlib.Path(path).with_name("reflow_link")), "--json", device],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            text=True,
            bufsize=1,
            start_new_session=True,  # ctrl-c ends the bridge first, which then ends this
        )
        self.lock = threading.Lock()

    def start(self):
        threading.Thread(target=self._listen, daemon=True).start()

    def _listen(self):
        for line in self.proc.stdout:
            msg = json.loads(line)
            if msg["type"] == "log":
                print(f"{msg['t'] / 1000:9.1f} s  {msg['name']:22} {msg['text']}", flush=True)
            self.hub.publish([msg])
        text = f"The connection to the board ended (exit code {self.proc.wait()}). Start it again."
        print(f"[sim-ui] {text}", flush=True)
        self.hub.publish([{"type": "link", "up": False}, log_msg("err", "Link", text)])

    def command(self, line):
        if line.split()[:1] == ["quit"]:
            return False
        try:
            with self.lock:
                self.proc.stdin.write(line + "\n")
                self.proc.stdin.flush()
        except (OSError, ValueError):
            pass  # _listen() reports how it ended
        return True

    def close(self):
        self.proc.terminate()
        try:
            self.proc.wait(timeout=3)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait()


class BoardSource:
    """The real board, read through scripts/monitor.sh. It never sends anything."""

    def __init__(self, hub, path, monitor=None):
        self.hub = hub
        publish_board_mode(hub, path, "board")
        self.proc = subprocess.Popen(
            monitor or [str(ROOT / "scripts/monitor.sh")],
            cwd=ROOT,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            errors="replace",
            start_new_session=True,
        )

    def start(self):
        threading.Thread(target=self._listen, daemon=True).start()

    def _listen(self):
        parser = BoardParser()
        for line in self.proc.stdout:
            print(line.rstrip(), flush=True)
            self.hub.publish(parser.feed(line.strip()))
        self.proc.stdout.close()
        text = f"The serial monitor stopped (exit code {self.proc.wait()})."
        print(f"[sim-ui] {text}", flush=True)
        self.hub.publish([{"type": "link", "up": False}, log_msg("err", "Board", text, parser.t)])

    def command(self, _line):
        return False

    def close(self):
        for sig in (signal.SIGTERM, signal.SIGKILL):
            try:
                if self.proc.poll() is None:
                    os.killpg(self.proc.pid, sig)
                self.proc.wait(timeout=5)
                return
            except ProcessLookupError:
                return
            except subprocess.TimeoutExpired:
                continue


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    timeout = 30  # seconds a silent or stuck browser may hold a thread
    hub = None
    source = None
    loopback = False  # listening on this computer only

    def log_message(self, *_args):
        pass

    def _reply(self, status, body=b"", content_type="text/plain; charset=utf-8"):
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        path = self.path.split("?", 1)[0]
        if path == "/events":
            self._events()
        elif path in PAGE_FILES:
            name, content_type = PAGE_FILES[path]
            self._reply(200, (HERE / name).read_bytes(), content_type)
        else:
            self._reply(404, b"not found\n")

    def _events(self):
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.send_header("Cache-Control", "no-store")
        self.send_header("Connection", "close")
        self.end_headers()
        self.close_connection = True
        client = self.hub.join()
        try:
            while not client.gone:
                try:
                    data = client.get(timeout=10)
                    self.wfile.write(f"data: {data}\n\n".encode())
                except queue.Empty:
                    self.wfile.write(b": still here\n\n")
                self.wfile.flush()
        except OSError:
            pass  # the page was closed
        finally:
            self.hub.leave(client)

    def do_POST(self):
        length = self.headers.get("Content-Length", "")
        if self.path != "/cmd" or not re.fullmatch("[0-9]{1,4}", length) or int(length) > 1000:
            self.close_connection = True
            self._reply(400, b"bad request\n")
            return
        line = self.rfile.read(int(length)).decode("ascii", "replace").strip().lower()
        # A page from another site cannot set this header, so it cannot press buttons here. Nor can
        # one that made its own name point to this computer: then the name in Host is wrong.
        name = re.sub(r":\d*$", "", self.headers.get("Host", "").lower())
        if self.headers.get("X-Reflow-Sim") != "1" or (self.loopback and name not in LOCAL_NAMES):
            self._reply(403, b"forbidden\n")
        elif not COMMAND.fullmatch(line) or not self.source.command(line):
            self._reply(400, b"not a command\n")
        else:
            self._reply(200, b"ok\n")


class Server(http.server.ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True


def open_server(host, port):
    """Never moves to another port by itself: a tunnel leads to this one, and others are reserved."""
    try:
        return Server((host, port), Handler)
    except OSError as err:
        hint = ""
        if err.errno == errno.EADDRINUSE:
            hint = " Is the simulator already running? Stop it, or choose another port with --port."
        raise SystemExit(f"sim-ui: error: cannot listen on {host}:{port}: {err.strerror}.{hint}")


def listener(port):
    """The process that listens on this port: its pid, 0 if it is another user's, None if nobody."""
    sockets = set()
    for line in pathlib.Path("/proc/net/tcp").read_text().splitlines()[1:]:
        fields = line.split()
        if fields[3] == "0A" and int(fields[1].split(":")[1], 16) == port:  # 0A: listening
            sockets.add(f"socket:[{fields[9]}]")
    if not sockets:
        return None
    for fd in pathlib.Path("/proc").glob("[0-9]*/fd/*"):
        try:
            if os.readlink(fd) in sockets:
                return int(fd.parts[2])
        except OSError:
            continue  # it ended, or belongs to someone else
    return 0


def stop_server(port):
    """Stops the page server on this port, started from any terminal. Leaves other programs alone."""
    pid = listener(port)
    if pid is None:
        print(f"[sim-ui] not running: nothing listens on port {port}")
        return
    try:
        handle = os.pidfd_open(pid) if pid else None
        command = pathlib.Path(f"/proc/{pid}/cmdline").read_bytes().split(b"\0") if pid else []
    except (ProcessLookupError, FileNotFoundError):
        print("[sim-ui] stopped")  # it ended by itself just now
        return
    if not any(pathlib.PurePath(os.fsdecode(part)).name == "bridge.py" for part in command[:3]):
        raise SystemExit(f"sim-ui: error: port {port} belongs to another program, which was left alone")
    try:
        signal.pidfd_send_signal(handle, signal.SIGTERM)
    except ProcessLookupError:
        pass
    # It may need a few seconds to let go of the board.
    if not select.select([handle], [], [], 15)[0]:
        raise SystemExit(f"sim-ui: error: process {pid} did not stop within 15 s")
    print("[sim-ui] stopped")


def main():
    ap = argparse.ArgumentParser(prog="scripts/test.sh --sim-ui", description="Browser simulator.")
    ap.add_argument("--board", action="store_true", help="show the real board (view only)")
    ap.add_argument(
        "--control",
        action="store_true",
        help="with --board: also command it. StartRun then switches the real heater output on",
    )
    ap.add_argument("--device", default="/dev/ttyACM0", help="with --control (default: %(default)s)")
    ap.add_argument("--port", type=int, default=DEFAULT_PORT, help="default: %(default)s")
    ap.add_argument("--bind", help="address to listen on (default: this computer only)")
    ap.add_argument("--stop", action="store_true", help="stop the page server on --port, then exit")
    ap.add_argument("--sim", default=ROOT / "build/host-debug/reflow_ui_sim", help=argparse.SUPPRESS)
    args = ap.parse_args()
    if args.stop:
        stop_server(args.port)
        return

    # A container's own loopback cannot be reached from outside, but its address can.
    in_container = os.path.exists("/.dockerenv")
    host = args.bind or ("0.0.0.0" if in_container else "127.0.0.1")
    if args.control and not args.board:
        ap.error("--control needs --board")
    if args.control and host not in LOOPBACK:
        ap.error("--control has no login, so it only listens on this computer. Use an SSH tunnel")
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(0))

    hub = Hub()
    server = open_server(host, args.port)
    if args.control:
        source = LinkSource(hub, args.sim, args.device)
    else:
        source = (BoardSource if args.board else SimSource)(hub, args.sim)
    Handler.hub, Handler.source, Handler.loopback = hub, source, host in LOOPBACK
    source.start()
    shown = host
    if host == "0.0.0.0":
        shown = socket.gethostbyname(socket.gethostname()) if in_container else socket.gethostname()
    what = "the real board (view only)" if args.board else "the simulated oven"
    if args.control:
        what = "the real board WITH CONTROL: StartRun switches the heater output on"
    print(f"[sim-ui] showing {what}")
    print(f"[sim-ui] open http://{shown}:{server.server_port}/   (ctrl-c stops it)", flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print()
    finally:
        source.close()


if __name__ == "__main__":
    main()
