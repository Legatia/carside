#!/bin/sh
# Builds carside and its tests off QNX into build/. CC picks the compiler:
#   scripts/build.sh                 # cc
#   CC="zig cc" scripts/build.sh     # any target zig has
# For QNX, see the Makefile (qcc).
set -eu
cd "$(dirname "$0")/.."
CC=${CC:-cc}
CFLAGS=${CFLAGS:--std=c11 -O1 -g -Wall -Wextra -Wno-unused-parameter}
EXE=""
LIBS="-lm -lpthread"
case "$(uname -s)" in MINGW* | MSYS* | CYGWIN*) EXE=".exe" LIBS="" ;; esac
if [ -n "${TARGET:-}" ]; then CC="$CC -target $TARGET"; fi
mkdir -p build
CORE=$(ls src/*.c)
# shellcheck disable=SC2086
$CC $CFLAGS -o "build/carside-tests$EXE" $CORE tests/*.c $LIBS
if [ -f tools/carside.c ]; then
	# shellcheck disable=SC2086
	$CC $CFLAGS -o "build/carside$EXE" $CORE tools/*.c $LIBS
fi
echo "built: $(ls build | tr '\n' ' ')"
