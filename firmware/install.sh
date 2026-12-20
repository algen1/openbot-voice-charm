#!/bin/bash
# Waits for the board on USB, checks it, and installs the app (Wi-Fi settings stay).
# "install.sh all" also installs the assets, which hold the wake phrase model.
set -euo pipefail
cd "$(dirname "$0")"
P=${PORT:-/dev/cu.usbmodem101}; APP=prebuilt/charm-app.bin; ASSETS=prebuilt/charm-assets.bin; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
E() { "${ESPTOOL:-esptool}" --chip esp32s3 --port "$P" "$@"; }
for i in $(seq 1 3600); do [ -e "$P" ] && break; sleep 1; done
[ -e "$P" ] || { echo "board not found"; exit 1; }
sleep 1
E --after no-reset read-flash 0x8000 0x7000 "$T/head.bin" > /dev/null
python3 -I - "$T/head.bin" "$APP" "$ASSETS" <<'PY'
import os, struct, sys
d = open(sys.argv[1], "rb").read()
assert len(d) == 0x7000, "incomplete read"
parts = {d[i+12:i+28].rstrip(b"\0"): struct.unpack("<II", d[i+4:i+12]) for i in range(0, 0xC00, 32) if d[i:i+2] == b"\xaa\x50"}
assert parts.get(b"ota_0") == (0x20000, 0x3F0000), "unexpected layout"
assert parts.get(b"assets") == (0x800000, 0x800000), "unexpected layout"
assert os.path.getsize(sys.argv[3]) < 0x800000, "assets too big"
assert os.path.getsize(sys.argv[2]) < 0x3F0000, "app too big"
seq = [s for s in (struct.unpack("<I", d[o:o+4])[0] for o in (0x5000, 0x6000)) if s != 0xFFFFFFFF]
assert not seq or (max(seq) - 1) % 2 == 0, "second app slot is active"
print("checks passed")
PY
set -- "${1:-app}"; [ "$1" = all ] && EXTRA=(0x800000 "$ASSETS") || EXTRA=()
E --after hard-reset write-flash 0x20000 "$APP" ${EXTRA[@]+"${EXTRA[@]}"} 2>&1 | grep -E 'Wrote|verified|rror'
echo INSTALLED
