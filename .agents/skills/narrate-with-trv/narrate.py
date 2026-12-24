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
# How long TRV may take to get ready, or to begin a line, before it counts as stuck.
STUCK_SECONDS = float(os.environ.get("TRV_NARRATE_STUCK", 30))
START_SECONDS = 15
MAXIMUM_TEXT_BYTES = 64 * 1024  # TRV's own limit
MAXIMUM_SOCKET_PATH = 100       # macOS allows 104 bytes
VERSION = "3"  # raise when commands and the background process would misunderstand each other


def find_trv():
    for path in [Path("build/trv"), *sorted(Path("build").glob("*/trv"))]:
        if path.is_file() and os.access(path, os.X_OK):
            return str(path.resolve())
    sys.exit("narrate: build/trv is missing. Run make first.")


def private_folder():
    """One folder per user, closed to others: anyone who can reach the socket can speak."""
    folder = Path(tempfile.gettempdir()) / f"trv-narrate-{os.getuid()}"
    if len(os.fsencode(folder)) + len("/123456789012.sock") > MAXIMUM_SOCKET_PATH:
        folder = Path("/tmp") / folder.name
    folder.mkdir(mode=0o700, exist_ok=True)
    info = folder.lstat()
    if folder.is_symlink() or info.st_uid != os.getuid() or info.st_mode & 0o077:
        sys.exit(f"narrate: {folder} is not private to this user.")
    return folder


class Stream:
    """One `trv stream` process and the state of its sessions."""

    def __init__(self, trv):
        self.process = subprocess.Popen([trv, "stream"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        encoding="utf-8", errors="replace")
        self.changed = threading.Condition()
        self.writing = threading.Lock()
        self.sessions = {}
        self.ready = self.dead = False
        self.broken = False  # TRV reported a failure that this process may not recover from
        self.problem = "TRV stopped unexpectedly."
        threading.Thread(target=self.read, daemon=True).start()

    def wait_until_ready(self):
        with self.changed:
            self.changed.wait_for(lambda: self.ready or self.dead, STUCK_SECONDS)
        if not self.ready:
            self.broken = True
            raise RuntimeError(self.problem if self.dead else "TRV did not get ready. Is the audio device busy?")

    def read(self):
        try:
            for line in self.process.stdout:
                try:
                    event = json.loads(line)
                except ValueError:
                    continue
                with self.changed:
                    self.record(event)
                    self.changed.notify_all()
        finally:
            with self.changed:
                self.dead = True
                self.changed.notify_all()

    def record(self, event):
        kind, session = event.get("type"), self.sessions.get(event.get("session"))
        if kind == "ready":
            self.ready = True
        elif kind == "error":
            problem = event.get("message") or event.get("code") or self.problem
            if event.get("recoverable") is False:
                self.broken = True
            if not event.get("session"):
                # TRV rejects some messages before reading their session. Only one is open.
                session = next(iter(self.sessions.values()), None)
            if not session:
                self.problem = problem
                return
            if event.get("code") == "invalid_state":
                session["closed"] = True
            if not session["result"]:  # later errors only follow from the first
                session["result"], session["problem"] = "error", problem
        elif session:
            if kind == "session_started":
                session["model"] = event["voice"]["model"]
            elif kind == "speaking":
                session["speaking"] = True
            elif kind in ("finished", "interrupted"):
                session["result"] = session["result"] or kind
                session["closed"] = True

    def send(self, **message):
        with self.writing, contextlib.suppress(OSError, ValueError):  # the reader reports an exit
            # A TRV that stops reading would block this write, and everyone behind it, for good.
            watchdog = threading.Timer(min(5, STUCK_SECONDS), self.process.kill)
            watchdog.daemon = True
            watchdog.start()
            try:
                self.process.stdin.write(json.dumps(message, ensure_ascii=False) + "\n")
                self.process.stdin.flush()
            finally:
                watchdog.cancel()

    def close(self):
        if self.broken:
            self.process.kill()
        else:
            self.send(type="shutdown")
        with contextlib.suppress(OSError):
            self.process.stdin.close()
        try:
            self.process.wait(5)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()


class Server:
    def __init__(self, trv, listener):
        self.trv, self.listener, self.stream, self.seen = trv, listener, None, None
        self.state = threading.Condition()  # guards the fields below
        self.current, self.count, self.cutoff = None, 0, 0
        self.queue = []  # line numbers in order of arrival; the first one has the turn
        self.stopping = False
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

    def cut_off(self):
        """Interrupts the current line. The caller holds self.state."""
        if self.current:
            self.stream.send(type="interrupt", session=self.current)

    def say(self, request, reply, abandoned):
        with self.state:
            if self.stopping:
                return reply(result="closing")  # the command asks a new background process instead
            self.count += 1
            number = self.count
            self.queue.append(number)
            if request["now"]:
                self.cutoff = number
                self.cut_off()
        try:
            with self.state:
                self.state.wait_for(lambda: self.queue[0] == number)
            if not self.dropped(number) and not abandoned():
                self.speak(number, request, reply)
            reply(result="interrupted")  # ignored if the line already has its answer
        finally:
            with self.state:
                self.queue.remove(number)
                self.last_used = time.monotonic()
                self.state.notify_all()

    def dropped(self, number):
        return self.stopping or number < self.cutoff

    def speak(self, number, request, reply):
        seen = self.fingerprint()
        if self.stream and (self.stream.dead or self.stream.broken or seen != self.seen):
            self.stream.close()
            self.stream = None
        if not self.stream:
            self.stream, self.seen = Stream(self.trv), seen
            self.stream.wait_until_ready()
        stream, name = self.stream, str(number)
        session = {"result": None, "model": None, "speaking": False, "closed": False}
        with self.state:
            if self.dropped(number):
                return
            stream.sessions[name] = session
            voice = {"voice": {"model": request["model"]}} if request["model"] else {}
            stream.send(type="start", session=name, **voice)
            self.current = name
        try:
            stream.send(type="append", session=name, text=request["text"])
            stream.send(type="finish", session=name)
            with stream.changed:
                stopped = lambda: session["result"] or stream.dead
                if not stream.changed.wait_for(lambda: session["speaking"] or stopped(), STUCK_SECONDS):
                    stream.broken = True
                    raise RuntimeError("TRV did not begin speaking.")
                if not request["wait"] and not stopped():
                    reply(result="speaking", model=session["model"])
                stream.changed.wait_for(stopped)
            if session["result"] == "error" and session["model"]:
                # A line can fail while its session stays open, which would block the next one.
                stream.send(type="interrupt", session=name)
                with stream.changed:
                    if not stream.changed.wait_for(lambda: session["closed"] or stream.dead, 5):
                        stream.broken = True
        finally:
            with self.state:
                self.current = None
                del stream.sessions[name]
        reply(result=session["result"] or "error", model=session["model"],
              problem=session.get("problem", stream.problem))

    def handle(self, connection):
        answered = False

        def reply(**answer):
            nonlocal answered
            if not answered:
                answered = True
                with contextlib.suppress(OSError):
                    connection.sendall(json.dumps(answer).encode())
                    connection.shutdown(socket.SHUT_WR)  # the caller may go on while speech plays

        def abandoned():
            """Whether the command that asked was stopped while its line waited."""
            try:
                return connection.recv(1, socket.MSG_PEEK | socket.MSG_DONTWAIT) == b""
            except BlockingIOError:
                return False
            except OSError:
                return True

        with connection:
            try:
                connection.settimeout(5)
                data = b""
                while not data.endswith(b"\n"):
                    part = connection.recv(65536)
                    if not part:
                        return
                    data += part
                connection.settimeout(None)
                request = json.loads(data)
                if request["command"] == "stop":
                    self.stop()
                    reply(result="stopped")
                else:
                    self.say(request, reply, abandoned)
            except Exception as error:  # report it to the caller, and keep serving
                reply(result="error", problem=str(error) or type(error).__name__)

    def retire(self):
        """Stops taking lines. The socket goes first, so that new commands start a new process."""
        with self.state:
            if not self.stopping:
                self.stopping = True
                os.unlink(self.listener.getsockname())
                self.cut_off()

    def stop(self):
        self.retire()
        with self.state:  # let the callers of dropped lines hear back
            settled = self.state.wait_for(lambda: not self.queue, 3)
        if not settled and self.stream:
            self.stream.process.kill()

    def run(self):
        self.listener.settimeout(min(0.2, IDLE_SECONDS))
        callers = []
        while True:
            try:
                connection, _ = self.listener.accept()
            except socket.timeout:  # TimeoutError only since Python 3.10
                if self.stopping:
                    break  # everyone who connected before the socket went has been taken
                with self.state:
                    idle = not self.queue and time.monotonic() - self.last_used > IDLE_SECONDS
                if idle:
                    self.retire()
                continue
            with self.state:
                self.last_used = time.monotonic()
            callers = [caller for caller in callers if caller.is_alive()]
            callers.append(threading.Thread(target=self.handle, args=(connection,), daemon=True))
            callers[-1].start()
        self.listener.close()
        for caller in callers:
            caller.join(10)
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
    # Held until this process ends. Only its holder may create or remove the socket, so a new
    # process waits for the last one to finish speaking and closing.
    owner = open(Path(path).with_suffix(".owner"), "w")
    deadline = time.monotonic() + START_SECONDS
    while True:
        try:
            fcntl.flock(owner, fcntl.LOCK_EX | fcntl.LOCK_NB)
            break
        except BlockingIOError:
            if time.monotonic() > deadline:
                return  # the other process is alive after all
            time.sleep(0.02)
    listener = socket.socket(socket.AF_UNIX)
    with contextlib.suppress(FileNotFoundError):
        os.unlink(path)  # left by a process that was killed
    listener.bind(path)
    listener.listen(128)
    Server(trv, listener).run()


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
        for _ in range(int(START_SECONDS / 0.025)):
            client = connect(path)
            if client:
                return client
            time.sleep(0.025)
    sys.exit(f"narrate: the background stream did not start. See {path.with_suffix('.log')}")


def ask(client, request):
    data = b""
    with client, contextlib.suppress(ConnectionError):
        client.sendall(json.dumps(request).encode() + b"\n")
        data = b"".join(iter(lambda: client.recv(65536), b""))
    return json.loads(data) if data else {"result": "error", "problem": "The background stream closed."}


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

    if options.command == "say":
        if not options.text.strip():
            sys.exit("narrate: nothing to say.")
        try:
            size = len(options.text.encode())
        except UnicodeEncodeError:
            sys.exit("narrate: the text must be valid UTF-8.")
        if size > MAXIMUM_TEXT_BYTES:
            sys.exit("narrate: the text is longer than 64 KiB.")
    trv = find_trv()
    key = hashlib.sha256(f"{VERSION}\n{Path.cwd().resolve()}\n{trv}".encode()).hexdigest()[:12]
    path = private_folder() / f"{key}.sock"
    if options.command == "stop":
        client = connect(path)
        if client:
            ask(client, {"command": "stop"})
        return
    request = {"command": "say", "text": options.text, "model": options.model,
               "wait": not options.no_wait, "now": options.now}
    answer = {"result": "closing"}
    while answer["result"] == "closing":  # it was stopping, and has not spoken this line
        answer = ask(open_client(path, trv), request)
    if answer["result"] == "error":
        sys.exit("narrate: " + answer["problem"])
    print(answer["result"] + (f" ({answer['model']})" if answer.get("model") else ""))


if __name__ == "__main__":
    main()
