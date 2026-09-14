# Guards against the two ways this project's builds have lied about what they produced.
#
# Sourced, not run:  . "$ROOT/scripts/lib/build-guard.sh"
#
# WHY THIS EXISTS
#
# Both failures below cost several hardware round trips in a single day, and both presented
# as a fault in the thing being built rather than in the build:
#
#   * A bisection over compiler flags produced three different answers because make does not
#     rebuild when flags change. The library under test had objects compiled both ways, so
#     every measurement was noise -- and noise that looks like data, because each run
#     completes and reports something.
#
#   * MIDP does not inherit CLDC's flags, so its objects came out ARMv4T while the VM's were
#     ARMv8-M. The linker's complaint was "conflicting CPU architectures 17/2", which names
#     two numbers and no file.
#
#   * A build directory outlived a rename of the tree. phoneME writes ABSOLUTE paths into
#     the makefiles it generates -- root.make:332 echoes $(JVMWorkSpace) and $(THISDIR)
#     into $(OUTDIR)/tools/Makefile -- and that rule has NO PREREQUISITES, so once the file
#     exists make treats it as current forever and never notices the paths inside are dead.
#     The build then fails with "No such file or directory" naming the path the tree used
#     to have, which reads as a broken checkout rather than a moved one.
#
# Neither is detectable by reading the output of a successful build, which is why they are
# checked rather than watched for.

# Wipe an output directory when the flags that produced it have changed.
#
#   vkvm_flag_guard <output-dir> <signature...>
#
# The signature is anything that should invalidate the objects: compiler flags, the
# toolchain prefix, the configuration name. Cheap to over-specify and expensive to
# under-specify -- a spurious rebuild costs minutes, a stale object costs a day.
#
# THE TREE'S OWN PATH IS ADDED HERE RATHER THAN BY EACH CALLER. There are thirteen call
# sites across four scripts, and a rule that has to be repeated thirteen times is one that
# will be missed on the fourteenth -- which is the shape of most of the bugs this file
# exists to catch. Putting it inside means a new target inherits the protection by calling
# the function at all.
vkvm_flag_guard() {
    local dir="$1"
    shift
    #
    # Resolved from this file rather than from $ROOT, because a caller that has its own
    # idea of the root is exactly the caller whose idea might be stale.
    #
    local tree
    tree=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
    local sig="tree=$tree $*"
    local stamp="$dir/.vkvm-flags"

    if [ ! -d "$dir" ]; then
        mkdir -p "$dir"
        printf '%s\n' "$sig" > "$stamp"
        return 0
    fi
    if [ -f "$stamp" ] && [ "$(cat "$stamp")" = "$sig" ]; then
        return 0
    fi

    echo "build-guard: the flags for $(basename "$dir") changed; rebuilding from scratch"
    if [ -f "$stamp" ]; then
        echo "  was: $(cat "$stamp")"
        # Name the real cause when it is the path, because "flags changed" is misleading
        # then -- nothing about the compilation changed, the tree moved.
        case "$(cat "$stamp")" in
            "tree=$tree "*) ;;
            tree=*) echo "  (the tree moved; phoneME bakes absolute paths into its makefiles)" ;;
        esac
    else
        echo "  was: (unrecorded -- built before this guard existed)"
    fi
    echo "  now: $sig"
    rm -rf "$dir"
    mkdir -p "$dir"
    printf '%s\n' "$sig" > "$stamp"
}

# Assert that every object in an archive was built for the same architecture.
#
#   vkvm_check_arch <toolchain-prefix> <archive>...
#
# Reports and fails rather than warning: a mixed archive links only by accident, and when
# it does not link the error names libc functions in files that have nothing wrong with
# them.
vkvm_check_arch() {
    local prefix="$1"
    shift
    local archive arches n

    for archive in "$@"; do
        [ -f "$archive" ] || continue
        arches=$("${prefix}readelf" -A "$archive" 2>/dev/null \
                 | grep "Tag_CPU_arch:" | sort -u | sed 's/^ *//')
        n=$(printf '%s\n' "$arches" | grep -c . || true)
        if [ "$n" -gt 1 ]; then
            echo "build-guard: $archive contains more than one architecture:" >&2
            printf '  %s\n' $arches >&2
            echo "  Something in this build is not receiving the target's flags." >&2
            return 1
        fi
    done
    return 0
}

# Unlike ARM attributes, ELF headers also identify i386 and accidental ELF64
# objects. Check every archive member, and fail on missing/empty inputs too.
vkvm_check_elf32() {
    local prefix="$1" cpu="$2"
    shift 2
    local expected file headers classes machines
    case "$cpu" in
        i386) expected='Intel 80386' ;;
        arm)  expected='ARM' ;;
        *) echo "unknown ELF CPU: $cpu" >&2; return 1 ;;
    esac
    for file in "$@"; do
        headers=$(LC_ALL=C "${prefix}readelf" -h "$file") || return 1
        classes=$(printf '%s\n' "$headers" | awk '/Class:/ {print $2}' | sort -u)
        machines=$(printf '%s\n' "$headers" | sed -n 's/^[[:space:]]*Machine:[[:space:]]*//p' | sort -u)
        if [ "$classes" != ELF32 ] || [ "$machines" != "$expected" ]; then
            echo "build-guard: $file must contain only ELF32 / $expected" >&2
            printf '  found class: %s; machine: %s\n' "$classes" "$machines" >&2
            return 1
        fi
    done
}
