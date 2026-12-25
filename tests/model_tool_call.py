#!/usr/bin/env python3
"""Manual check that the installed model can call a tool. Run after choosing a model.

    python3 tests/model_tool_call.py
"""
import json, os, subprocess, sys, time, urllib.request

data = os.path.expanduser("~/.local/share/forgestudio")
manifest = json.load(open(os.path.join(data, "runtime_manifest.json")))
base = "http://127.0.0.1:9931"
# Ignore proxy settings: the server is local.
http = urllib.request.build_opener(urllib.request.ProxyHandler({}))

server = subprocess.Popen(
    [manifest["server_path"], "-m", manifest["model_path"], "--host", "127.0.0.1",
     "--port", "9931", "-c", "8192", "--jinja"],
    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try:
    for _ in range(600):
        if server.poll() is not None:
            sys.exit("FAIL: llama-server exited (is port 9931 free?)")
        try:
            http.open(base + "/health", timeout=2)
            break
        except OSError:
            time.sleep(1)
    else:
        sys.exit("FAIL: the model did not load in time")
    request = {
        "messages": [{"role": "user", "content": "Read the file notes.txt."}],
        "tools": [{"type": "function", "function": {
            "name": "read_file",
            "description": "Read a text file in the workspace",
            "parameters": {"type": "object", "required": ["path"],
                           "properties": {"path": {"type": "string"}}}}}],
        "chat_template_kwargs": {"enable_thinking": False},
        "max_tokens": 300,
    }
    reply = json.load(http.open(urllib.request.Request(
        base + "/v1/chat/completions", json.dumps(request).encode(),
        {"Content-Type": "application/json"}), timeout=900))
    calls = reply["choices"][0]["message"].get("tool_calls") or []
    ok = bool(calls) and calls[0]["function"]["name"] == "read_file" and \
        json.loads(calls[0]["function"]["arguments"]).get("path") == "notes.txt"
    print(("PASS " if ok else "FAIL ") + manifest["model_id"])
    if not ok:
        print(json.dumps(reply["choices"][0]["message"], indent=2))
    sys.exit(0 if ok else 1)
finally:
    server.terminate()
