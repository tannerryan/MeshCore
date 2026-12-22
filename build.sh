#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
export PLATFORMIO_DISABLE_UPGRADE_CHECK="${PLATFORMIO_DISABLE_UPGRADE_CHECK:-true}"
exec python3 scripts/firmware.py "$@"
