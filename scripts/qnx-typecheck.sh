#!/bin/sh
# Type-checks the QNX programs off QNX, against qnx/stub (stand-ins for the
# QNX declarations they use). Not a build: qcc and the SDP's headers are.
set -eu
cd "$(dirname "$0")/.."
CC=${CC:-cc}
for f in qnx/qnxbus.c qnx/carbus.c qnx/carsided.c qnx/carside_act.c qnx/carsim_main.c qnx/carside_mcp.c docs/tutorial/twochan.c; do
	# shellcheck disable=SC2086
	$CC -std=c11 -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE -c -o build/typecheck.o -Wall -Wextra -Wno-unused-parameter -Iqnx/stub ${TARGET:+-target $TARGET} "$f"
done
echo "type-checked: qnx/*.c"
