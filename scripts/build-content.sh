#!/usr/bin/env bash
#
# Compile and preverify the demo MIDlet against the phoneME build's own class library.
#
# CLDC HI only accepts preverified classes: an unpreverified jar installs without
# complaint and then fails at launch with an alert that gives no reason at all (the log
# call that would explain it sits behind the alert). The check at the end of this script
# is for exactly that failure mode -- catching it here is much cheaper than on the board.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
JDK8="${JDK8:?set JDK8 to a JDK 8 install}"

if [ -z "${CLDC_BUILD:-}" ] || [ -z "${MIDP_BUILD:-}" ]; then
    LINUX_CONFIG=$(make --no-print-directory -s -f "$HERE/scripts/lib/linux-config.mk" \
        ROOT="$HERE" print-linux-config)
    linux_value() {
        local wanted="$1" key value
        while IFS=$'\t' read -r key value; do
            [ "$key" != "$wanted" ] || { printf '%s\n' "$value"; return 0; }
        done <<< "$LINUX_CONFIG"
        return 1
    }
    LINUX_CLDC_BUILD=$(linux_value CLDC_BUILD_DIR)
    LINUX_MIDP_BUILD=$(linux_value MIDP_OUTPUT_DIR)
fi
if [ -z "${CLDC_BUILD:-}" ]; then
    if compgen -G "$LINUX_CLDC_BUILD/javacall_*/dist/lib/cldc_classes.zip" >/dev/null; then
        CLDC_BUILD="$LINUX_CLDC_BUILD"
    else
        CLDC_BUILD=/tmp/build-cldc-rp2350
    fi
fi
if [ -z "${MIDP_BUILD:-}" ]; then
    if [ -f "$LINUX_MIDP_BUILD/classes.zip" ]; then
        MIDP_BUILD="$LINUX_MIDP_BUILD"
    else
        MIDP_BUILD=/tmp/build-midp-rp2350
    fi
fi
#
# The CLDC class library, from whichever target was built last.
#
# Its directory is named after the target (javacall_rp2350, javacall_esp32s3), but the
# classes inside are the same Java either way -- preverification is about StackMap
# attributes and the class library's API, neither of which is architecture-specific. So
# any of them will do, and taking the first found means this script does not have to be
# told which target is in play.
#
CLDC_ZIP="${CLDC_ZIP:-$(ls -1 "$CLDC_BUILD"/javacall_*/dist/lib/cldc_classes.zip 2>/dev/null | head -1)}"
MIDP_ZIP="$MIDP_BUILD/classes.zip"
PREVERIFY="${PREVERIFY:-$("$HERE/scripts/build-host-preverifier.sh")}"

for f in "$CLDC_ZIP" "$MIDP_ZIP" "$PREVERIFY"; do
    if [ ! -f "$f" ]; then
        echo "missing $f -- run scripts/build-phoneme-<target>.sh first" >&2
        exit 1
    fi
done

OUT="$HERE/out"
mkdir -p "$OUT"

#
# The normal MIDP samples stay available on classic builds.
sample_lists=("$HERE/samples/BUILD")
if [ "${USE_KDDIP:-false}" = true ]; then
    # A caller flag is not evidence that a cached MIDP ZIP includes the profile.
    python3 - "$MIDP_ZIP" <<'KDDIP'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as classes:
    if "com/jblend/graphics/m3d/Graphics3D.class" not in classes.namelist():
        sys.exit("USE_KDDIP=true but classes.zip has no JBlend M3D. "
                 "Build into a separate LINUX_BUILD_ROOT with USE_KDDIP=true first.")
KDDIP
    sample_lists+=("$HERE/samples/BUILD.kddip")
fi

# Every maintained MIDlet in samples/BUILD, not one named here.
#
# The manifest it writes beside them is what the board reads to know what to install --
# see targets/*/main. A directory listing would do the same job on a filesystem with real
# directories, and SPIFFS does not have them; a file naming what is there works everywhere
# and is explicit about what was meant to ship.
#
MANIFEST="$OUT/apps.txt"
: > "$MANIFEST"

#
# Built, but not installed. See samples/EXCLUDE for why.
#
excluded() {
    # VKVM_CONTENT_INCLUDE overrides the file, so that a jar which is excluded for good
    # reasons -- samples/EXCLUDE has one that hangs the machine -- can still be put on a
    # board for one build without editing a tracked file and remembering to edit it back.
    case " ${VKVM_CONTENT_INCLUDE:-} " in
        *" $1 "*) return 1 ;;
    esac
    [ -f "$HERE/samples/EXCLUDE" ] || return 1
    grep -vE '^[[:space:]]*(#|$)' "$HERE/samples/EXCLUDE" |
        awk -v j="$1" '$1 == j { found = 1 } END { exit !found }'
}

check_preverified() {
    python3 - "$1" <<'CHECK'
import sys, os, zipfile
z = zipfile.ZipFile(sys.argv[1])
cls = [n for n in z.namelist() if n.endswith('.class')]
have = [n for n in cls if b'StackMap' in z.read(n)]
# At least one, not all: preverify only adds a StackMap where a method needs one, so a jar
# that is fine can still have classes with none. "none of them" is the real failure, and
# it is the one that installs cleanly and then dies with an alert that says nothing.
print("  %-16s %7d B  %2d classes, %d with StackMap" %
      (os.path.basename(sys.argv[1]), os.path.getsize(sys.argv[1]), len(cls), len(have)))
sys.exit(0 if have else 1)
CHECK
}

# Each application has a directory and a MIDLET entry naming its main class.
build_dir() {
    local dir="$1" class name jar work sources license source_dir source_rel source_real root_real profile
    class="$(head -1 "$dir/MIDLET" | tr -d ' \r\n')"
    #
    # NAME, if present, is what the application manager shows. Without it the directory
    # name is used, which reads badly for anything hyphenated: "planet-jump" in a list of
    # applications is a path, not a title.
    #
    if [ -f "$dir/NAME" ]; then
        name="$(head -1 "$dir/NAME" | tr -d ' \r\n')"
    else
        name="$(basename "$dir")"
    fi
    profile=MIDP-2.0
    if [ -f "$dir/PROFILE" ]; then
        profile="$(head -1 "$dir/PROFILE" | tr -d ' \r\n')"
        case "$profile" in
            MIDP-2.0) ;;
            KDDIP-3.0)
                [ "${USE_KDDIP:-false}" = true ] || {
                    echo "$dir needs USE_KDDIP=true and the matching MIDP build" >&2; exit 1;
                }
                ;;
            *) echo "unsupported profile $profile in $dir/PROFILE" >&2; exit 1 ;;
        esac
    fi
    jar="$(echo "$name" | tr 'A-Z' 'a-z').jar"
    work=$(mktemp -d)
    mkdir -p "$work/c" "$work/pv" "$work/m/META-INF"

    #
    # A src/ tree, or flat files beside the MIDLET.
    #
    # Anything with more than a handful of classes wants packages and therefore
    # directories. A sample may provide SOURCE_DIR when its source is maintained in an
    # upstream phoneME tree; the descriptor is checked below before it is used.
    #
    source_dir="$dir"
    if [ -f "$dir/SOURCE_DIR" ]; then
        source_rel="$(head -1 "$dir/SOURCE_DIR" | tr -d ' \r\n')"
        case "$source_rel" in
            /*|*\\*|../*|*/../*|*.. )
                echo "invalid SOURCE_DIR in $dir/SOURCE_DIR" >&2
                exit 1
                ;;
        esac
        source_dir="$HERE/$source_rel"
        [ -d "$source_dir" ] || { echo "missing SOURCE_DIR $source_rel" >&2; exit 1; }
        source_real="$(realpath -e "$source_dir")"
        root_real="$(realpath -e "$HERE")"
        case "$source_real" in
            "$root_real"/*) ;;
            *) echo "SOURCE_DIR escapes repository: $source_rel" >&2; exit 1 ;;
        esac
    fi
    if [ -d "$source_dir/src" ]; then
        sources=$(find "$source_dir/src" -name '*.java')
    else
        sources=$(find "$source_dir" -maxdepth 1 -name '*.java')
    fi
    # shellcheck disable=SC2086
    "$JDK8/bin/javac" -encoding UTF-8 -source 1.3 -target 1.1 \
        -bootclasspath "$CLDC_ZIP:$MIDP_ZIP" \
        -d "$work/c" $sources 2>&1 | grep -viE "bootstrap|warning" || true

    "$PREVERIFY" -classpath "$CLDC_ZIP:$MIDP_ZIP" -d "$work/pv" "$work/c"

    cat > "$work/m/META-INF/MANIFEST.MF" <<MF
Manifest-Version: 1.0
MIDlet-Name: $name
MIDlet-Version: 1.0.0
MIDlet-Vendor: micromidp
MicroEdition-Profile: $profile
MicroEdition-Configuration: CLDC-1.1
MIDlet-1: $name,,$class
MF
    #
    # Everything that is not source goes into the jar as a resource.
    #
    # A MIDlet that needs a .mid or a .png has nowhere else to put it: MIDP reads content
    # out of the suite's jar with getResourceAsStream, and there is no filesystem to read
    # instead. MIDLET and README are the directory's own bookkeeping and stay out.
    #
    #
    # Generate whatever this directory generates, first.
    #
    # A make-*.py beside the sources produces a resource -- demo.mid is the case that
    # exists -- and running it here means the RESULT IS NOT TRACKED. That matters twice
    # over: build output in the repository is a mistake this project has made twice
    # already (scripts/lib/check-artifacts.py has the history), and a committed .mid is a
    # binary whose origin nobody can see, which is a licensing question rather than a
    # tidiness one. Generated at build time, the generator IS the provenance.
    #
    for gen in "$dir"/make-*.py; do
        [ -f "$gen" ] || continue
        echo "    generating: $(basename "$gen")"
        python3 "$gen" || { echo "$(basename "$gen") failed" >&2; exit 1; }
    done

    for res in "$dir"/*; do
        case "$(basename "$res")" in
            # Sources, the directory's bookkeeping, and anything that GENERATES a
            # resource rather than being one. The generator for a bundled .mid was
            # shipped inside the jar once; harmless, but it is not content.
            *.java|*.py|*.sh|Makefile|MIDLET|NAME|PROFILE|SOURCE_DIR|README|README.md|LICENSE) continue ;;
            src|tests|dist) continue ;;
        esac
        [ -f "$res" ] || continue
        cp "$res" "$work/pv/"
        echo "    resource: $(basename "$res") ($(wc -c < "$res") bytes)"
    done

    license="$dir/LICENSE"
    if [ -f "$license" ]; then
        mkdir -p "$work/pv/META-INF"
        cp "$license" "$work/pv/META-INF/LICENSE"
    fi
    ( cd "$work/pv" && "$JDK8/bin/jar" cfm "$OUT/$jar" "$work/m/META-INF/MANIFEST.MF" . )
    rm -rf "$work"

    if excluded "$jar"; then
        echo "    (built, not installed -- see samples/EXCLUDE)"
    else
        echo "$jar" >> "$MANIFEST"
    fi
    check_preverified "$OUT/$jar"
}

for list in "${sample_lists[@]}"; do
    while IFS= read -r app; do
        [ -n "$app" ] || continue
        case "$app" in \#*) continue ;; esac
        dir="$HERE/samples/$app"
        [ -f "$dir/MIDLET" ] || { echo "missing samples/$app/MIDLET" >&2; exit 1; }
        build_dir "$dir"
    done < "$list"
done

#
# Jars that were not built here. See samples/prebuilt/README.
#
# Checked exactly like the others: an unpreverified jar installs and then fails at launch
# with an alert that does not say why, so the cheap place to notice is here.
#
for jar in "$HERE"/samples/prebuilt/*.jar; do
    [ -f "$jar" ] || continue
    cp "$jar" "$OUT/$(basename "$jar")"
    echo "$(basename "$jar")" >> "$MANIFEST"
    check_preverified "$OUT/$(basename "$jar")"
done

#
# Containers too: a .kjx is unpacked by tools/kjx.py, which validates it and merges the JAD's
# attributes into the JAR's manifest. Only the JAR is kept, under the JAD's name.
#
for kjx in "$HERE"/samples/prebuilt/*.kjx; do
    [ -f "$kjx" ] || continue
    unpacked=$(mktemp -d)
    python3 "$HERE/tools/kjx.py" extract "$kjx" "$unpacked" >/dev/null || {
        echo "cannot use $(basename "$kjx")" >&2
        exit 1
    }
    for jar in "$unpacked"/*.jar; do
        name="$(basename "$jar")"
        if [ -e "$OUT/$name" ]; then
            echo "$name from $(basename "$kjx") collides with a jar already in out/" >&2
            exit 1
        fi
        cp "$jar" "$OUT/$name"
        echo "$name" >> "$MANIFEST"
        check_preverified "$OUT/$name"
    done
    rm -rf "$unpacked"
done

echo
echo "manifest:"
sed 's/^/  /' "$MANIFEST"
