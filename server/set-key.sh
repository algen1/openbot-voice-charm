#!/bin/sh
# Asks for the OpenBot MCP key without showing it, and stores it in the private volume.
set -eu
cd "$(dirname "$0")"
export DOCKER_CONFIG=/tmp/voicecharm-docker; mkdir -p "$DOCKER_CONFIG"
printf 'Paste the OpenBot key, then press Return (nothing is shown): '
stty -echo; trap 'stty echo' EXIT; read -r K; stty echo; echo
printf '%s' "$K" | grep -qE '^[A-Za-z0-9_-]{43}$' || { echo "That does not look like an OpenBot key. Nothing was changed."; exit 1; }
printf '%s' "$K" | docker run --rm -i -v voicecharm_app:/app python:3.12-alpine sh -c '
  umask 077; K=$(cat); sed -i "s/^OPENBOT_MCP_KEY=.*/OPENBOT_MCP_KEY=$K/" /app/env; chown 65534:65534 /app/env'
docker compose up -d --force-recreate bridge
echo "KEY SAVED"
