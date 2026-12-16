#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
if [ "$#" -ne 3 ]; then
    echo "usage: JDK8=/path/to/jdk8 $0 LINUXDEV_RUNTIME CLDC_CLASSES_ZIP MIDP_CLASSES_ZIP" >&2
    exit 2
fi
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../../../.." && pwd)"
runtime="$(realpath "$1")"
sdk="$(dirname "$runtime")"
class_path="$(realpath "$2"):$(realpath "$3")"
: "${JDK8:?set JDK8 to a JDK 8 install}"
preverify="${PREVERIFY:-$("$root/scripts/build-host-preverifier.sh")}"
tmp="$(mktemp -d)"
trap 'rm -rf -- "$tmp"' EXIT
mkdir -p "$tmp/classes" "$tmp/verified" "$tmp/cache" "$tmp/data"
"$JDK8/bin/javac" -source 1.3 -target 1.1 -encoding UTF-8     -bootclasspath "$class_path" -d "$tmp/classes" "$here/DepthTargetTest.java"
"$preverify" -classpath "$class_path" -d "$tmp/verified" "$tmp/classes"
cat > "$tmp/manifest" <<'MANIFEST'
Manifest-Version: 1.0
MIDlet-Name: Depth Target Test
MIDlet-Version: 1.0.0
MIDlet-Vendor: microMIDP
MicroEdition-Profile: KDDIP-3.0
MicroEdition-Configuration: CLDC-1.1
MIDlet-1: Depth Target Test,,DepthTargetTest
MANIFEST
"$JDK8/bin/jar" cfm "$tmp/test.jar" "$tmp/manifest" -C "$tmp/verified" .
cd "$tmp"
printf 'wait 1800\nstatus\nsnap lcd.ppm\nquit\n' |
    "$runtime" --display sim:240x320 --input cmd:- --audio none --on-exit quit       --lib "$sdk/lib" --appdb "$sdk/appdb" --data "$tmp/data" --cache "$tmp/cache"       "$tmp/test.jar" >"$tmp/runtime.log" 2>&1
grep 'm3d-depth-image' "$tmp/runtime.log"
images_ok=0
grep -qx 'm3d-depth-image failures: 0' "$tmp/runtime.log" && images_ok=1
python3 - <<'PY'
from pathlib import Path
with Path("lcd.ppm").open("rb") as f:
    assert f.readline().strip() == b"P6"
    extent = f.readline()
    while extent.startswith(b"#"):
        extent = f.readline()
    assert extent.strip() == b"240 320" and f.readline().strip() == b"255"
    pixels = f.read()
assert len(pixels) == 240 * 320 * 3
i = (110 * 240 + 100) * 3
red, green, blue = pixels[i:i+3]
assert red >= 240 and green < 16 and blue < 16, ("screen pass lost depth", (red, green, blue))
print("m3d-depth-screen PASS: open screen depth survived image draws")
PY
test "$images_ok" -eq 1
