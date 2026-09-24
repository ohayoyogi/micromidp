# A Raspberry Pi OS userland, for the first-generation Pi and the Pi Zero (#62).
#
# WHY AN IMAGE RATHER THAN FLAGS
#
# "armhf" names an ABI, not a CPU floor. Debian's armhf is ARMv7 and its libc says so --
# readelf -A reports Tag_CPU_arch: v7 -- so a binary built with that toolchain does not run
# on an ARM1176, however the project's own objects were compiled. Raspberry Pi OS keeps the
# name and floors at ARMv6, and its libc says v6.
#
# The two cannot be reconciled with compiler flags: -mcpu=arm1176jzf-s makes OUR objects
# v6 and the libc they link against is still v7. Measured, before this image existed: all
# 203 objects in libjvm.a came out v6KZ and the linked runMidlet came out v7.
#
# WHAT THIS MEANS FOR THE BUILD SCRIPTS: nothing. The compiler in here is called
# arm-linux-gnueabihf-gcc, the same name scripts/lib/linux-config.mk already uses for
# armhf, and it defaults to -march=armv6+fp -marm -mfpu=vfp on its own. RUNNER_ARCH=armhf
# inside this container produces ARMv6 with no special case anywhere.
#
# NO EMULATION. ARMv6 is a subset of ARMv7 and an ARMv8 core running AArch32 executes both,
# so this runs at full speed on an arm64 host. On an x86-64 host it needs binfmt/qemu and
# will be slow; that is a property of the host, not of this file.
#
# BOOKWORM, glibc 2.36: the same floor as the ARMv7 linux-sbc package (#103), which supports
# Raspberry Pi OS trixie (current) and bookworm (Legacy) and not bullseye, whose support has
# ended. Raspbian bookworm is still ARMv6: its libc reports Tag_CPU_arch: v6, VFPv2.
#
FROM balenalib/raspberry-pi-debian:bookworm

# gawk, not mawk: phoneME's build calls gawk by name (midp/build/common/reldir), and the
# failure without it is a stream of "gawk: not found" that does not stop the build and
# quietly produces the wrong makefiles.
RUN apt-get update && \
    apt-get install -y --no-install-recommends \
        gcc g++ libc6-dev binutils make \
        gawk sed perl python3 \
        zip unzip file ca-certificates curl \
        util-linux && \
    rm -rf /var/lib/apt/lists/*

#
# JDK 8, because MIDP's sources are -source 1.3 -target 1.1 and only javac 8 still accepts
# those. Raspbian has had no openjdk-8 since bullseye (buster did, and its archive is EOL --
# apt cannot even fetch a Release file for it any more).
#
# Its ARCHITECTURE DOES NOT MATTER. javac emits bytecode, so this is a build tool that has
# to run, not a thing that ends up in the output. Adoptium's arm32 build runs here.
#
ARG JDK8_URL=https://api.adoptium.net/v3/binary/latest/8/ga/linux/arm/jdk/hotspot/normal/eclipse
RUN curl -fsSL "$JDK8_URL" -o /tmp/jdk8.tar.gz && \
    mkdir -p /opt/jdk8 && \
    tar -xzf /tmp/jdk8.tar.gz -C /opt/jdk8 --strip-components=1 && \
    rm /tmp/jdk8.tar.gz && \
    /opt/jdk8/bin/javac -version

ENV JDK8=/opt/jdk8
ENV PATH=/opt/jdk8/bin:$PATH
