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

# Re-run the calling script with address-space randomisation off, so that the build is
# reproducible.
#
# WHY. phoneME's romizer emits a handful of bytes that are derived from a host pointer, so
# two builds of one tree differ. Measured on the Linux armhf stack: of the 247,293 lines of
# generated build/<target>/midp/ROMImage.cpp, exactly FIVE differ between runs, all of them
# BBBB words in _rom_data_block_src. That region is what stream_static_fields() writes after
# static fields -- the instance oopmap, static oopmap and vtable bitmap, copied out of the
# object a word at a time up to object_size(), which can reach past the end of the map data
# into bytes nothing set. The five sites keep the SAME relative values every run (+0, +8,
# +9, +9, +9) while the base moves (191, 128, 98 on three runs), which is what a single
# ASLR'd allocation looks like rather than random rubbish.
#
# With randomisation off, two from-scratch builds produce an identical ROMImage.cpp, an
# identical libjvm.a and an identical runMidlet.
#
# THIS IS A WORKAROUND, NOT THE FIX. The fix is for the romizer not to copy those bytes at
# all; until then the image carries host address residue, and on a host without setarch the
# build is still not reproducible. The bytes appear to be padding past the end of the map,
# which is why every target has worked all along -- but "appears to be" is why this only
# pins the environment and does not touch the romizer.
#
# Not exported to sub-makes on purpose: the personality is inherited by every child process
# already, which is what makes this work for generators buried inside make.
vkvm_reexec_deterministic() {
    if [ "${VKVM_NO_ASLR:-}" = 1 ]; then
        return 0
    fi
    local self
    self="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
    shift
    if command -v setarch >/dev/null 2>&1 && setarch -R true >/dev/null 2>&1; then
        VKVM_NO_ASLR=1 exec setarch -R "$self" "$@"
    fi
    echo "warning: setarch -R is unavailable, so this build will not be reproducible." >&2
    echo "         See vkvm_reexec_deterministic in scripts/lib/build-guard.sh." >&2
    VKVM_NO_ASLR=1
    export VKVM_NO_ASLR
}

# The docker half of vkvm_reexec_deterministic.
#
# A container does not inherit the host's personality: `docker run` is served by the daemon,
# so the setarch above stops at the container boundary and the romizer inside is randomised
# again. Measured, not assumed -- with only the host-side re-exec in place, two from-scratch
# Vita builds still produced different libjvm.a.
#
# Two pieces are needed and they are used together:
#   VKVM_DOCKER_ASLR_FLAGS   goes on the `docker run` command line
#   VKVM_DOCKER_ASLR_PREFIX  goes in front of the command inside the container
#
# The flag is required because docker's default seccomp profile denies the personality
# syscall, so setarch fails with "Operation not permitted" even though the binary is there.
# Relaxing seccomp for a local toolchain container is the cost of a reproducible image; if
# that is not acceptable somewhere, dropping both leaves the build correct and unreproducible
# rather than broken.
vkvm_docker_deterministic_init() {
    VKVM_DOCKER_ASLR_FLAGS=()
    VKVM_DOCKER_ASLR_PREFIX=""
    local image="$1"
    if docker run --rm --security-opt seccomp=unconfined "$image" \
            sh -c 'setarch -R true' >/dev/null 2>&1; then
        VKVM_DOCKER_ASLR_FLAGS=(--security-opt seccomp=unconfined)
        VKVM_DOCKER_ASLR_PREFIX="setarch -R "
        return 0
    fi
    echo "warning: setarch -R does not work in $image, so this build will not be" >&2
    echo "         reproducible. See vkvm_docker_deterministic_init in build-guard.sh." >&2
}
