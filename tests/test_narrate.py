#!/usr/bin/env python3
"""Tests the narration helper against a stand-in for `trv stream`. Silent; needs no build."""
import os, subprocess, sys, tempfile, time, unittest
from pathlib import Path

HELPER = Path(__file__).resolve().parent.parent / ".agents/skills/narrate-with-trv/narrate.py"
FAKE = """#!%s
import json, sys, threading, time
def emit(**e): print(json.dumps(e), flush=True)
def log(t): open("log", "a").write(t + "\\n")
log("launch"); emit(type="ready"); live = None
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
        text = m["text"]; log("say " + text)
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
