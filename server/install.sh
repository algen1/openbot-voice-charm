#!/bin/sh
# Run on the server. Safe to run again: keeps existing keys.
set -eu
cd "$(dirname "$0")"
if grep -q YOUR_SERVER_IP config.example.yaml; then echo "Put your server's address in config.example.yaml first."; exit 1; fi
export DOCKER_CONFIG=/tmp/voicecharm-docker; mkdir -p "$DOCKER_CONFIG"
V=ghcr.io/xinnan-tech/xiaozhi-esp32-server:server_latest
P=python:3.12-alpine
SHA=833ca2dcfdf8ec91bd4f31cfac36d6124e0c459074d5e909aec9cabe6204a3ea
ok() { echo "$SHA  model.pt" | sha256sum -c - >/dev/null 2>&1; }
echo "downloading images and speech model"
docker pull -q $V & a=$!
docker pull -q $P & b=$!
if ! ok; then curl -sSfL -o model.pt https://huggingface.co/FunAudioLLM/SenseVoiceSmall/resolve/main/model.pt & c=$!; else c=; fi
wait $a; wait $b; [ -z "$c" ] || wait $c
ok || { echo "FAILED: model checksum"; exit 1; }
echo "model checksum ok"
docker compose create --quiet-pull voice   # fills the volumes from the image
docker cp -q model.pt voicecharm-voice:/opt/xiaozhi-esp32-server/models/SenseVoiceSmall/model.pt
docker run --rm -v "$PWD":/src:ro -v voicecharm_app:/app -v voicecharm_data:/data $P sh -c '
  set -eu; umask 077
  cp /src/bridge.py /app/bridge.py
  [ -f /app/env ] || { echo "BRIDGE_KEY=$(python -c "import secrets;print(secrets.token_urlsafe(32))")"; echo "OPENBOT_MCP_KEY="; } > /app/env
  . /app/env
  sed "s/CHANGE_ME_BRIDGE_KEY/$BRIDGE_KEY/" /src/config.example.yaml > /data/.config.yaml
  chown -R 65534:65534 /app'
docker compose up -d
rm -f model.pt
echo "INSTALL DONE"
