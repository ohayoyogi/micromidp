#
# Build a runnable MIDlet, and nothing else.
#
# WHAT A MIDLET ACTUALLY NEEDS, WHICH IS FAR LESS THAN THIS PROJECT NEEDS
#
# Building firmware means a 32-bit code generator that runs on the build host, two vendor
# SDKs and half an hour. Building a MIDlet needs three things:
#
#   javac 8            MIDP's own sources want -source 1.3 -target 1.1, and javac 8 is the
#                      last one that accepts them. Newer javac refuses outright.
#   preverify          CLDC HI only accepts preverified classes. 785KB, statically linked,
#                      and it builds from source in about a second -- which is why it is
#                      built here rather than shipped, so the image works on any host
#                      architecture rather than the one it was made on.
#   two class zips     cldc_classes.zip (86KB) and MIDP's classes.zip (890KB), to compile
#                      against. These are javac output from the phoneME build.
#
# WHY PREVERIFYING MATTERS MORE THAN IT SOUNDS
#
# An unpreverified jar INSTALLS WITHOUT COMPLAINT and then fails at launch with an alert
# that gives no reason at all -- the logging call that would explain it sits behind the
# alert, so it is not in the log either. The check at the end of the entrypoint is for
# exactly that, because catching it here is much cheaper than on a board.
#
# The tell is the StackMap attribute. preverify adds one to every method that needs it, so
# a correct jar has some classes with and some without; a jar with NONE is the broken case.
#
#
# WHY JAVAC 8 AND NOT SOMETHING OLDER
#
# MIDP's sources want -source 1.3 -target 1.1, and it is tempting to reach for a JDK from
# that era. Do not:
#
#   javac 8 is the LAST release that still accepts 1.3/1.1. It warns that they are
#   obsolete and then compiles them correctly, which is all that is needed -- every MIDlet
#   and every MIDP class in this project is built this way.
#
#   The older JDKs cannot be published. Oracle's 1.4 and 5 are not redistributable, so an
#   image containing one could not go in a public registry at all, and none of them have
#   arm64 builds. Temurin 8 is GPLv2+CE and is made to be shipped like this.
#
# So the old compiler problem is already solved, and solved by the newest thing that works
# rather than the oldest thing that would.
#
FROM eclipse-temurin:8-jdk

# gcc/make for the preverifier and python3 for the check at the end -- NOT build-essential,
# which drags in perl and doubles the image for nothing here. jar and javac come with the
# JDK; there is no need for zip.

RUN apt-get update \
 && apt-get install -y --no-install-recommends gcc make libc6-dev python3 \
 && rm -rf /var/lib/apt/lists/*

# Built here, not copied in. The preverifier is a host binary and copying one would tie the
# image to the architecture it was made on; the source is 1.8MB and takes a second.
COPY preverifier /src/preverifier
#
# -std=gnu89, because this is 2007 C and a compiler from this decade will not take it:
#
#     src/main.c:235:5: error: type of 'argc' defaults to 'int' [-Wimplicit-int]
#
# int main(argc, argv) is a K&R definition. It was a warning for thirty years and became an
# error in C23, which is what gcc 14 defaults to.
#
# -fcommon for the second wall behind it: str_buffer is a tentative definition in a header,
# so every object gets a copy, which gcc merged until 10 made -fno-common the default:
#
#     ld: jar_support.o:(.bss+0x0): multiple definition of `str_buffer'
#
# BOTH OF THESE HIT THE ORDINARY BUILD TOO on any recent distribution. This host has a gcc
# old enough not to notice, which is exactly why they went unseen -- see
# scripts/build-phoneme-*.sh, which now sets the same two.
#
RUN cd /src/preverifier/build/linux && make CC="gcc -std=gnu89 -fcommon" >/dev/null && \
    install -m755 preverify /usr/local/bin/preverify && rm -rf /src/preverifier

# The class library to compile against. These come from a phoneME build -- see
# scripts/build-midlet-image.sh, which stages them into the build context.
COPY lib/cldc_classes.zip lib/midp_classes.zip /opt/micromidp/lib/

#
# The runner. Staged from a phoneME build rather than compiled here, and therefore tied to
# one architecture -- see scripts/build-midlet-image.sh for why that trade was taken.
#
COPY run /opt/micromidp/run
RUN if [ -f /opt/micromidp/run/armhf/ld-linux-armhf.so.3 ]; then \
        install -m755 /opt/micromidp/run/armhf/ld-linux-armhf.so.3 /lib/ld-linux-armhf.so.3 && \
        mkdir -p /usr/lib/arm-linux-gnueabihf && \
        cp /opt/micromidp/run/armhf/lib*.so.* /usr/lib/arm-linux-gnueabihf/ ; fi

COPY midletc /usr/local/bin/midletc
COPY midletrun /usr/local/bin/midletrun
RUN chmod +x /usr/local/bin/midletc /usr/local/bin/midletrun

#
# GPLv2, and this image contains binaries built from it -- CLDC and MIDP class libraries,
# and on some builds the runner. Distributing those carries the obligation to offer the
# corresponding source, so the image says where it is rather than leaving someone to guess.
#
LABEL org.opencontainers.image.title="micromidp MIDlet build environment" \
      org.opencontainers.image.description="Compile, preverify and run J2ME MIDlets for micromidp" \
      org.opencontainers.image.source="https://github.com/ohayoyogi/micromidp" \
      org.opencontainers.image.licenses="GPL-2.0-only"

WORKDIR /work
ENTRYPOINT ["/usr/local/bin/midletc"]
