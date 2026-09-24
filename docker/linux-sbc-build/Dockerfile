#
# Where the linux-sbc package is built: glibc 2.31.
#
# WHY AN OLD C LIBRARY AND NOT THE BUILD HOST'S
#
# The core is a shared object that a 32-bit RetroArch loads on the Pi, so it may only ask
# for symbol versions the Pi's C library has. The oldest Raspberry Pi OS the package
# supports, bullseye, has glibc 2.31; bookworm has 2.36. Cross-compiled on Ubuntu 24.04,
# the core asked for GLIBC_2.38 (fmod, __isoc23_sscanf) and loaded on neither -- and a
# smoke run on the build host could not show it, because the build host has 2.39. The
# sysroot the cross compiler links against is the one in this image, so the floor is this
# image's glibc, and scripts/package-release.sh checks the result against it.
#
# Ubuntu 20.04 rather than Debian 11: the same glibc 2.31, and its archive is still served,
# where bullseye's security pool already answered 404 (2026-09-24).
#
# scripts/package-release.sh linux-sbc builds this image and runs itself inside it.
#
# The armhf runtime comes in by multiarch, so that the CLDC generators the build runs, and
# the package's smoke run, find /lib/ld-linux-armhf.so.3 and their libraries where an armhf
# system keeps them: natively on an aarch64 host that can execute AArch32, through
# qemu-user (binfmt) on x86-64.
#
FROM ubuntu:20.04

ARG DEBIAN_FRONTEND=noninteractive

# On amd64 the image's archive has no armhf; that lives on ports.ubuntu.com. On arm64 the
# image already uses ports, which carries armhf too.
RUN set -e; \
    if [ "$(dpkg --print-architecture)" = amd64 ]; then \
        sed -i 's/^deb http/deb [arch=amd64] http/' /etc/apt/sources.list; \
        for suite in focal focal-updates focal-security; do \
            echo "deb [arch=armhf] http://ports.ubuntu.com/ubuntu-ports $suite main universe" \
                >> /etc/apt/sources.list; \
        done; \
    fi; \
    dpkg --add-architecture armhf; \
    apt-get update; \
    apt-get install -y --no-install-recommends \
        git make gcc g++ python3 unzip file binutils ca-certificates \
        gcc-arm-linux-gnueabihf g++-arm-linux-gnueabihf \
        libc6:armhf libstdc++6:armhf; \
    rm -rf /var/lib/apt/lists/*
