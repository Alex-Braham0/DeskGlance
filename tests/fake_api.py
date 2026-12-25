"""A stand-in for Claude's API, so the real Claude Code program can be driven with no account or cost.

Each user prompt is a small script, one step per line:
    tool NAME {json}      ask Claude Code to run a tool; put several on one line with " ++ "
    say TEXT              finish with TEXT
    wait SECONDS          pause before the next step
    fail STATUS TYPE      return an API error
Helpers (subagents) get their own prompt, so they can be scripted in the same way."""
import json, re, threading, time, uuid
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer


def text_of(content):
    if isinstance(content, str):
        return content
    return "\n".join(b.get("text", "") for b in content if b.get("type") == "text")


def next_step(messages):
    """The script is the last message holding a "SCRIPT:" line. Each assistant reply after it used one step."""
    start = max((i for i, m in enumerate(messages) if m["role"] == "user" and "SCRIPT:\n" in text_of(m["content"])), default=None)
    if start is None:
        return ["say ok"]
    body = text_of(messages[start]["content"]).rsplit("SCRIPT:\n", 1)[1]
    lines = [l.strip() for l in body.split("\n") if re.match(r"\s*(tool|say|wait|fail)\b", l)]
    steps, pending = [], []
    for l in lines:
        pending.append(l)
        if not l.startswith("wait"):
            steps.append(pending)
            pending = []
    done = sum(m["role"] == "assistant" for m in messages[start + 1:])
    return steps[done] if done < len(steps) else ["say done"]


class Api(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def send(self, code, body, kind="application/json"):
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        self.send(404, b"{}")

    do_HEAD = do_GET

    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers.get("Content-Length") or 0)) or b"{}")
        if "count_tokens" in self.path:
            return self.send(200, b'{"input_tokens":10}')
        if "/v1/messages" not in self.path:
            return self.send(404, b"{}")
        blocks, stop = [], "end_turn"
        for step in next_step(body.get("messages", [])):
            verb, _, rest = step.partition(" ")
            if verb == "wait":
                time.sleep(float(rest))
            elif verb == "fail":
                status, _, kind = rest.partition(" ")
                return self.send(int(status), json.dumps({"type": "error", "error": {"type": kind, "message": kind}}).encode())
            elif verb == "say":
                blocks = [{"type": "text", "text": rest}]
            else:
                stop = "tool_use"
                for call in step.split(" ++ "):
                    _, name, args = call.split(" ", 2)
                    blocks.append({"type": "tool_use", "id": "toolu_" + uuid.uuid4().hex[:20], "name": name, "input": json.loads(args)})
        base = {"id": "msg_" + uuid.uuid4().hex[:20], "type": "message", "role": "assistant", "model": body.get("model", "x"),
                "stop_reason": None, "stop_sequence": None, "usage": {"input_tokens": 10, "output_tokens": 5}}
        if not body.get("stream"):
            return self.send(200, json.dumps({**base, "content": blocks, "stop_reason": stop}).encode())
        events = [{"type": "message_start", "message": {**base, "content": []}}]
        for i, b in enumerate(blocks):
            tool = b["type"] == "tool_use"
            events += [{"type": "content_block_start", "index": i, "content_block": {**b, "input": {}} if tool else {"type": "text", "text": ""}},
                       {"type": "content_block_delta", "index": i, "delta": {"type": "input_json_delta", "partial_json": json.dumps(b["input"])} if tool
                        else {"type": "text_delta", "text": b["text"]}},
                       {"type": "content_block_stop", "index": i}]
        events += [{"type": "message_delta", "delta": {"stop_reason": stop, "stop_sequence": None}, "usage": {"output_tokens": 5}}, {"type": "message_stop"}]
        self.send(200, "".join(f"event: {e['type']}\ndata: {json.dumps(e)}\n\n" for e in events).encode(), "text/event-stream")

    def log_message(self, *_):
        pass


def start(port=0):
    server = ThreadingHTTPServer(("127.0.0.1", port), Api)
    server.daemon_threads = True
    server.handle_error = lambda *_: None  # Claude Code closing a connection early is normal
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server
