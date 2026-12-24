#!/usr/bin/env python3
"""Tests the narration helper against a stand-in for `trv stream`. Silent; needs no build."""
import os, subprocess, sys, tempfile, time, unittest
from pathlib import Path

HELPER = Path(__file__).resolve().parent.parent / ".agents/skills/narrate-with-trv/narrate.py"
FAKE = """#!%s
import json, sys, threading, time
def emit(**e): print(json.dumps(e), flush=True)
def log(t): open("log", "a").write(t + "\\n")
import os
log("launch")
if os.path.exists("hang"): time.sleep(60)
print("not json"); emit(type="ready")
if os.path.exists("deaf"): time.sleep(60)
live = None; lost = False; text = ""
def end(s, seconds):
    global live
    time.sleep(seconds)
    if live == s: live = None; log("end"); emit(type="finished", session=s)
for line in sys.stdin:
    m = json.loads(line); s = m.get("session")
    if m["type"] == "start":
        model = m.get("voice", {}).get("model", "slt")
        if live: emit(type="error", session=s, code="invalid_state", message="overlap")
        elif model == "nope": emit(type="error", code="invalid_voice_settings", message="Voice model unavailable.")
        else: live = s; emit(type="session_started", session=s, voice={"model": model})
    elif m["type"] == "append" and live == s:
        text = m["text"]
        if text == "refuse":  # as for backpressure: the session stays open
            emit(type="error", session=s, code="backpressure", recoverable=True, message="Refused."); continue
        lost = lost or text == "device"
        if lost:
            live = None
            emit(type="error", session=s, code="audio_unavailable", recoverable=False, message="Device lost."); continue
        log("say " + text[:40])
        if text == "crash": sys.exit(1)
        emit(type="accepted", session=s); emit(type="speaking", session=s)
    elif m["type"] == "finish" and live == s:
        threading.Thread(target=end, args=(s, 3 if text.startswith("long") else 0.1), daemon=True).start()
    elif m["type"] == "interrupt" and live == s: live = None; log("cut"); emit(type="interrupted", session=s)
    elif m["type"] == "shutdown": break
    else: emit(type="error", session=s, code="invalid_state", message="No active session.")
log("exit")
""" % sys.executable


class Narrate(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.root = Path(self.folder.name)
        (self.root / "build").mkdir()
        self.trv = self.root / "build/trv"
        self.trv.write_text(FAKE)
        self.trv.chmod(0o755)
        self.env = {**os.environ, "TRV_HOME": str(self.root / "home"), "TRV_NARRATE_IDLE": "20"}

    def tearDown(self):
        self.run_helper("stop")
        self.folder.cleanup()

    def start(self, *arguments):
        return subprocess.Popen([sys.executable, HELPER, *arguments], cwd=self.root, env=self.env,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)

    def run_helper(self, *arguments):
        process = self.start(*arguments)
        out, error = process.communicate(timeout=20)
        return process.returncode, out.strip(), error.strip()

    def log(self):
        path = self.root / "log"
        return path.read_text().splitlines() if path.exists() else []

    def wait_for(self, line):
        deadline = time.time() + 10
        while line not in self.log():
            self.assertLess(time.time(), deadline, f"{line} missing from {self.log()}")
            time.sleep(0.02)

    def test_one_stream_serves_every_line(self):
        self.assertEqual(self.run_helper("say", "one"), (0, "finished (slt)", ""))
        self.assertEqual(self.run_helper("say", "--model", "rms", 'quotes " and \n lines'), (0, "finished (rms)", ""))
        self.assertEqual(self.log().count("launch"), 1)
        self.run_helper("stop")
        self.wait_for("exit")

    def test_simultaneous_first_calls_share_a_stream_and_take_turns(self):
        jobs = [self.start("say", str(i)) for i in range(6)]
        for job in jobs:
            self.assertEqual(job.communicate(timeout=20), ("finished (slt)\n", ""))
        log = self.log()
        self.assertEqual((log.count("launch"), log.count("end")), (1, 6))
        spoken = [line.split()[0] for line in log if line != "launch"]
        self.assertEqual(spoken, ["say", "end"] * 6)

    def test_no_wait_returns_while_speaking(self):
        self.assertEqual(self.run_helper("say", "--no-wait", "long"), (0, "speaking (slt)", ""))
        self.assertNotIn("end", self.log())

    def test_now_cuts_off_the_line_and_drops_waiting_ones(self):
        first = self.start("say", "long one")
        self.wait_for("say long one")
        second = self.start("say", "long two")
        time.sleep(0.5)
        self.assertEqual(self.run_helper("say", "--now", "urgent"), (0, "finished (slt)", ""))
        self.assertTrue(first.communicate(timeout=20)[0].startswith("interrupted"))
        self.assertTrue(second.communicate(timeout=20)[0].startswith("interrupted"))
        self.assertEqual(self.log(), ["launch", "say long one", "cut", "say urgent", "end"])

    def test_errors_are_reported_and_recovered_from(self):
        code, _, error = self.run_helper("say", "--model", "nope", "hi")
        self.assertEqual((code, error), (1, "narrate: Voice model unavailable."))
        self.assertEqual(self.run_helper("say", "crash")[0], 1)
        self.assertEqual(self.run_helper("say", "back")[:2], (0, "finished (slt)"))
        self.assertEqual(self.run_helper("say", "  ")[0], 1)

    def test_a_rebuild_or_new_configuration_restarts_the_stream(self):
        self.run_helper("say", "one")
        (self.root / ".trv.json").write_text("{}")
        self.assertEqual(self.run_helper("say", "two")[0], 0)
        self.assertEqual(self.log().count("launch"), 2)
        os.utime(self.trv, (1, 1))
        self.assertEqual(self.run_helper("say", "three")[0], 0)
        self.assertEqual(self.log().count("launch"), 3)

    def test_a_line_right_after_stop_is_spoken(self):
        for i in range(8):
            self.assertEqual(self.run_helper("say", f"before {i}")[1], "finished (slt)")
            self.assertEqual(self.run_helper("stop")[0], 0)
            self.assertEqual(self.run_helper("say", f"after {i}")[:2], (0, "finished (slt)"))

    def test_a_trv_that_stops_reading_does_not_block_everyone(self):
        self.env["TRV_NARRATE_STUCK"] = "2"
        (self.root / "deaf").touch()
        started = time.time()
        self.assertEqual(self.run_helper("say", "\u00e9" * 32000)[0], 1)
        (self.root / "deaf").unlink()
        self.assertEqual(self.run_helper("say", "two")[0], 0)
        self.assertLess(time.time() - started, 12)

    def test_a_burst_of_first_calls_shares_one_stream(self):
        jobs = [self.start("say", str(i)) for i in range(40)]
        for job in jobs:
            self.assertEqual(job.communicate(timeout=60), ("finished (slt)\n", ""))
        self.assertEqual(self.log().count("launch"), 1)

    def test_waiting_lines_play_in_order(self):
        jobs = [self.start("say", "long one")]
        self.wait_for("say long one")
        for i in range(4):
            jobs.append(self.start("say", f"waiting {i}"))
            time.sleep(0.5)
        for job in jobs:
            job.communicate(timeout=20)
        self.assertEqual([line for line in self.log() if "waiting" in line], [f"say waiting {i}" for i in range(4)])

    def test_stop_drops_waiting_lines_without_reopening(self):
        jobs = [self.start("say", "long one")]
        self.wait_for("say long one")
        jobs += [self.start("say", f"waiting {i}") for i in range(5)]
        time.sleep(1)
        self.assertEqual(self.run_helper("stop")[0], 0)
        for job in jobs:
            out, error = job.communicate(timeout=20)
            self.assertTrue(out.startswith("interrupted"), (out, error))
        self.wait_for("exit")
        self.assertEqual(self.log(), ["launch", "say long one", "cut", "exit"])

    def test_a_stuck_trv_is_reported_and_replaced(self):
        self.env["TRV_NARRATE_STUCK"] = "0.5"
        (self.root / "hang").touch()
        self.assertIn("did not get ready", self.run_helper("say", "one")[2])
        (self.root / "hang").unlink()
        self.assertEqual(self.run_helper("say", "two")[:2], (0, "finished (slt)"))

    def test_a_failed_line_does_not_affect_the_next(self):
        jobs = [self.start("say", "refuse") for _ in range(3)] + [self.start("say", "fine") for _ in range(3)]
        errors = [job.communicate(timeout=20)[1] for job in jobs]
        self.assertEqual(errors, ["narrate: Refused.\n"] * 3 + [""] * 3)

    def test_a_lost_audio_device_reopens_the_stream(self):
        self.assertIn("Device lost", self.run_helper("say", "device")[2])
        self.assertEqual(self.run_helper("say", "back")[0], 0)
        self.assertEqual(self.log().count("launch"), 2)

    def test_a_cancelled_command_does_not_speak_later(self):
        first = self.start("say", "long one")
        self.wait_for("say long one")
        second = self.start("say", "stale")
        time.sleep(0.7)
        second.kill()
        second.communicate()
        first.communicate(timeout=20)
        self.assertEqual(self.run_helper("say", "next")[0], 0)
        self.assertNotIn("say stale", self.log())

    def test_unusable_text_is_refused(self):
        self.assertIn("64 KiB", self.run_helper("say", "a" * 70000)[2])
        self.assertIn("UTF-8", self.run_helper("say", b"\xff")[2])

    def test_a_long_temporary_path_still_works(self):
        long = self.root / ("x" * 90)
        long.mkdir()
        self.env["TMPDIR"] = str(long)
        self.assertEqual(self.run_helper("say", "one")[0], 0)

    def test_idle_stream_closes_itself(self):
        self.env["TRV_NARRATE_IDLE"] = "0.3"
        self.run_helper("say", "one")
        self.wait_for("exit")

    def test_missing_build_is_explained(self):
        self.trv.unlink()
        self.assertIn("Run make first", self.run_helper("say", "hi")[2])
        self.trv.write_text(FAKE)
        self.trv.chmod(0o755)


if __name__ == "__main__":
    unittest.main()
