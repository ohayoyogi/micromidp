#!/usr/bin/env bash
#
# Push the MIDlet image to GitHub's registry.
#
# WHAT AGENTS GET, AND THE ONE THING THAT LIMITS IT
#
# The compile half -- javac, preverify, package -- is portable: the preverifier is built
# from source inside the image and Temurin runs anywhere. The RUN half is not. The runner
# is the libretro core linked against MIDP and CLDC. build-phoneme-linux.sh builds
# the shared armhf/i386 stack; the frontend and its matching runtime/system files
# must also be staged into the image. Stack support alone does not bundle a runner.
#
# The tag therefore names the platform rather than pretending one image serves both, and
# midletrun explains itself when it is absent rather than just failing.
#
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

OWNER="${OWNER:-ohayoyogi}"
REG="${REG:-ghcr.io}"
NAME="${NAME:-$REG/$OWNER/micromidp-midlet}"
LOCAL="${LOCAL:-micromidp/midlet:latest}"

ARCH=$(docker image inspect "$LOCAL" --format '{{.Architecture}}' 2>/dev/null || true)
if [ -z "$ARCH" ]; then
    echo "no local image $LOCAL -- run scripts/build-midlet-image.sh first" >&2
    exit 1
fi

# Does this one carry a runner? The tag should not claim more than the image does.
if docker run --rm --entrypoint test "$LOCAL" -x /opt/micromidp/run/test_frontend_pme; then
    KIND=full
else
    KIND=compile
fi
TAG="$KIND-$ARCH"

echo "local:  $LOCAL  ($ARCH, $KIND)"
echo "pushing as:"
echo "   $NAME:$TAG"
[ "$KIND" = full ] && echo "   $NAME:latest"

#
# ghcr wants a token, not the SSH key that pushes the repository. A classic PAT with
# write:packages, or a fine-grained one with Packages: read and write.
#
#   echo "$TOKEN" | docker login ghcr.io -u <user> --password-stdin
#
if ! docker system info 2>/dev/null | grep -q "ghcr.io"; then
    if [ -z "${GHCR_TOKEN:-}" ]; then
        cat >&2 <<'NOTE'

not logged in to ghcr.io.

  echo "$YOUR_PAT" | docker login ghcr.io -u ohayoyogi --password-stdin

The PAT needs write:packages. The SSH key that pushes the repository does not work
here -- the registry is a separate service with separate credentials.

NOTE
        exit 1
    fi
    echo "$GHCR_TOKEN" | docker login "$REG" -u "$OWNER" --password-stdin
fi

docker tag "$LOCAL" "$NAME:$TAG"
docker push "$NAME:$TAG"
if [ "$KIND" = full ]; then
    docker tag "$LOCAL" "$NAME:latest"
    docker push "$NAME:latest"
fi

cat <<NOTE

published. An agent uses it with:

  docker run --rm --user "\$(id -u):\$(id -g)" -v "\$PWD:/work" \\
      $NAME:$TAG MyGame --run

The package starts private. To let other machines pull it without a token, make it
public: github.com/users/$OWNER/packages -> micromidp-midlet -> Package settings.
NOTE
