#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The default SMAF test requires USE_KDDIP=true and VKVM_SYNTH=mss.
# Pass --burst for the MMAPI tone test on either synth.
set -euo pipefail
test_class=VolumeTest
if [ "${1:-}" = --burst ]; then
    test_class=BurstTest
    shift
fi
if [ "$#" -ne 3 ]; then
    echo "usage: JDK8=/path/to/jdk8 $0 [--burst] LINUXDEV_RUNTIME CLDC_CLASSES_ZIP MIDP_CLASSES_ZIP" >&2
    exit 2
fi
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../../../.." && pwd)"
runtime="$(realpath "$1")"
sdk="$(dirname "$runtime")"
class_path="$(realpath "$2"):$(realpath "$3")"
preverify="${PREVERIFY:-$("$root/scripts/build-host-preverifier.sh")}"
tmp="$(mktemp -d)"
trap 'rm -rf -- "$tmp"' EXIT
cd "$tmp"
mkdir classes verified cache data
python3 - > Tone.java <<'PY'
from binascii import crc_hqx
from struct import pack

def chunk(name, data):
    return name + pack(">I", len(data)) + data

# SMAF Mobile Standard, one 100 ms note and end of sequence at 120 ms.
sequence = bytes.fromhex("00 90 3c 64 64 78 ff 2f 00")
track = bytes([2]) + bytes(19) + chunk(b"Mtsq", sequence)
body = chunk(b"CNTI", bytes.fromhex("00 34 00 00 00")) + chunk(b"MTR\x05", track)
tone = chunk(b"MMMD", body + bytes(2))[:-2]
tone += pack(">H", crc_hqx(tone, 65535) ^ 65535)
print("class Tone { static final byte[] DATA = {",
      ",".join(str(b if b < 128 else b - 256) for b in tone), "}; }")
PY
"$JDK8/bin/javac" -source 1.3 -target 1.1 -bootclasspath "$class_path" \
    -d classes Tone.java "$here/$test_class.java"
"$preverify" -classpath "$class_path" -d verified classes
cat > manifest <<MANIFEST
Manifest-Version: 1.0
MIDlet-Name: Media Volume
MIDlet-Version: 1.0.0
MIDlet-Vendor: microMIDP
MicroEdition-Profile: KDDIP-3.0
MicroEdition-Configuration: CLDC-1.1
MIDlet-1: Media Volume,,$test_class
MANIFEST
"$JDK8/bin/jar" cfm test.jar manifest -C verified .
printf 'wait 15000\nquit\n' |
    "$runtime" --display sim:240x320 --input cmd:- --audio "wav:$tmp/test.wav" --on-exit quit \
        --lib "$sdk/lib" --appdb "$sdk/appdb" --data "$tmp/data" --cache "$tmp/cache" \
        "$tmp/test.jar" 2>&1 | tee runtime.log
grep -qx 'media-volume passed' runtime.log
python3 - "$test_class" <<'PY'
import sys
from array import array
import wave

with wave.open("test.wav") as wav:
    assert wav.getsampwidth() == 2
    rate = wav.getframerate() * wav.getnchannels()
    samples = array("h", wav.readframes(wav.getnframes()))

# Align to the first audible sample to ignore startup time. Leave 200 ms
# either side of volume transitions for scheduling and audio buffering.
start = next(i for i, value in enumerate(samples) if value)
def peak(step):
    offset = start + step * 6 * rate // 5
    return max(map(abs, samples[offset + rate // 5:offset + rate]))

if sys.argv[1] == "BurstTest":
    full, final = peak(0), peak(1)
    print("Burst WAV peaks", full, final)
    assert 0.27 * full < final < 0.33 * full
    sys.exit(0)

levels = [peak(i) for i in range(-1, 4)]
print("WAV peaks", levels)
silent, full, muted, reduced, replay = levels
assert silent == muted == 0 and full > 0
assert all(0.3 * full < level < 0.5 * full for level in (reduced, replay))
PY
