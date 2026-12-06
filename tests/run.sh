#!/bin/sh
# Host-side unit tests for the pure-C parts of the app (no Flipper SDK needed).
#   tests/run.sh
# Needs only a C compiler (cc). The firmware code itself is built with `ufbt`.
set -eu
cd "$(dirname "$0")/.."

CC="${CC:-cc}"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
CFLAGS="-std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer"

$CC $CFLAGS tests/keeloq_test.c src/keeloq.c -o "$OUT/keeloq_test"
$CC $CFLAGS tests/sub_parse_test.c src/sub_parse_core.c -o "$OUT/sub_parse_test"

"$OUT/keeloq_test"
"$OUT/sub_parse_test"
