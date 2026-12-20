"""Runs the bridge against a mock that enforces OpenBot v0.92.0's request rules."""
import json, os, re, threading, time, unittest, urllib.error, urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
KEY = "k" * 43
AGENTS = [{"id": f"id{i}", "name": n} for i, n in enumerate(["Executive Assistant \u00b7 Ace", "Book Keeper", "Personal Accountant", "CV\u2019er", "Mika", "A"])]
calls, tasks, mode = [], {}, {"delay": 0, "state": "completed", "error": None}

class Mock(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        ok = (self.headers["Host"] == f"127.0.0.1:{self.server.server_port}" and "Origin" not in self.headers
              and self.path == "/mcp" and re.fullmatch(r"Bearer [A-Za-z0-9_-]{43}", self.headers["Authorization"] or "")
              and "application/json" in self.headers["Accept"] and "text/event-stream" in self.headers["Accept"])
        if not ok:
            self.send_response(403); self.end_headers(); return
        name, a = body["params"]["name"], body["params"]["arguments"]
        calls.append((name, a)); err = None
        if name == "list_agents":
            out = {"agents": AGENTS}
        elif name in ("start_task", "send_task_message"):
            want = {"text", "requestId", "agentId" if name == "start_task" else "taskRef"}
            assert set(a) == want, a
            err = mode["error"]
            r = f"r{len(calls)}"; tasks[r] = time.time() + mode["delay"]
            out = {"taskRef": a.get("taskRef", r), "receipt": r, "state": "queued"}
        else:
            if name == "wait_for_task":
                assert isinstance(a["seconds"], int) and 1 <= a["seconds"] <= 25
                time.sleep(max(0, min(a["seconds"], tasks[a["receipt"]] - time.time())))
            done = time.time() >= tasks[a["receipt"]]
            out = {"state": mode["state"] if done else "running", "answer": "It is sunny." if done else None, "files": []}
        res = ({"isError": True, "content": [{"type": "text", "text": err}]} if err else
               {"content": [{"type": "text", "text": json.dumps(out)}], "structuredContent": out})
        d = json.dumps({"jsonrpc": "2.0", "id": 1, "result": res}).encode()
        self.send_response(200); self.send_header("Content-Length", str(len(d))); self.end_headers(); self.wfile.write(d)

mock = ThreadingHTTPServer(("127.0.0.1", 0), Mock)
threading.Thread(target=mock.serve_forever, daemon=True).start()
os.environ.update(OPENBOT_MCP_URL=f"http://127.0.0.1:{mock.server_port}/mcp", OPENBOT_MCP_KEY=KEY,
                  BRIDGE_KEY="b", OPENBOT_AGENT_ID="id0", FILLER_AFTER="1", GIVE_UP_AFTER="3")
import bridge
srv = ThreadingHTTPServer(("127.0.0.1", 0), bridge.Handler)
threading.Thread(target=srv.serve_forever, daemon=True).start()

def ask(text="Weather?", key="b", stream=True):
    r = urllib.request.Request(f"http://127.0.0.1:{srv.server_port}/v1/chat/completions",
        json.dumps({"stream": stream, "messages": [{"role": "system", "content": "s"}, {"role": "user", "content": text}]}).encode(),
        {"Authorization": "Bearer " + key})
    raw = urllib.request.urlopen(r, timeout=30).read().decode()
    if not stream: return json.loads(raw)["choices"][0]["message"]["content"]
    ev = [l[6:] for l in raw.splitlines() if l.startswith("data: ")]
    assert ev[-1] == "[DONE]"
    return "".join(json.loads(e)["choices"][0]["delta"].get("content", "") for e in ev[:-1])

class T(unittest.TestCase):
    def setUp(self):
        calls.clear(); mode.update(delay=0, state="completed", error=None); bridge.CHAT = bridge.Switchboard()
    def test_answer_then_follow_up_same_task(self):
        self.assertEqual(ask(), "It is sunny."); ask("And tomorrow?")
        self.assertEqual([c[0] for c in calls], ["list_agents", "start_task", "wait_for_task", "send_task_message", "wait_for_task"])
        self.assertNotEqual(calls[1][1]["requestId"], calls[3][1]["requestId"])
    def test_non_stream(self): self.assertEqual(ask(stream=False), "It is sunny.")
    def test_speaker_wrapper(self):
        ask('{"speaker":"me","content":"Good morning"}'); self.assertTrue(calls[1][1]["text"].endswith("\nGood morning"))
    def test_filler_when_slow(self):
        mode["delay"] = 2; self.assertEqual(ask(), "One moment. It is sunny.")
    def test_late_answer_is_given_next_time(self):
        mode["delay"] = 5; self.assertIn("taking a while", ask()); self.assertIn("still working", ask())
        time.sleep(2.5); mode["delay"] = 0; self.assertTrue(ask().startswith("About your last question: It is sunny."))
    def test_needs_person(self):
        mode["state"] = "waiting_for_person"; self.assertIn("approval", ask())
    def started(self): return [c[1]["agentId"] for c in calls if c[0] == "start_task"]
    def test_switch_by_voice(self):
        for said, name in (("Switch to Mika.", "Mika"), ("Please switch to the bookkeeper", "Book Keeper"), ("Talk to ace.", "Ace"),
                           ("switch to CVer", "CV\u2019er"), ("change to my personal accountant please", "Personal Accountant"), ("switch to A", "A"), ("I want to talk to Mika.", "Mika"), ("Hey Ace", "Ace"),
                           ("Call the book keeper", "Book Keeper"), ("I'd like to speak with Mika please", "Mika"), ("Okay, back to Ace.", "Ace")):
            self.assertEqual(ask(said), name + " here.")
        self.assertEqual(self.started(), [])
    def test_each_agent_keeps_its_own_task(self):
        ask("Hi"); ask("switch to Mika"); ask("Hi"); ask("switch to Ace"); ask("Hi again")
        self.assertEqual(self.started(), ["id0", "id4"]); self.assertEqual(calls[-2][0], "send_task_message")
        self.assertEqual(calls[-2][1]["taskRef"], "r2")
    def test_starts_with_the_main_agent(self):
        ask("switch to Mika"); bridge.CHAT = bridge.Switchboard(); ask("Hi"); self.assertEqual(self.started(), ["id0"])
    def test_unknown_agent(self):
        self.assertIn("could not find", ask("switch to Bob")); self.assertEqual(self.started(), [])
    def test_ordinary_requests_are_passed_on(self):
        for t in ("Can you talk to my landlord about the rent", "Call my mum", "Hi there", "Hello", "Hey, how are you doing", "Go to sleep early is good advice?", "Remind me to switch to winter tyres next week"):
            self.assertEqual(ask(t), "It is sunny.")
    def test_limit(self):
        mode["error"] = "rate_limited"; self.assertIn("limit", ask())
    def test_wrong_key(self):
        with self.assertRaises(urllib.error.HTTPError) as e: ask(key="no")
        self.assertEqual(e.exception.code, 401); self.assertEqual(calls, [])
if __name__ == "__main__": unittest.main()
