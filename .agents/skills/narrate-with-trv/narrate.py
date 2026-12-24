#!/usr/bin/env python3
"""Speak through one TRV stream that stays open between commands.

    narrate.py say [--model ID] [--no-wait] [--now] "text"
    narrate.py stop

Run it from the repository root. The first `say` opens the stream in the background, and it closes
after ten idle minutes. Lines play in order.
  --no-wait  return as soon as this line starts playing
  --now      cut off the current line, drop waiting ones, and say this instead
"""
import argparse, contextlib, fcntl, hashlib, json, os, socket, subprocess, sys, tempfile, threading, time
from pathlib import Path

IDLE_SECONDS = float(os.environ.get("TRV_NARRATE_IDLE", 600))


def find_trv():
    for path in [Path("build/trv"), *sorted(Path("build").glob("*/trv"))]:
        if path.is_file() and os.access(path, os.X_OK):
            return str(path.resolve())
    sys.exit("narrate: build/trv is missing. Run make first.")


def private_folder():
    """One folder per user, closed to others: anyone who can reach the socket can speak."""
    folder = Path(tempfile.gettempdir()) / f"trv-narrate-{os.getuid()}"
    folder.mkdir(mode=0o700, exist_ok=True)
    info = folder.lstat()
    if folder.is_symlink() or info.st_uid != os.getuid() or info.st_mode & 0o077:
        sys.exit(f"narrate: {folder} is not private to this user.")
    return folder


class Stream:
    """One `trv stream` process and the state of its sessions."""

    def __init__(self, trv):
        self.process = subprocess.Popen([trv, "stream"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        self.changed = threading.Condition()
        self.sessions = {}
        self.ready = self.dead = False
        self.problem = "TRV stopped unexpectedly."
        threading.Thread(target=self.read, daemon=True).start()
        with self.changed:
            self.changed.wait_for(lambda: self.ready or self.dead)
        if self.dead:
            raise RuntimeError(self.problem)

    def read(self):
        for line in self.process.stdout:
            event = json.loads(line)
            kind, session = event["type"], self.sessions.get(event.get("session"))
            if kind == "error" and not event.get("session"):
                # TRV rejects some messages before reading their session. Only one is open.
                session = next(iter(self.sessions.values()), None)
            with self.changed:
                if kind == "ready":
                    self.ready = True
                elif kind == "session_started" and session:
                    session["model"] = event["voice"]["model"]
                elif kind == "speaking" and session:
                    session["speaking"] = True
                elif kind in ("finished", "interrupted") and session:
                    session["result"] = session["result"] or kind
                elif kind == "error":
                    problem = event.get("message") or event.get("code") or self.problem
                    if not session:
                        self.problem = problem
                    elif not session["result"]:  # later errors only follow from the first
                        session["result"], session["problem"] = "error", problem
                self.changed.notify_all()
        with self.changed:
            self.dead = True
            self.changed.notify_all()

    def send(self, **message):
        try:
            self.process.stdin.write(json.dumps(message) + "\n")
            self.process.stdin.flush()
        except (OSError, ValueError):
            pass  # the reader reports the exit

    def close(self):
        self.send(type="shutdown")
        with contextlib.suppress(OSError):
            self.process.stdin.close()
        try:
            self.process.wait(5)
        except subprocess.TimeoutExpired:
            self.process.kill()


class Server:
    def __init__(self, trv):
        self.trv, self.stream, self.seen = trv, None, None
        self.turn = threading.Lock()    # one line plays at a time
        self.state = threading.Lock()   # guards the fields below
        self.current, self.count, self.cutoff, self.waiting = None, 0, 0, 0
        self.last_used = time.monotonic()

    def fingerprint(self):
        """Changes after a rebuild, a voice install or an edited configuration."""
        home = os.environ.get("TRV_HOME") or os.path.expanduser("~/.local/share/trv")
        def stamp(path):
            try:
                return os.stat(path).st_mtime_ns
            except OSError:
                return None
        return [stamp(p) for p in (self.trv, ".trv.json", home + "/voices", home + "/runtime")]

    def say(self, request, reply):
        with self.state:
            self.count += 1
            number, self.waiting = self.count, self.waiting + 1
            if request["now"]:
                self.cutoff = number
                if self.current:
                    self.stream.send(type="interrupt", session=self.current)
        try:
            with self.turn:
                self.speak(number, request, reply)
        finally:
            with self.state:
                self.waiting -= 1
                self.last_used = time.monotonic()

    def speak(self, number, request, reply):
        seen = self.fingerprint()
        if self.stream and (self.stream.dead or seen != self.seen):
            self.stream.close()
            self.stream = None
        if not self.stream:
            self.stream, self.seen = Stream(self.trv), seen
        stream, name = self.stream, str(number)
        session = stream.sessions[name] = {"result": None, "model": None, "speaking": False}
        with self.state:
            if number < self.cutoff:
                return reply(result="interrupted")
            voice = {"voice": {"model": request["model"]}} if request["model"] else {}
            stream.send(type="start", session=name, **voice)
            self.current = name
        stream.send(type="append", session=name, text=request["text"])
        stream.send(type="finish", session=name)
        with stream.changed:
            done = lambda: session["result"] or stream.dead
            if not request["wait"]:
                stream.changed.wait_for(lambda: session["speaking"] or done())
                if not done():
                    reply(result="speaking", model=session["model"])
            stream.changed.wait_for(done)
        with self.state:
            self.current = None
        del stream.sessions[name]
        reply(result=session["result"] or "error", model=session["model"],
              problem=session.get("problem", stream.problem))

    def handle(self, connection):
        sent = False
        def reply(**answer):
            nonlocal sent
            if not sent:
                sent = True
                with contextlib.suppress(OSError):
                    connection.sendall(json.dumps(answer).encode())
                    connection.shutdown(socket.SHUT_WR)  # the caller may go on while speech plays
        with connection:
            try:
                data = b"".join(iter(lambda: connection.recv(65536), b""))
                request = json.loads(data)
                self.say(request, reply)
            except Exception as error:  # report it to the caller, and keep serving
                reply(result="error", problem=str(error) or type(error).__name__)

    def run(self, listener):
        listener.settimeout(min(1, IDLE_SECONDS))
        while True:
            try:
                connection, _ = listener.accept()
            except TimeoutError:
                with self.state:
                    if not self.waiting and time.monotonic() - self.last_used > IDLE_SECONDS:
                        break
                continue
            connection.settimeout(None)
            first = connection.recv(1)
            if first == b"q":
                if self.current:
                    self.stream.send(type="interrupt", session=self.current)
                self.finish(listener)
                connection.close()
                return
            with self.state:
                self.last_used = time.monotonic()
            threading.Thread(target=self.handle, args=(connection,), daemon=True).start()
        self.finish(listener)

    def finish(self, listener):
        os.unlink(listener.getsockname())
        listener.close()
        if self.stream:
            self.stream.close()


def connect(path):
    client = socket.socket(socket.AF_UNIX)
    try:
        client.connect(str(path))
        return client
    except OSError:
        client.close()
        return None


def serve(path, trv):
    listener = socket.socket(socket.AF_UNIX)
    with contextlib.suppress(FileNotFoundError):
        os.unlink(path)  # left by a server that was killed; the caller holds the start lock
    listener.bind(path)
    listener.listen(16)
    Server(trv).run(listener)


def open_client(path, trv):
    client = connect(path)
    if client:
        return client
    with open(path.with_suffix(".lock"), "w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        client = connect(path)  # another command may have started it meanwhile
        if client:
            return client
        with open(path.with_suffix(".log"), "w") as log:
            subprocess.Popen([sys.executable, os.path.abspath(__file__), "_serve", str(path), trv],
                             stdin=subprocess.DEVNULL, stdout=log, stderr=log, start_new_session=True)
        for _ in range(200):
            client = connect(path)
            if client:
                return client
            time.sleep(0.025)
    sys.exit(f"narrate: the background stream did not start. See {path.with_suffix('.log')}")


def main():
    if sys.argv[1:2] == ["_serve"]:
        return serve(*sys.argv[2:4])
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    say = commands.add_parser("say")
    say.add_argument("--model")
    say.add_argument("--no-wait", action="store_true")
    say.add_argument("--now", action="store_true")
    say.add_argument("text")
    commands.add_parser("stop")
    options = parser.parse_args()

    trv = find_trv()
    key = hashlib.sha256(f"{Path.cwd().resolve()}\n{trv}".encode()).hexdigest()[:12]
    path = private_folder() / f"{key}.sock"
    if options.command == "stop":
        client = connect(path)
        if client:
            client.sendall(b"q")
            client.recv(1)
        return
    if not options.text.strip():
        sys.exit("narrate: nothing to say.")
    with open_client(path, trv) as client:
        client.sendall(b"s" + json.dumps({"text": options.text, "model": options.model,
                                          "wait": not options.no_wait, "now": options.now}).encode())
        client.shutdown(socket.SHUT_WR)
        data = b"".join(iter(lambda: client.recv(65536), b""))
    answer = json.loads(data) if data else {"result": "error", "problem": "The background stream closed."}
    if answer["result"] == "error":
        sys.exit("narrate: " + answer["problem"])
    print(answer["result"] + (f" ({answer['model']})" if answer.get("model") else ""))


if __name__ == "__main__":
    main()
