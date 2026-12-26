"""The program in a real terminal: a pseudo-terminal on Linux and macOS, ConPTY on Windows.

Set DORLI to the path of the program.
"""

import os
import pathlib
import signal
import sys
import threading
import time

import pyte
import pytest

WINDOWS = sys.platform == "win32"


class Terminal:
    """Starts the program and keeps what a user would see."""

    def __init__(self, args, rows=24, cols=80, env=None):
        program = os.path.abspath(os.environ["DORLI"])
        self.screen = pyte.Screen(cols, rows)
        self.raw = b""
        self.lock = threading.Lock()
        environment = {**os.environ, "TERM": "xterm-256color", **(env or {})}
        command = [program] + [str(a) for a in args]
        self.status = None
        if WINDOWS:
            import winpty
            self.stream = pyte.Stream(self.screen)
            self.process = winpty.PtyProcess.spawn(command, dimensions=(rows, cols), env=environment)
        else:
            import pty
            self.stream = pyte.ByteStream(self.screen)
            self.pid, self.fd = pty.fork()
            if self.pid == 0:
                try:
                    os.read(0, 1)           # wait until the size of the window is set
                    os.execve(program, command, environment)
                finally:
                    os._exit(127)
            self.resize(rows, cols)
            os.write(self.fd, b"\n")
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.reader.start()

    def _read(self):
        while True:
            try:
                data = self.process.read(65536) if WINDOWS else os.read(self.fd, 65536)
            except (EOFError, OSError):
                return
            if not data:
                if WINDOWS:
                    time.sleep(0.01)
                    continue
                return
            with self.lock:
                self.raw += data.encode("utf-8") if WINDOWS else data
                self.stream.feed(data)

    def resize(self, rows, cols):
        with self.lock:             # first, as in a real terminal: the program may answer at once
            self.screen.resize(rows, cols)
        if WINDOWS:
            self.process.setwinsize(rows, cols)
        else:
            import fcntl
            import struct
            import termios
            fcntl.ioctl(self.fd, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))

    def send(self, text):
        """Text as a terminal sends it, or bytes to cut it anywhere."""
        if WINDOWS:
            self.process.write(text)
            return
        data = text.encode("utf-8") if isinstance(text, str) else text
        while data:
            data = data[os.write(self.fd, data[:1024]):]

    def text(self):
        with self.lock:
            return "\n".join(line.rstrip() for line in self.screen.display)

    def picture(self):
        """The text when the program has stopped drawing: it may come in several pieces."""
        text, since, end = self.text(), time.time(), time.time() + 10
        while time.time() - since < 0.3 and time.time() < end:
            time.sleep(0.02)
            now = self.text()
            if now != text:
                text, since = now, time.time()
        return text

    def wait_for(self, needle, timeout=10):
        end = time.time() + timeout
        while needle not in self.text():
            assert time.time() < end, "%r is not on the screen:\n%s\n%r" % (needle, self.text(), self.raw[-1500:])
            time.sleep(0.02)

    def wait_gone(self, needle, timeout=10):
        end = time.time() + timeout
        while needle in self.text():
            assert time.time() < end, "%r is still on the screen:\n%s" % (needle, self.text())
            time.sleep(0.02)

    def wait_draft(self, data):
        """Wait until what is typed is on the disk: a second after the change, and what the disk of a busy computer takes."""
        end = time.time() + 15
        while not any((data / "drafts").glob("*.json")):
            assert time.time() < end, "there is no draft:\n" + self.text()
            time.sleep(0.02)

    def key(self, text, name):
        """Send a key and wait until the program says that it has got it."""
        self.send(text)
        self.wait_for("Last: " + name)

    def alive(self):
        if WINDOWS:
            return self.process.isalive()
        if self.status is None:
            pid, status = os.waitpid(self.pid, os.WNOHANG)
            if pid:
                self.status = status
        return self.status is None

    def wait_exit(self, timeout=10):
        end = time.time() + timeout
        while self.alive():
            assert time.time() < end, "the program goes on:\n" + self.text()
            time.sleep(0.02)
        code = self.process.exitstatus if WINDOWS else os.waitstatus_to_exitcode(self.status)
        assert code == 0

    def signal(self, name):
        os.kill(self.pid, getattr(signal, name))

    def kill(self):
        """End the program at once, as if the computer stopped."""
        if WINDOWS:
            try:
                os.kill(self.process.pid, signal.SIGTERM)       # TerminateProcess
            except PermissionError:
                pass                # it is ending already: Windows first completes what the program does with the disk
        else:
            self.signal("SIGKILL")
        end = time.time() + 20
        while self.alive():
            assert time.time() < end, "the program cannot be killed"
            time.sleep(0.02)

    def stop(self):
        if self.alive():
            self.kill()
        if WINDOWS:
            return
        self.reader.join(1)
        os.close(self.fd)


@pytest.fixture
def start():
    made = []

    def run(*args, **kw):
        data = (kw.get("env") or {}).get("DORLI_DATA")
        if data and (os.path.isdir(data) or os.path.isdir(os.path.dirname(data)) and not os.path.exists(data)):
            library = pathlib.Path(data) / "library.json"
            library.parent.mkdir(exist_ok=True)
            if not library.exists():                    # no question about copying the new books
                library.write_text('{"format": 1, "folders": [], "copy_books": false}', encoding="utf-8")
        made.append(Terminal(args, **kw))
        return made[-1]
    yield run
    for t in made:
        t.stop()
