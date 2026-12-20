#!/bin/sh
# Locks the bridge to one agent by name: sh pick-agent.sh Ace
set -eu
cd "$(dirname "$0")"
export DOCKER_CONFIG=/tmp/voicecharm-docker; mkdir -p "$DOCKER_CONFIG"
ID=$(docker exec -i -e WANT="$1" voicecharm-bridge sh -c 'set -a; . /app/env; cd /app; exec python -B -c "
import os, re, sys
sys.argv = [\"x\"]
import bridge
hits = [a for a in bridge.call(\"list_agents\", {})[\"agents\"] if re.search(r\"\b\" + re.escape(os.environ[\"WANT\"]) + r\"\b\", a[\"name\"])]
sys.exit(\"need exactly one match, found \" + str([a[\"name\"] for a in hits])) if len(hits) != 1 else print(hits[0][\"id\"])
"')
printf '%s' "$ID" | grep -qE '^[A-Za-z0-9_-]+$'
docker run --rm -v voicecharm_app:/app python:3.12-alpine sh -c "
  umask 077; sed -i '/^OPENBOT_AGENT_ID=/d' /app/env; echo OPENBOT_AGENT_ID=$ID >> /app/env; chown 65534:65534 /app/env"
docker compose up -d --force-recreate bridge 2>&1 | tail -1
for i in $(seq 1 20); do docker exec voicecharm-bridge python -c 'import urllib.request as u;u.urlopen("http://127.0.0.1:8099/health")' 2>/dev/null && break; sleep 1; done
echo "AGENT LOCKED to $1"
