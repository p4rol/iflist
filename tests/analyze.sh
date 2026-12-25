#!/bin/sh
#
# Copyright (c) 2024-2026 p4rol
#
# Permission to use, copy, modify, and distribute this software for any
# purpose with or without fee is hereby granted, provided that the above
# copyright notice and this permission notice appear in all copies.
#
# THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
# WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
# MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
# ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
# WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
# ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
# OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
#
# Run clang's static analyser on the sources; fail on any warning.
#
#   sh tests/analyze.sh [clang]
#
# On OpenBSD the base cc has no analyser: pass the llvm package's
# clang-NN (make analyze ANALYZER=clang-22). collect.c and main.c are
# analysed only on OpenBSD, where they build.

set -u

cc=${1:-clang}
srcs="model.c render.c fixture.c tests/fixture_main.c
    tests/fuzz/fuzz_fixture.c tests/fuzz/replay_main.c"
[ "$(uname)" = OpenBSD ] && srcs="main.c collect.c $srcs"

log=$(mktemp "${TMPDIR:-/tmp}/iflist-analyze.XXXXXXXX") || exit 1
trap 'rm -f "$log"' EXIT

n=0
for f in $srcs; do
	"$cc" --analyze -Xanalyzer -analyzer-output=text -I. -o /dev/null \
	    "$f" >>"$log" 2>&1 || { cat "$log"; exit 1; }
	n=$((n + 1))
done
if grep -q 'warning:' "$log"; then
	cat "$log"
	echo "analyze: $(grep -c 'warning:' "$log") warnings in $n files"
	exit 1
fi
echo "analyze: no warnings in $n files"
