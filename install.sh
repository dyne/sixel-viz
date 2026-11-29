#!/usr/bin/env bash
# Compatibility entry point for the original GitHub installation URL.
set -eu
installer=$(mktemp)
trap 'rm -f -- "$installer"' EXIT
curl -fsSL https://dyne.org/sixel-viz/install.sh -o "$installer"
bash "$installer" "$@"
