#!/bin/sh
# Writes the agents' names (no ids, no keys) next to this script.
cd "$(dirname "$0")"; export DOCKER_CONFIG=/tmp/voicecharm-docker
docker exec -i voicecharm-bridge sh -c 'set -a; . /app/env; cd /app; exec python -B -c "
import sys, json
sys.argv=[\"x\"]
import bridge
a=bridge.call(\"list_agents\", {})[\"agents\"]
print(json.dumps({\"fields\": sorted(a[0]), \"names\": [x[\"name\"] for x in a]}))
"' > /tmp/vc-agents 2>&1
cp /tmp/vc-agents agents.part && mv agents.part agents.json
