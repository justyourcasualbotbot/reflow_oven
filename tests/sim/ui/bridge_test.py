#!/usr/bin/env python3
"""Checks the browser simulator without a browser: the C simulator, the bridge, and the board parser.

Usage: bridge_test.py <path to reflow_ui_sim>   (CTest runs it as ui_sim_test)
"""
import http.client
import json
import os
import pathlib
import signal
import subprocess
import sys
import tempfile
import threading
import time
import unittest

import bridge

SIM = sys.argv.pop(1) if len(sys.argv) > 1 else bridge.ROOT / "build/host-debug/reflow_ui_sim"


class Sim:
    def __init__(self):
        self.proc = bridge.SimProcess(SIM)
        self.boot = next(m for m in self.proc.boot if m["type"] == "boot")
        self.out = []

    def __call__(self, *lines):
        self.out = [m for line in lines for m in self.proc.ask(line)]
        return next((m for m in reversed(self.out) if m["type"] == "frame"), None)

    def logged(self, name, text=""):
        return any(m["type"] == "log" and m["name"] == name and text in m["text"] for m in self.out)


def bit(code):
    return 1 << code


class SimTest(unittest.TestCase):
    def setUp(self):
        self.sim = Sim()
        self.addCleanup(self.sim.proc.close)

    def test_sac305_runs_to_the_end(self):
        frame = self.sim("start sac305", *["step 60000"] * 20)
        self.assertEqual(frame["state"], "COMPLETED")
        self.assertEqual(frame["mask"], 0)
        self.assertFalse(frame["ssr"])
        self.assertTrue(230 < frame["peak"] < 245, frame["peak"])
        points = [m for m in self.sim.out if m["type"] == "frame" and m["pt"]]
        self.assertEqual({b["t"] // 1000 - a["t"] // 1000 for a, b in zip(points, points[1:])}, {1})

    def test_every_fault_code_can_be_reached(self):
        # start a run?, injection, seconds, expected fault codes
        cases = [
            (True, "open", 2, {1, 5}),
            (True, "short", 2, {2, 5}),
            (True, "noise", 2, {3}),
            (True, "spi", 2, {4}),
            (True, "stale", 2, {4, 5}),
            (True, "runaway", 5, {6}),
            (True, "stall", 6, {8}),
            (False, "overtemp", 20, {7}),
            (False, "stuck", 60, {10}),
        ]
        for run, name, seconds, codes in cases:
            with self.subTest(name):
                sim = Sim()
                self.addCleanup(sim.proc.close)
                # F16 allows for 60 s of leftover heat after the heater goes OFF, or after power-up.
                idle_s = 60 if name == "stuck" else 1
                frame = sim(f"step {idle_s * 1000}", *(["start sac305", "step 60000"] if run else []))
                self.assertEqual(frame["mask"], 0)
                frame = sim(f"inject {name}", f"step {seconds * 1000}")
                self.assertEqual(frame["mask"], sum(map(bit, codes)))
                self.assertFalse(frame["run"])
                self.assertFalse(frame["ssr"])
                frame = sim("restore", "step 1000", "reset_fault", "step 1000")
                self.assertEqual(frame["mask"], 0)
                self.assertTrue(sim("start sac305", "step 1000")["run"])

    def test_a_probe_outside_the_oven_trips_f15(self):
        frame = self.sim("inject fallout", "start sac305", *["step 60000"] * 2)
        self.assertEqual((frame["mask"], frame["latched"]), (bit(9), bit(9)))
        self.assertEqual(self.sim("clear_fault", "step 100")["mask"], bit(9))
        self.assertTrue(self.sim.logged("Faults", "ResetFault"))
        self.assertEqual(self.sim("reset_fault", "step 100")["mask"], 0)

    def test_the_firmware_guards_a_run(self):
        self.sim("start sac305 tuning", "step 100")
        self.assertTrue(self.sim.logged("CommandRejected", "NOT_PERMITTED"))
        self.assertTrue(self.sim("role admin", "start sac305 tuning", "step 1000")["tuning"])
        frame = self.sim("pid 50000 300 90000 2000", "step 100")
        self.assertEqual(frame["gains"], [50000, 300, 90000])
        for refused in ("pid 1 1 1 3000", "cal 1", "limits 250 200 900", "save soak:100:1:0"):
            self.sim(refused, "step 100")
            self.assertTrue(self.sim.logged("CommandRejected"), refused)
        frame = self.sim("override 120", "step 100")
        self.assertEqual((frame["overridden"], frame["target"]), (True, 120.0))
        frame = self.sim("button", "step 1000")
        self.assertEqual((frame["state"], frame["ssr"]), ("ABORTED", False))

    def test_settings_and_the_custom_profile(self):
        self.sim("start ram", "step 100")
        self.assertTrue(self.sim.logged("CommandRejected", "PROFILE_INVALID"))
        frame = self.sim("save preheat:120:1.5:0 reflow:200:1:5", "cal -1.5", "step 1000")
        saved = next(m["profile"] for m in self.sim.out if m["type"] == "profile")
        self.assertEqual([s["target"] for s in saved["segments"]], [120.0, 200.0])
        self.assertEqual((frame["usable"], frame["cal"]), ([True] * 3, -1.5))
        frame = self.sim("limits 250 240 1000", "step 100")
        self.assertEqual((frame["max_target"], frame["usable"]), (220.0, [False, True, True]))
        self.sim("limits 281 240 1000", "step 100")
        self.assertTrue(self.sim.logged("CommandRejected", "LIMIT_OUT_OF_RANGE"))

    def test_repairing_a_very_hot_oven_is_not_sensor_noise(self):
        self.assertGreater(self.sim("inject stuck", *["step 60000"] * 8)["chamber"], 330)
        self.assertEqual(self.sim("restore", "step 10000", "reset_fault", "step 100")["mask"], 0)

    def test_a_positive_offset_does_not_keep_f4(self):
        self.sim("cal 10", "step 1000", "inject overtemp")
        frame = self.sim(*["step 100"] * 65)
        self.assertEqual(frame["mask"] & bit(7), bit(7))
        self.assertEqual(self.sim("restore", "step 5000", "reset_fault", "step 100")["mask"], 0)

    def test_the_offset_is_known_without_a_sensor(self):
        self.assertEqual(self.sim("inject open", "step 1000", "cal 5", "step 1000")["cal"], 5.0)

    def test_nonsense_changes_nothing(self):
        before = self.sim("step 100")
        for line in ("bogus", "start", "start 9", "step x", "step 1e9", "override", "pid 1 2 3",
                     "cal nan", "save a:b:c:d", "save soak:1", "inject x", "role root", "", "abort 1"):
            self.sim(line)
            self.assertTrue(line == "" or self.sim.logged("Input"), line)
        after = self.sim("step 100")
        self.assertEqual(after["t"], before["t"] + 100)
        self.assertEqual({**after, "t": 0}, {**before, "t": 0})


class BoardParserTest(unittest.TestCase):
    def test_idle_run_and_reset(self):
        p = bridge.BoardParser()
        line = "sensing: t=1000ms tc=24.75C cjc=25.31C state=VALID faults=0x0000 ssr=OFF"
        (frame,) = p.feed(line)
        self.assertEqual((frame["temp"], frame["state"], frame["ssr"]), (24.75, "IDLE", False))
        out = p.feed("sensing: t=2000ms tc=-1.50C cjc=25.31C state=OPEN faults=0x0022 ssr=ON"
                     " phase=soak set=150.00C duty=42%")
        self.assertEqual((out[-1]["duty"], out[-1]["set"], out[-1]["mask"]), (42.0, 150.0, 0x22))
        self.assertEqual({m["text"] for m in out[:-1] if m["level"] == "err"},
                         {"faults: 0x0000 -> 0x0022", "ssr: OFF -> ON"})
        self.assertIsNone(p.feed("sensing: t=3000ms tc=n/a faults=0x0000 ssr=OFF")[-1]["temp"])
        self.assertIn("sensor: NO SAMPLE -> VALID", [m.get("text") for m in p.feed(line.replace("t=1", "t=4"))])
        self.assertEqual(p.feed(""), [])
        out = p.feed(line)
        self.assertEqual([m["type"] for m in out], ["reset", "log", "frame"])
        self.assertEqual(out[1]["text"], "The board restarted.")

    def test_boot_lines_belong_to_the_new_boot(self):
        first = "sensing: t=1207ms tc=24.75C cjc=25.31C state=VALID faults=0x0000 ssr=OFF"
        banner, cause = "reflow_oven: hello world", "last reset: reset pin"
        restart = ["reset", "log", "log"]  # clear the page, "The board restarted.", the line itself
        p = bridge.BoardParser()
        for line, want in (
            ("[monitor] streaming", ["log"]),
            (banner, ["log"]),  # nothing seen before it, so not a restart
            (cause, ["log"]),
            (first, ["frame"]),
            ("sensing: t=22" + banner, restart),
            (cause, ["log"]),
            (banner, restart),  # again before the first sample
            (banner, restart),
            (cause, ["log"]),
            (first, ["frame"]),
            (cause, restart),  # the banner was lost
            (first, ["frame"]),
            (first, ["reset", "log", "frame"]),  # both boot lines were lost
        ):
            out = p.feed(line)
            self.assertEqual([m["type"] for m in out], want, line)
            if out[-1]["type"] == "log":
                self.assertEqual({m["t"] for m in out if m["type"] == "log"}, {0})


class BoardSourceTest(unittest.TestCase):
    def test_shows_the_monitor_and_sends_nothing(self):
        hub = bridge.Hub()
        line = "sensing: t=1000ms tc=24.75C cjc=25.31C state=VALID faults=0x0000 ssr=OFF"
        source = bridge.BoardSource(hub, SIM, ["sh", "-c", f"echo '{line}'; exec sleep 60"])
        source.start()
        end = time.monotonic() + 5
        while "frame" not in hub.fixed and time.monotonic() < end:
            time.sleep(0.01)
        self.assertEqual(hub.fixed["frame"]["temp"], 24.75)
        self.assertEqual(hub.fixed["pacing"]["mode"], "board")
        self.assertFalse(source.command("abort"))
        source.close()
        self.assertIsNotNone(source.proc.poll())

    STOP_SIGNALS = (signal.SIGTERM, signal.SIGINT, signal.SIGHUP)

    def monitor(self, port):
        """scripts/monitor.sh as it runs in its container, reading a pseudo-terminal."""
        proc = subprocess.Popen(
            [bridge.ROOT / "scripts/monitor.sh"],
            env={**os.environ, "WS_WORKSPACE": "stm32", "MONITOR_DEV": os.ttyname(port)},
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            start_new_session=True,
            # A shell cannot trap a signal that was ignored when it started.
            preexec_fn=lambda: [signal.signal(sig, signal.SIG_DFL) for sig in self.STOP_SIGNALS],
        )

        def kill():
            if proc.returncode is None:  # afterwards the number may belong to another process
                try:
                    os.killpg(proc.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass

        limit = threading.Timer(10, kill)  # ends a read that would wait forever
        limit.start()
        self.addCleanup(proc.stdout.close)
        self.addCleanup(proc.wait)
        self.addCleanup(kill)
        self.addCleanup(limit.cancel)
        self.assertIn("streaming", proc.stdout.readline())
        return proc

    def test_a_stopped_monitor_lets_go_of_the_port(self):
        """Only the script gets the signal, as in its container; cat must stop with it."""
        ours, port = os.openpty()
        self.addCleanup(os.close, ours)
        self.addCleanup(os.close, port)
        for sig in self.STOP_SIGNALS:
            with self.subTest(sig=sig.name):
                proc = self.monitor(port)
                os.write(ours, b"hello\n")
                self.assertEqual(proc.stdout.readline(), "hello\n")
                proc.send_signal(sig)
                rest, _ = proc.communicate(timeout=3)  # ends only when cat has closed the pipe
                self.assertIn("closed", rest)
                self.assertEqual(proc.returncode, 0)

    def test_the_monitor_reports_a_lost_board(self):
        ours, port = (os.fdopen(fd, "rb", 0) for fd in os.openpty())
        with ours, port:
            proc = self.monitor(port.fileno())
        rest, _ = proc.communicate(timeout=3)
        self.assertIn("still plugged in", rest)
        self.assertEqual(proc.returncode, 1)


class SourceTest(unittest.TestCase):
    """The bridge's own commands, without real time passing."""

    def make(self, path=SIM):
        hub = bridge.Hub()
        source = bridge.SimSource(hub, path)
        self.addCleanup(source.close)
        return hub, source

    def test_role_survives_a_reset_and_nonsense_does_not(self):
        hub, source = self.make()
        for line in ("pause", "role  admin", "role root", "reset"):
            self.assertTrue(source.command(line))
        self.assertEqual(hub.fixed["frame"]["role"], "ADMIN")
        self.assertTrue(hub.fixed["pacing"]["paused"])

    def test_a_paused_oven_answers_and_ticks(self):
        hub, source = self.make()
        source.command("pause")
        start = hub.fixed["frame"]["t"]
        source.command("start sac305")
        self.assertTrue(hub.fixed["frame"]["run"])
        source.command("tick")
        self.assertEqual(hub.fixed["frame"]["t"], start + 1100)
        source.command("resume")
        self.assertFalse(hub.fixed["pacing"]["paused"])

    def test_a_late_page_gets_every_point_once_and_no_ticks(self):
        hub, source = self.make()
        source.command("start sac305")
        source.command("step 60000")
        first = json.loads(hub.join().get_nowait())
        times = [m["t"] for m in first if m["type"] == "frame" and m["pt"]]
        self.assertEqual((len(times), len(set(times))), (60, 60))
        self.assertFalse(first[-1]["pt"])
        self.assertIn("RunStarted", [m["name"] for m in first if m["type"] == "log"])
        self.assertNotIn("tick", [m["kind"] for m in first if m["type"] == "log"])

    def test_a_broken_simulator_is_cleaned_up_and_can_be_reset(self):
        with tempfile.TemporaryDirectory() as folder:
            fake = pathlib.Path(folder) / "sim"
            fake.write_text("#!/bin/sh\necho '{\"type\":\"done\"}'\nread x\necho '{}'\nexec sleep 60\n")
            fake.chmod(0o755)
            hub, source = self.make(fake)
            proc = source.sim.proc
            source.command("abort")
            self.assertIsNotNone(proc.poll())
            self.assertIsNone(source.sim)
            source.command("resume")
            self.assertTrue(hub.fixed["pacing"]["paused"])
            source.path = SIM
            source.command("reset")
            self.assertFalse(hub.fixed["pacing"]["paused"])
            self.assertEqual(hub.fixed["frame"]["state"], "IDLE")


class HttpTest(unittest.TestCase):
    def setUp(self):
        hub = bridge.Hub()
        self.source = bridge.SimSource(hub, SIM)
        bridge.Handler.hub, bridge.Handler.source = hub, self.source
        self.server = bridge.Server(("127.0.0.1", 0), bridge.Handler)
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.source.start()

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        self.source.close()

    def connect(self):
        return http.client.HTTPConnection("127.0.0.1", self.server.server_port, timeout=5)

    def post(self, line, headers=None):
        c = self.connect()
        c.request("POST", "/cmd", line, {"X-Reflow-Sim": "1"} if headers is None else headers)
        reply = c.getresponse()
        reply.read()
        c.close()
        return reply.status

    def test_a_busy_port_is_an_error(self):
        with self.assertRaisesRegex(SystemExit, "already running"):
            bridge.open_server("127.0.0.1", self.server.server_port)

    def test_a_page_sees_a_fault_and_the_recovery(self):
        c = self.connect()
        self.addCleanup(c.close)
        c.request("GET", "/events")
        stream = c.getresponse()

        def wait(want):
            end = time.monotonic() + 5
            while time.monotonic() < end:
                line = stream.readline()
                self.assertTrue(line, "the bridge closed the stream")
                if line.startswith(b"data: "):
                    for msg in json.loads(line[6:]):
                        if want(msg):
                            return msg
            self.fail("the page never saw it")

        self.assertEqual(wait(lambda m: m["type"] == "boot")["ram_id"], 3)
        self.assertEqual(self.post("speed 20"), 200)
        self.assertEqual(self.post("start sac305"), 200)
        wait(lambda m: m["type"] == "frame" and m["temp"] > 30)
        self.assertEqual(self.post("inject open"), 200)
        wait(lambda m: m["type"] == "frame" and m["mask"] and m["state"] == "ABORTED")
        self.assertEqual(self.post("restore"), 200)
        wait(lambda m: m["type"] == "frame" and m["validity"] == "VALID")
        self.assertEqual(self.post("reset_fault"), 200)
        wait(lambda m: m["type"] == "frame" and m["mask"] == 0)
        self.assertEqual(self.post("reset"), 200)
        wait(lambda m: m["type"] == "reset")
        self.assertLess(wait(lambda m: m["type"] == "frame")["t"], 5000)
        c.close()

    def test_refusals(self):
        self.assertEqual(self.post("start sac305", headers={}), 403)
        self.assertEqual(self.post("step 1\nabort"), 400)
        self.assertEqual(self.post("speed 7"), 400)
        self.assertEqual(self.post("x" * 1001), 400)
        c = self.connect()
        for path, status in (("/", 200), ("/app.js", 200), ("/../bridge.py", 404)):
            c.request("GET", path)
            reply = c.getresponse()
            reply.read()
            self.assertEqual(reply.status, status, path)
        c.close()


if __name__ == "__main__":
    unittest.main(verbosity=2)
