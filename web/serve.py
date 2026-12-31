#!/usr/bin/env python3
"""dewfog stats: a local page that checks Dewfog export files and shows what they add up to.

    make verify                      # builds ./dewfog-verify
    python3 web/serve.py             # then open http://127.0.0.1:8137

In the page, choose a folder (or drop files). Every .dewfog file is sent to this
server, which plays the game again with ./dewfog-verify and answers with the result.
Nothing leaves this computer: the server only listens on 127.0.0.1.

Options:
    --port N        port to listen on (default 8137)
    --verify PATH   checker to use (default: dewfog-verify next to the Makefile)
"""

import argparse
import json
import os
import subprocess
import sys
import tempfile
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import unquote

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
MAX_BYTES = 64 * 1024 * 1024 + 4096   # REPLAY_MAX_BYTES plus the header
VERIFY_TIMEOUT = 120                   # seconds; an hour of play checks in about one


CHECKERS = os.path.join(ROOT, "checkers")   # one dewfog-verify per rules version, kept by the Makefile


def file_rules(data):
    """The rules fingerprint a file says it was made with (header bytes 12..15), or None."""
    if len(data) < 16 or data[:8] != b"DEWFOG\x1a\x01":
        return None
    return "%08x" % int.from_bytes(data[12:16], "little")


def pick_checker(data, default):
    """The kept checker for this file's rules, if there is one; otherwise the default."""
    rules = file_rules(data)
    if rules:
        kept = os.path.join(CHECKERS, "dewfog-verify-" + rules)
        if os.access(kept, os.X_OK):
            return kept, rules, True
    return default, rules, False


def verify(data, name, default_checker):
    """Run the right checker on one file's bytes. Returns its JSON answer as a dict."""
    checker, rules, kept = pick_checker(data, default_checker)
    fd, path = tempfile.mkstemp(suffix=".dewfog")
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(data)
        try:
            out = subprocess.run([checker, path], capture_output=True, text=True, timeout=VERIFY_TIMEOUT)
        except subprocess.TimeoutExpired:
            return {"valid": False, "reason": "The check took too long."}
        line = out.stdout.strip().splitlines()[-1] if out.stdout.strip() else ""
        try:
            result = json.loads(line)
        except ValueError:
            return {"valid": False, "reason": "The checker gave no answer: " + (out.stderr.strip()[:200] or "unknown error")}
    finally:
        os.unlink(path)
    result["file"] = name   # the name the page knows it by, not our temp file
    if not result.get("valid") and rules and not kept and "different game rules" in result.get("reason", ""):
        result["reason"] = (f"Made with older game rules ({rules}), and no checker for those rules was kept, "
                            "so it can't be played again. Games saved from now on stay checkable after updates.")
    return result


class Handler(BaseHTTPRequestHandler):
    checker = None

    def log_message(self, fmt, *args):
        pass   # keep the terminal quiet

    def send(self, code, body, ctype):
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def ours(self):
        """Is the request really for this computer? A web page elsewhere can point its own
        name at 127.0.0.1, but then the Host it asks for is still that name."""
        port = self.server.server_address[1]
        return self.headers.get("Host", "") in (f"127.0.0.1:{port}", f"localhost:{port}")

    def do_GET(self):
        if not self.ours():
            return self.send(403, b"forbidden", "text/plain")
        if self.path in ("/", "/index.html"):
            with open(os.path.join(HERE, "index.html"), "rb") as f:
                self.send(200, f.read(), "text/html; charset=utf-8")
        elif self.path == "/api/hello":
            ok = os.access(self.checker, os.X_OK)
            self.send(200, json.dumps({"checker": ok}).encode(), "application/json")
        else:
            self.send(404, b"not found", "text/plain")

    def do_POST(self):
        if not self.ours():
            return self.send(403, b"forbidden", "text/plain")
        if self.path != "/api/verify":
            return self.send(404, b"not found", "text/plain")
        # only our own page may ask: browsers send Origin on cross-site posts
        origin = self.headers.get("Origin")
        host = self.headers.get("Host", "")
        if origin and origin not in ("http://" + host,):
            print(f"refused a check from another page ({origin}); open http://{host} instead", flush=True)
            return self.send(403, b"forbidden", "text/plain")
        try:
            length = int(self.headers.get("Content-Length") or 0)
        except ValueError:
            length = 0
        name = os.path.basename(unquote(self.headers.get("X-File-Name", "export.dewfog")))[:200]
        name = "".join(c if c.isprintable() else "?" for c in name)   # it is printed in the terminal
        if length <= 0 or length > MAX_BYTES:
            body = {"valid": False, "reason": "The file is empty or too big to be a Dewfog export."}
        else:
            body = verify(self.rfile.read(length), name, self.checker)
        print(f"checked {name}: " + ("verified" if body.get("valid") else "rejected: " + body.get("reason", "")), flush=True)
        self.send(200, json.dumps(body).encode(), "application/json")


def main():
    ap = argparse.ArgumentParser(description="Local dewfog stats page.")
    ap.add_argument("--port", type=int, default=8137)
    ap.add_argument("--verify", default=os.path.join(ROOT, "dewfog-verify"))
    args = ap.parse_args()
    if not os.access(args.verify, os.X_OK):
        sys.exit(f"Checker not found at {args.verify}. Build it first with: make verify")
    Handler.checker = os.path.abspath(args.verify)
    server = ThreadingHTTPServer(("127.0.0.1", args.port), Handler)
    print(f"dewfog stats: open http://127.0.0.1:{args.port}   (Ctrl+C to stop)")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
