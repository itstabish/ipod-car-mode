#!/bin/sh
# Build and run the Car mode protocol tests on a computer (no iPod or car
# needed). Needs a C compiler with the address and undefined sanitizers.
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
CORE="$HERE/../firmware/usbstack/iap2"
OUT="${TMPDIR:-/tmp}/iap2_host_test"
cc -std=gnu99 -Wall -Wextra -Werror -fsanitize=address,undefined -g \
   -I"$CORE" "$HERE/iap2_host_test.c" "$CORE/iap2_core.c" -o "$OUT"
"$OUT" "$@"
