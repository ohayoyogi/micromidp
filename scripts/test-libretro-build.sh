#!/usr/bin/env bash
# Compatibility entrypoint for the Linux stack/consumer configuration tests.
set -euo pipefail
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
exec "$ROOT/scripts/test-linux-build.sh" "$@"
