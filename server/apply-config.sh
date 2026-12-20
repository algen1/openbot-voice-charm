#!/bin/sh
# Puts config.example.yaml into use (with the stored bridge key) and restarts the voice server.
set -eu
cd "$(dirname "$0")"; export DOCKER_CONFIG=/tmp/voicecharm-docker; mkdir -p "$DOCKER_CONFIG"
rm -f config-applied.log
docker run --rm -v "$PWD":/src:ro -v voicecharm_app:/app:ro -v voicecharm_data:/data python:3.12-alpine sh -c '
  set -eu; umask 077; . /app/env
  sed "s/CHANGE_ME_BRIDGE_KEY/$BRIDGE_KEY/" /src/config.example.yaml > /data/.config.yaml'
docker restart voicecharm-voice
# language check: does this server version know the setting?
N=$(docker exec voicecharm-voice grep -c 'config.get("language")' core/providers/asr/fun_local.py || true)
V=$(docker exec voicecharm-voice grep -c min_silence_duration_ms core/providers/vad/silero.py || true)
echo "CONFIG APPLIED, language setting supported: $N, pause setting supported: $V" > config-applied.log
