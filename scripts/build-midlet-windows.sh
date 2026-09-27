#!/usr/bin/env bash
# Compile, preverify, and package the Windows smoke-test and diagnostic MIDlets.
set -euo pipefail

export PATH="${MICROMIDP_WINDOWS_PATH:?run this through build-phoneme-windows.ps1}"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="$ROOT/build/windows/i386/sample"
WORK="$OUT/work"
CLDC_ZIP="$ROOT/build/windows/i386/cldc/javacall_i386_vc/dist/lib/cldc_classes.zip"
MIDP_ZIP="$ROOT/build/windows/i386/midp/classes.zip"
PREVERIFY="$ROOT/build/windows/i386/preverifier/preverify.exe"
UV="${MICROMIDP_UV:-uv}"
command -v "$UV" >/dev/null || {
    echo 'uv is required: put uv on PATH or pass -UvExe to build-phoneme-windows.ps1.' >&2
    exit 1
}

for file in "$CLDC_ZIP" "$MIDP_ZIP" "$PREVERIFY"; do
    [ -f "$file" ] || { echo "missing input: $file" >&2; exit 1; }
done
case "$WORK" in
    "$ROOT/build/windows/i386/sample/work") rm -rf -- "$WORK" ;;
    *) echo "refusing to clean unexpected work directory: $WORK" >&2; exit 1 ;;
esac
mkdir -p "$WORK" "$OUT"

cldc_host=$(cygpath -m "$CLDC_ZIP")
midp_host=$(cygpath -m "$MIDP_ZIP")
classpath="$cldc_host;$midp_host"

build_sample() {
    local name="$1" class="$2" source="$3" description="$4"
    local title="$name"
    [ "$name" != hello-midlet ] || title=Hello
    local dir="$WORK/$name" classes="$WORK/$name/classes" pv="$WORK/$name/preverified"
    local manifest="$WORK/$name/MANIFEST.MF" jar="$OUT/$name.jar" jad="$OUT/$name.jad"
    mkdir -p "$classes" "$pv"
    javac.exe -Xlint:-options -encoding UTF-8 -source 1.3 -target 1.1 \
        -bootclasspath "$classpath" -d "$(cygpath -m "$classes")" "$(cygpath -m "$source")"
    "$PREVERIFY" -classpath "$classpath" -d "$(cygpath -m "$pv")" "$(cygpath -m "$classes")"
    if [ "$name" = audiotest ]; then
        ( cd "$ROOT/samples/audiotest" && "$UV" run --no-project --managed-python --python 3 python make-demo-mid.py )
        cp "$ROOT/samples/audiotest/demo.mid" "$pv/demo.mid"
    fi
    cat > "$manifest" <<EOF
Manifest-Version: 1.0
MIDlet-Name: $title
MIDlet-Version: 1.0.0
MIDlet-Vendor: micromidp
MIDlet-Description: $description
MicroEdition-Profile: MIDP-2.0
MicroEdition-Configuration: CLDC-1.1
MIDlet-1: $title,,$class
EOF
    ( cd "$pv" && jar.exe cfm "$(cygpath -m "$jar")" "$(cygpath -m "$manifest")" . )
    local jar_size
    jar_size=$(wc -c < "$jar" | tr -d '[:space:]')
    cat > "$jad" <<EOF
MIDlet-Name: $title
MIDlet-Version: 1.0.0
MIDlet-Vendor: micromidp
MIDlet-Description: $description
MicroEdition-Profile: MIDP-2.0
MicroEdition-Configuration: CLDC-1.1
MIDlet-1: $title,,$class
MIDlet-Jar-URL: $name.jar
MIDlet-Jar-Size: $jar_size
EOF
    # Inspect every class: StackMap is not required on methods without branches.
    local found=false file class_name dump
    for file in "$pv"/*.class; do
        class_name=$(basename "$file" .class)
        dump=$(javap.exe -classpath "$(cygpath -m "$pv")" -verbose "$class_name")
        if grep -q StackMap <<< "$dump"; then found=true; fi
    done
    "$found" || { echo "no StackMap in $jar" >&2; exit 1; }
    printf 'sample JAR: %s (%s bytes, preverified)\n' "$jar" "$jar_size"
    printf 'sample JAD: %s\n' "$jad"
}

build_sample hello-midlet HelloMIDlet "$ROOT/samples/hello-midlet/src/HelloMIDlet.java" \
    'Win32 drawing and key-input smoke test'
build_sample text TextMIDlet "$ROOT/samples/text/src/TextMIDlet.java" \
    'Key press, release, repeat, Command, and numeric text diagnostic'
build_sample size SizeMIDlet "$ROOT/samples/size/src/SizeMIDlet.java" \
    'Display and Canvas geometry, color, and rotation diagnostic'
build_sample rms RMSMIDlet "$ROOT/samples/rms/src/RMSMIDlet.java" \
    'RecordStore persistence diagnostic'
build_sample audiotest AudioTest "$ROOT/samples/audiotest/AudioTest.java" \
    'MMAPI API and event diagnostic; audible output requires hardware'
