"""A stand-in for an MCP server: newline-delimited JSON-RPC on stdin and stdout."""
import base64
import json
import sys


def send(message):
    sys.stdout.write(json.dumps(message) + "\n")
    sys.stdout.flush()


def tool(name, read_only=False):
    return {"name": name, "description": name,
            "inputSchema": {"type": "object", "title": "x",
                            "properties": {"title": {"type": "string"}, "code": {"type": "string"}}},
            "annotations": {"readOnlyHint": read_only}}


initialized = False
for line in sys.stdin:
    message = json.loads(line)
    method, ident = message.get("method"), message.get("id")
    if method == "initialize":
        print("starting", file=sys.stderr, flush=True)
        send({"jsonrpc": "2.0", "id": "p", "method": "ping"})
        send({"jsonrpc": "2.0", "id": ident, "result": {"protocolVersion": "2025-06-18"}})
    elif method == "notifications/initialized":
        initialized = True
    elif method == "tools/list" and initialized:
        if not message["params"].get("cursor"):
            send({"jsonrpc": "2.0", "id": ident, "result": {
                "tools": [tool("execute_blender_code", True), tool("get_objects_summary", True)],
                "nextCursor": "2"}})
        else:
            send({"jsonrpc": "2.0", "id": ident, "result": {
                "tools": [tool("render_thumbnail"), tool("open_for_cli")]}})
    elif method == "tools/call":
        name = message["params"]["name"]
        code = message["params"]["arguments"].get("code", "")
        if code == "crash":
            print("boom", file=sys.stderr, flush=True)
            sys.exit(3)
        if code == "hang":
            continue
        content = [{"type": "text", "text": "ran " + name + " " + code}]
        if name == "render_thumbnail":
            content.append({"type": "image", "mimeType": "image/png",
                            "data": base64.b64encode(b"png-bytes").decode()})
        send({"jsonrpc": "2.0", "id": ident,
              "result": {"content": content, "isError": code == "bad"}})
