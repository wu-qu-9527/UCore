#!/usr/bin/env bash
set -euo pipefail

CDPATH= cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
source ./env.sh

if ! command -v scons >/dev/null; then
    printf 'SCons is missing. See the Linux setup in AGENTS.md.\n' >&2
    exit 127
fi

exec scons "$@"
