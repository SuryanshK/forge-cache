#!/usr/bin/env sh
set -eu
make -C "$(dirname "$0")/.." build
exec "$(dirname "$0")/../build/forgecache" "$@"
