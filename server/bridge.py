"""OpenAI-style chat endpoint that passes each spoken message to an OpenBot agent.

Say "I want to talk to <name>", "call <name>" or "switch to <name>" to change agent. The charm sends the same words after a swipe.

Runs beside OpenBot (same network namespace), because OpenBot's MCP server only
accepts 127.0.0.1. Standard library only. Keys come from the environment.
"""
import difflib, hmac, json, os, re, threading, time, urllib.error, urllib.request, uuid
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

MCP_URL = os.environ.get("OPENBOT_MCP_URL", "http://127.0.0.1:28418/mcp")
MCP_KEY = os.environ["OPENBOT_MCP_KEY"]
AGENT = os.environ.get("OPENBOT_AGENT_ID", "")  # the main agent; empty: the first one
BRIDGE_KEY = os.environ["BRIDGE_KEY"]
PORT = int(os.environ.get("BRIDGE_PORT", "8099"))
FILLER_AFTER = float(os.environ.get("FILLER_AFTER", "5"))
GIVE_UP_AFTER = float(os.environ.get("GIVE_UP_AFTER", "90"))
NEW_TASK_AFTER = float(os.environ.get("NEW_TASK_AFTER", "900"))
STYLE = "(Spoken through a small voice device. Answer in one to three short plain sentences, no markdown.)\n"
BUSY = {"queued", "starting", "running"}


class OpenBotError(Exception):
    pass


def call(name, args):
    body = {"jsonrpc": "2.0", "id": 1, "method": "tools/call", "params": {"name": name, "arguments": args}}
    req = urllib.request.Request(MCP_URL, json.dumps(body).encode(), {
        "Authorization": "Bearer " + MCP_KEY, "Content-Type": "application/json",
        "Accept": "application/json, text/event-stream"})
    for attempt in (0, 1):  # safe to repeat: requestId makes starts idempotent
        try:
            with urllib.request.urlopen(req, timeout=40) as r:
                msg = json.load(r)
            break
        except urllib.error.HTTPError as e:
            raise OpenBotError(f"http_{e.code}")
        except OSError:
            if attempt:
                raise OpenBotError("unreachable")
            time.sleep(1)
    if "error" in msg:
        raise OpenBotError("rpc_error")
    res = msg["result"]
    if res.get("isError"):
        raise OpenBotError(res["content"][0]["text"] if res.get("content") else "tool_error")
    return res["structuredContent"]


SWITCH = re.compile(
    r"^(?:(?:please|ok|okay|hey|now|can you|could you|can i|could i|let me|i want to|i wanna|i would like to|id like to) )*"
    r"(switch(?: over| back)? to|change(?: back)? to|(?:go )?back to|talk (?:to|with)|speak (?:to|with)|connect me (?:to|with)|"
    r"put me through to|call|call up|bring up|get me|hey|hi|hello) (?:the |my )?(.+?)(?: agent)?(?: please| now)*$")


def plain(text):
    """Lower case letters and digits only, so speech and names compare well."""
    text = re.sub("[\u2019']", "", text.lower())
    return re.sub(r"[^\w]+", " ", text).strip()


def short_name(name):
    """'Executive Assistant \u00b7 Ace' is shown and spoken as 'Ace'."""
    return name.split("\u00b7")[-1].strip()


def find_agent(wanted, agents):
    names = {}
    for a in agents:
        names.setdefault(plain(short_name(a["name"])), a)
        names.setdefault(plain(a["name"]), a)
    hit = difflib.get_close_matches(wanted, names, n=1, cutoff=0.8)
    return names[hit[0]] if hit else None


class Conversation:
    """One agent's current task."""
    def __init__(self, agent):
        self.agent = agent
        self.lock, self.task, self.pending, self.last = threading.Lock(), None, None, 0.0

    def ask(self, text):
        """Yield the pieces to speak."""
        with self.lock:
            try:
                yield from self._ask(text)
            except OpenBotError as e:
                print("openbot error:", e, flush=True)
                self.task = None
                yield ("OpenBot's message limit is reached for now." if "limit" in str(e)
                       else "Sorry, I could not reach OpenBot.")

    def _ask(self, text):
        if self.pending:
            done = call("get_task_result", {"receipt": self.pending})
            if done["state"] in BUSY:
                yield "I'm still working on your last question. Ask me again in a moment."
                return
            self.pending = None
            yield "About your last question: " + self._final(done) + " "
        if time.time() - self.last > NEW_TASK_AFTER:
            self.task = None
        msg = {"text": STYLE + text, "requestId": str(uuid.uuid4())}
        if self.task:
            try:
                sent = call("send_task_message", {"taskRef": self.task, **msg})
            except OpenBotError as e:
                if "limit" in str(e) or str(e) == "unreachable":
                    raise
                self.task = None
        if not self.task:
            sent = call("start_task", {"agentId": self.agent, **msg})
        self.task, self.last = sent["taskRef"], time.time()
        begun, spoke = time.time(), False
        while True:
            waited = time.time() - begun
            left = (GIVE_UP_AFTER if spoke else FILLER_AFTER) - waited
            res = call("wait_for_task", {"receipt": sent["receipt"], "seconds": max(1, min(25, int(left)))})
            if res["state"] not in BUSY:
                self.last = time.time()
                yield self._final(res)
                return
            waited = time.time() - begun
            if not spoke and waited >= FILLER_AFTER:
                spoke = True
                yield "One moment. "
            if waited >= GIVE_UP_AFTER:
                self.pending = sent["receipt"]
                yield "This is taking a while. Ask me again later for the answer."
                return

    @staticmethod
    def _final(res):
        if res["state"] == "waiting_for_person":
            return "The agent needs your approval. Please open OpenBot."
        if res["state"] == "completed":
            return res.get("answer") or "Done."
        return "The agent could not finish that."


class Switchboard:
    """Keeps one conversation per agent and knows which one is on the line."""
    def __init__(self):
        self.lock, self.chats, self.current = threading.Lock(), {}, None

    def _agent(self):
        if not self.current:
            allowed = [a["id"] for a in call("list_agents", {})["agents"]]
            self.current = AGENT if AGENT in allowed else (allowed or [None])[0]
            if not self.current:
                raise OpenBotError("no_agents")
        return self.current

    def _switch(self, text):
        m = SWITCH.match(plain(text))
        if not m:
            return None
        agent = find_agent(m[2], call("list_agents", {})["agents"])
        if not agent:  # "talk to ..." may be an ordinary request, so pass it on
            return "I could not find that agent." if m[1].startswith(("switch", "change")) and len(m[2].split()) < 4 else None
        self.current = agent["id"]
        return short_name(agent["name"]) + " here."  # the charm reads this to update its screen

    def ask(self, text):
        try:
            with self.lock:
                answer = self._switch(text)
                chat = None if answer else self.chats.setdefault(self._agent(), Conversation(self.current))
        except OpenBotError as e:
            print("openbot error:", e, flush=True)
            answer = "Sorry, I could not reach OpenBot."
        if answer:
            yield answer
        else:
            yield from chat.ask(text)


CHAT = Switchboard()


def last_user_text(messages):
    for m in reversed(messages):
        if m.get("role") == "user":
            c = m.get("content") or ""
            if isinstance(c, list):
                c = " ".join(p.get("text", "") for p in c if isinstance(p, dict))
            try:  # the voice server may wrap speech as {"speaker": .., "content": ..}
                j = json.loads(c)
                if isinstance(j, dict) and isinstance(j.get("content"), str):
                    c = j["content"]
            except ValueError:
                pass
            return c.strip()[:4000]
    return ""


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *a):  # never log what was said
        pass

    def reply(self, code, obj):
        data = json.dumps(obj).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        self.reply(200 if self.path == "/health" else 404, {})

    def do_POST(self):
        if not hmac.compare_digest(self.headers.get("Authorization", "").encode(), ("Bearer " + BRIDGE_KEY).encode()):
            return self.reply(401, {"error": {"message": "unauthorized"}})
        if self.path != "/v1/chat/completions":
            return self.reply(404, {"error": {"message": "not found"}})
        try:
            size = int(self.headers.get("Content-Length", 0))
            if not 0 < size <= 1_000_000:
                return self.reply(413, {"error": {"message": "bad size"}})
            req = json.loads(self.rfile.read(size))
            text = last_user_text(req["messages"])
        except (ValueError, KeyError, TypeError, AttributeError):
            return self.reply(400, {"error": {"message": "bad request"}})
        if not text:
            return self.reply(400, {"error": {"message": "no user message"}})
        base = {"id": "chatcmpl-" + uuid.uuid4().hex, "created": int(time.time()), "model": "openbot"}
        if not req.get("stream"):
            answer = "".join(CHAT.ask(text))
            return self.reply(200, {**base, "object": "chat.completion", "choices": [
                {"index": 0, "finish_reason": "stop", "message": {"role": "assistant", "content": answer}}]})
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.end_headers()

        def send(delta, finish=None):
            chunk = {**base, "object": "chat.completion.chunk",
                     "choices": [{"index": 0, "delta": delta, "finish_reason": finish}]}
            self.wfile.write(b"data: " + json.dumps(chunk).encode() + b"\n\n")
            self.wfile.flush()
        try:
            for piece in CHAT.ask(text):
                send({"role": "assistant", "content": piece})
            send({}, "stop")
            self.wfile.write(b"data: [DONE]\n\n")
        except (BrokenPipeError, ConnectionResetError):
            pass


if __name__ == "__main__":
    ThreadingHTTPServer(("0.0.0.0", PORT), Handler).serve_forever()
