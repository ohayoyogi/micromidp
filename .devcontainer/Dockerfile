# MIDlet application development environment.
#
# The base image is produced from docker/midlet/Dockerfile.  It contains the four
# artifacts an application author needs from this repository's phoneME build:
# JDK 8, the CLDC/MIDP class libraries, preverify, and the headless runner.
# Firmware SDKs deliberately stay out of this image; they are unrelated to writing a
# MIDlet and make each agent pay several gigabytes and a long toolchain build.
ARG MIDLET_IMAGE=micromidp/midlet:latest
FROM ${MIDLET_IMAGE}

USER root

# Tools useful to both a human and a coding agent.  Keep this list small: javac, jar,
# Python, gcc and make already come from the MIDlet image.
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      bash-completion ca-certificates curl file git jq less openssh-client ripgrep shellcheck tree unzip \
 && rm -rf /var/lib/apt/lists/*

# The parent is a command-line image and has an ENTRYPOINT.  A devcontainer must instead
# accept the editor's long-running command and start an ordinary shell when used directly.
ENTRYPOINT []
WORKDIR /workspaces/micromidp
# Current Temurin Ubuntu images already provide this unprivileged UID-1000 user. Dev
# Containers maps it to the local UID/GID, preventing root-owned files in the checkout.
USER ubuntu
CMD ["/bin/bash"]
