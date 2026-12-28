"""The way to the internet, with a site on this computer. The last test goes to a real one, only on the build servers."""

import http.server
import json
import os
import pathlib
import socket
import struct
import subprocess
import threading
import time

import pytest

PROGRAM = pathlib.Path(os.environ.get("DORLI", "build/dorli")).resolve()
DUMP = PROGRAM.with_name(PROGRAM.name.replace("dorli", "online_dump"))
calls = []


class Site(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        path = self.path
        calls.append((path, dict(self.headers)))
        if path == "/drop" or (path == "/drop-once" and sum(p == path for p, _h in calls) == 1):
            self.connection.close()
        elif path == "/slow":
            time.sleep(3)
        elif path.startswith("/to"):
            self.answer(302, b"", {"/to-page": "/page", "/to-file": "file:///etc/passwd", "/to-ftp": "ftp://localhost/x"}.get(path, path))
        elif path == "/half":
            self.answer(200, b"half", length=8)
        elif path == "/large":
            self.answer(200, b"x" * 100000)
        elif path in ("/404", "/429", "/500"):
            self.answer(int(path[1:]), b"no")
        else:
            self.answer(200, "Страница".encode())

    def answer(self, code, body, location=None, length=None):
        try:
            self.send_response(code)
            if location:
                self.send_header("Location", location)
            self.send_header("Content-Length", str(length or len(body)))
            self.end_headers()
            self.wfile.write(body)
        except ConnectionError:
            pass                            # the program does not want the rest

    def log_message(self, *_args):
        pass


@pytest.fixture(scope="module")
def site():
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Site)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    yield "http://127.0.0.1:%d" % server.server_port
    server.shutdown()


def get(url, **more):
    task = json.dumps(dict(more, do="get", url=url)) + "\n"
    env = {**os.environ, "NO_PROXY": "127.0.0.1", "no_proxy": "127.0.0.1"}
    return json.loads(subprocess.run([DUMP], input=task.encode(), stdout=subprocess.PIPE, timeout=60, check=True, env=env).stdout)


def test_a_page_and_a_redirect(site):
    calls.clear()
    assert get(site + "/page", http=True) == {"size": 16, "start": "Страница", "total": 16}
    assert get(site + "/to-page", http=True)["start"] == "Страница"
    headers = json.dumps([h for _p, h in calls])
    assert "dorli-cpp/" in headers and "@" not in headers


@pytest.mark.parametrize("path, why", [
    ("/404", "nothing was found"), ("/429", "too many requests, try again later"), ("/500", "HTTP 500"),
    ("/half", "the connection was lost"), ("/to-file", "the site has sent an address that is not safe"),
    ("/to-ftp", "the site has sent an address that is not safe"),
    ("/to-itself", "the site sends from one address to another without end")])
def test_errors(site, path, why):
    assert get(site + path, http=True) == {"error": why}


def test_a_dropped_connection_is_tried_once_more(site):
    calls.clear()
    assert get(site + "/drop-once", http=True)["start"] == "Страница"
    assert "error" in get(site + "/drop", http=True)
    assert [p for p, _h in calls].count("/drop") == 2


def test_a_connection_dropped_while_it_is_made_is_tried_once_more():
    server = socket.create_server(("127.0.0.1", 0))
    made = []

    def drop():
        while True:
            try:
                c = server.accept()[0]
            except OSError:
                return
            made.append(1)
            c.recv(1)                       # the beginning of the encryption
            c.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("HH" if os.name == "nt" else "ii", 1, 0))
            c.close()                       # not politely
    threading.Thread(target=drop, daemon=True).start()
    assert "error" in get("https://127.0.0.1:%d/" % server.getsockname()[1])
    assert len(made) == 2
    server.close()


def test_a_large_answer_and_a_slow_site(site):
    assert get(site + "/large", http=True, max=99999) == {"error": "the file is too large"}
    assert get(site + "/large", http=True, max=100000)["size"] == 100000
    start = time.monotonic()
    assert get(site + "/slow", http=True, seconds=0.3) == {"error": "stopped"}
    assert time.monotonic() - start < 2.5


def test_only_https(site):
    calls.clear()
    assert get(site + "/page") == {"error": "the site has sent an address that is not safe"}
    assert get("file:///etc/passwd", http=True) == {"error": "the site has sent an address that is not safe"}
    assert not calls


@pytest.mark.skipif(not os.environ.get("GITHUB_ACTIONS"), reason="needs the internet")
def test_the_certificates_of_the_system():
    got = get("https://api.github.com/zen")
    # The site may refuse the build servers: it says so after the certificate was checked.
    assert "size" in got or got["error"] in ("HTTP 403", "too many requests, try again later"), got
