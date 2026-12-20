#!/bin/sh
# Copies recent logs to the shared drive: sh logs.sh NAME
cd "$(dirname "$0")"; export DOCKER_CONFIG=/tmp/voicecharm-docker
{ docker ps --format '{{.Names}} {{.Status}}' | grep voicecharm
docker logs --since 20m voicecharm-voice 2>&1 | sed 's/\x1b\[[0-9;]*m//g' | grep -v Headers | cut -c1-260 | tail -60
echo "--- bridge"; docker logs --tail 10 voicecharm-bridge 2>&1; echo END; } > /tmp/vc-logs 2>&1
cp /tmp/vc-logs "logs-$1.part" && mv "logs-$1.part" "logs-$1.log"
