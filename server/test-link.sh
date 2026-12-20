#!/bin/sh
# Asks the agent one short question through the same path as the charm.
export DOCKER_CONFIG=/tmp/voicecharm-docker; mkdir -p "$DOCKER_CONFIG"
cd "$(dirname "$0")"
{
docker ps --format '{{.Names}} {{.Status}}' | grep voicecharm
docker exec -i voicecharm-voice python - <<'PY'
import json, time, urllib.request, yaml
c = yaml.safe_load(open("/opt/xiaozhi-esp32-server/data/.config.yaml"))["LLM"]["OpenBotLLM"]
t = time.time()
r = urllib.request.Request(c["url"] + "/chat/completions", json.dumps({"stream": True, "messages": [
    {"role": "user", "content": "This is a connection test. Just say hello in one short sentence."}]}).encode(),
    {"Authorization": "Bearer " + c["api_key"], "Content-Type": "application/json"})
try:
    for line in urllib.request.urlopen(r, timeout=120):
        if line.startswith(b"data: {"):
            p = json.loads(line[6:])["choices"][0]["delta"].get("content")
            if p: print(f"{time.time()-t:.1f}s  {p}", flush=True)
except Exception as e:
    print("FAILED", type(e).__name__, e)
PY
echo "--- bridge log"; docker logs --tail 5 voicecharm-bridge 2>&1
echo "--- voice log"; docker logs --tail 15 voicecharm-voice 2>&1 | sed 's/\x1b\[[0-9;]*m//g' | cut -c1-220
echo "--- memory"; docker stats --no-stream --format '{{.Name}} {{.MemUsage}}' voicecharm-voice voicecharm-bridge
echo TEST END
} > /tmp/voicecharm-test.log 2>&1; rm -f "result-$1.log"; cp /tmp/voicecharm-test.log "result-$1.log.part" && mv "result-$1.log.part" "result-$1.log"
