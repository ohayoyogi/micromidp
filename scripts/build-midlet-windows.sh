#!/usr/bin/env bash
# Compile, preverify, and package the Windows smoke-test MIDlet.
set -euo pipefail

export PATH="${MICROMIDP_WINDOWS_PATH:?run this through build-phoneme-windows.ps1}"

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="$ROOT/build/windows/i386/sample"
WORK="$OUT/work"
CLDC_ZIP="$ROOT/build/windows/i386/cldc/javacall_i386_vc/dist/lib/cldc_classes.zip"
MIDP_ZIP="$ROOT/build/windows/i386/midp/classes.zip"
PREVERIFY="$ROOT/build/windows/i386/preverifier/preverify.exe"
SOURCE="$ROOT/examples/hello-midlet/src/HelloMIDlet.java"
JAR="$OUT/hello-midlet.jar"
JAD="$OUT/hello-midlet.jad"

for file in "$CLDC_ZIP" "$MIDP_ZIP" "$PREVERIFY" "$SOURCE"; do
    [ -f "$file" ] || { echo "missing input: $file" >&2; exit 1; }
done

# This is the only generated directory removed here. Keep the guard literal so a bad
# environment variable cannot broaden the deletion.
case "$WORK" in
    "$ROOT/build/windows/i386/sample/work") rm -rf -- "$WORK" ;;
    *) echo "refusing to clean unexpected work directory: $WORK" >&2; exit 1 ;;
esac
mkdir -p "$WORK/classes" "$WORK/preverified" "$WORK/manifest" "$OUT"

cldc_host=$(cygpath -m "$CLDC_ZIP")
midp_host=$(cygpath -m "$MIDP_ZIP")
classes_host=$(cygpath -m "$WORK/classes")
preverified_host=$(cygpath -m "$WORK/preverified")
classpath="$cldc_host;$midp_host"

javac.exe -Xlint:-options -encoding UTF-8 -source 1.3 -target 1.1 \
    -bootclasspath "$classpath" -d "$classes_host" "$(cygpath -m "$SOURCE")"

"$PREVERIFY" -classpath "$classpath" -d "$preverified_host" "$classes_host"

cat > "$WORK/manifest/MANIFEST.MF" <<'EOF'
Manifest-Version: 1.0
MIDlet-Name: Hello
MIDlet-Version: 1.0.0
MIDlet-Vendor: micromidp
MIDlet-Description: Win32 drawing and key-input smoke test
MicroEdition-Profile: MIDP-2.0
MicroEdition-Configuration: CLDC-1.1
MIDlet-1: Hello,,HelloMIDlet
EOF

jar.exe cfm "$(cygpath -m "$JAR")" \
    "$(cygpath -m "$WORK/manifest/MANIFEST.MF")" \
    -C "$preverified_host" .

jar_size=$(wc -c < "$JAR" | tr -d '[:space:]')
cat > "$JAD" <<EOF
MIDlet-Name: Hello
MIDlet-Version: 1.0.0
MIDlet-Vendor: micromidp
MIDlet-Description: Win32 drawing and key-input smoke test
MicroEdition-Profile: MIDP-2.0
MicroEdition-Configuration: CLDC-1.1
MIDlet-1: Hello,,HelloMIDlet
MIDlet-Jar-URL: hello-midlet.jar
MIDlet-Jar-Size: $jar_size
EOF

jar.exe tf "$(cygpath -m "$JAR")"
javap.exe -classpath "$preverified_host" -verbose 'HelloMIDlet$HelloCanvas' |
    grep -q 'StackMap'

printf 'sample JAR: %s (%s bytes, StackMap verified)\n' "$JAR" "$jar_size"
printf 'sample JAD: %s\n' "$JAD"
