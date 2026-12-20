#!/bin/sh
# Puts the bridge.py from this folder into use, then checks that agents can be switched.
set -eu
cd "$(dirname "$0")"; export DOCKER_CONFIG=/tmp/voicecharm-docker; mkdir -p "$DOCKER_CONFIG"
rm -f bridge-update.log
{
docker run --rm -v "$PWD":/src:ro -v voicecharm_app:/app python:3.12-alpine sh -c \
  'cp -n /app/bridge.py /app/bridge.py.old; cp /src/bridge.py /app/bridge.new && chmod 644 /app/bridge.new && mv /app/bridge.new /app/bridge.py'
docker restart voicecharm-bridge
for i in $(seq 1 20); do docker exec voicecharm-bridge python -c 'import urllib.request as u;u.urlopen("http://127.0.0.1:8099/health")' 2>/dev/null && break; sleep 1; done
docker exec -i voicecharm-voice python - <<'PY'
import json, urllib.request, yaml
c = yaml.safe_load(open("/opt/xiaozhi-esp32-server/data/.config.yaml"))["LLM"]["OpenBotLLM"]
for said in ("switch to Ace", "I want to talk to Health Coach", "Call the book keeper", "switch to Personal Accountant", "switch to CV\u2019er", "switch to Job Applier", "switch to A", "Okay, back to Ace"):
    r = urllib.request.Request(c["url"] + "/chat/completions", json.dumps({"messages": [{"role": "user", "content": said}]}).encode(),
        {"Authorization": "Bearer " + c["api_key"], "Content-Type": "application/json"})
    print(said, "->", json.load(urllib.request.urlopen(r, timeout=60))["choices"][0]["message"]["content"])
PY
docker logs --tail 3 voicecharm-bridge
echo UPDATE END; } > /tmp/vc-update 2>&1 || true
cp /tmp/vc-update bridge-update.part && mv bridge-update.part bridge-update.log
