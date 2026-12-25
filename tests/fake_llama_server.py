#!/usr/bin/env python3
"""Stands in for llama-server in tests. The "model" file holds the behaviour to imitate."""
import json
import os
import sys
import time
from http.server import BaseHTTPRequestHandler, HTTPServer

args = sys.argv[1:]
model = args[args.index("-m") + 1]
port = int(args[args.index("--port") + 1])
mode = open(model).read().strip()
if mode == "bad":
    print("error: failed to load model '%s'" % model, flush=True)
    sys.exit(1)
ready_at = time.time() + (3600 if mode == "hang" else 0.6)


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def do_GET(self):
        self.send_response(200 if time.time() >= ready_at else 503)
        self.send_header("Content-Length", "0")
        self.end_headers()

    def do_POST(self):
        self.rfile.read(int(self.headers["Content-Length"]))
        ok = self.headers.get("Authorization") == "Bearer " + os.environ["LLAMA_API_KEY"]
        body = json.dumps({"choices": [{"message": {"content": "ready"}}]}).encode()
        self.send_response(200 if ok else 401)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)


print("fake server listening; args: " + " ".join(args), flush=True)
HTTPServer(("127.0.0.1", port), Handler).serve_forever()
