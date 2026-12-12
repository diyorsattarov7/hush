#!/usr/bin/env bash

set -euo pipefail

ios_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
root_dir="$(dirname "$ios_dir")"

if [[ -f "$root_dir/.env" ]]; then
    set -a
    source "$root_dir/.env"
    set +a
fi

: "${DEVELOPMENT_TEAM:?Set DEVELOPMENT_TEAM in the root .env file}"

export DEVELOPMENT_TEAM

cd "$ios_dir"

xcodegen generate
