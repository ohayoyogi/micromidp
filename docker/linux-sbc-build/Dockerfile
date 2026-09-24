#
# Where the linux-sbc package is built: Debian 12 (bookworm), glibc 2.36.
#
# WHY AN OLD C LIBRARY AND NOT THE BUILD HOST'S
#
# The core is a shared object that a 32-bit RetroArch loads on the Pi, so it may only ask
# for symbol versions the Pi's C library has. The package supports Raspberry Pi OS trixie
# (glibc 2.41, the current release) and bookworm (2.36, what Raspberry Pi Imager offers as
# Legacy). Cross-compiled on Ubuntu 24.04, the core asked for GLIBC_2.38 (fmod,
# __isoc23_sscanf) and would not load on bookworm -- and a smoke run on the build host could
# not show it, because the build host has 2.39. The sysroot the cross compiler links against
# is the one in this image, so the floor is this image's glibc, and
# scripts/package-release.sh checks the result against it.
#
# scripts/package-release.sh linux-sbc builds this image and runs itself inside it.
#
# The armhf runtime comes in by multiarch, so that the CLDC generators the build runs, and
# the package's smoke run, find /lib/ld-linux-armhf.so.3 and their libraries where an armhf
# system keeps them: natively on an aarch64 host that can execute AArch32, through
# qemu-user (binfmt) on x86-64.
#
FROM debian:bookworm

ARG DEBIAN_FRONTEND=noninteractive

RUN dpkg --add-architecture armhf \
 && apt-get update \
 && apt-get install -y --no-install-recommends \
        git make gcc g++ python3 unzip file binutils ca-certificates \
        gcc-arm-linux-gnueabihf g++-arm-linux-gnueabihf \
        libc6:armhf libstdc++6:armhf \
 && rm -rf /var/lib/apt/lists/*
