#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
if [ "$#" -ne 3 ]; then
    echo "usage: JDK8=/path/to/jdk8 $0 LINUXDEV_RUNTIME CLDC_CLASSES_ZIP MIDP_CLASSES_ZIP" >&2
    exit 2
fi
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../../.." && pwd)"
runtime="$(realpath "$1")"
sdk="$(dirname "$runtime")"
class_path="$(realpath "$2"):$(realpath "$3")"
preverify="${PREVERIFY:-$("$root/scripts/build-host-preverifier.sh")}"
tmp="$(mktemp -d)"
trap 'rm -rf -- "$tmp"' EXIT
cd "$tmp"
mkdir classes verified cache data
javac=("$JDK8/bin/javac" -source 1.3 -target 1.1 -bootclasspath "$class_path" -d classes)
# Product VMs use the decimal ErrorMsgTag instead of the verbose message.
awk '
    /^#define ERROR_MESSAGES_DO\(template\)/ { active = 1 }
    active && /^ *template\(no_such_method,/ {
        printf "class ErrorTag { static final String MISSING = \"%3d\"; }\n", count
        exit
    }
    active && /^ *template\(/ { count++ }
' "$root/cldc/src/vm/share/utilities/GlobalDefinitions.hpp" > ErrorTag.java
"${javac[@]}" "$here/MissingMethodTest.java" ErrorTag.java
# Simulate an older runtime library without recompiling its caller.
echo 'interface Contract {} class Target implements Contract {}' > Target.java
"${javac[@]}" Target.java
"$preverify" -classpath "$class_path" -d verified classes
cat > manifest <<'MANIFEST'
Manifest-Version: 1.0
MIDlet-Name: Missing Method
MIDlet-Version: 1.0.0
MIDlet-Vendor: microMIDP
MicroEdition-Profile: MIDP-2.0
MicroEdition-Configuration: CLDC-1.1
MIDlet-1: Missing Method,,MissingMethodTest
MANIFEST
"$JDK8/bin/jar" cfm test.jar manifest -C verified .
printf 'wait 5000\nquit\n' |
    ${QEMU:+"$QEMU"} "$runtime" --display sim:240x320 --input cmd:- --audio none --on-exit quit \
        --lib "$sdk/lib" --appdb "$sdk/appdb" --data "$tmp/data" --cache "$tmp/cache" \
        "$tmp/test.jar" 2>&1 | tee runtime.log
grep -qx 'missing-method passed' runtime.log
