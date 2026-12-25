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
# Run every check this host can run, one line per check. It stands in for
# CI while GitHub Actions cannot run.
#
#   sh tests/check.sh
#
# OpenBSD: warnings as errors, fixture cases, fuzz checks and allocation
#   failures under MALLOC_OPTIONS=S, unveil and pledge (ktrace), the
#   static analyser (llvm package).
#   COMPARE_V0=1 adds make compare-v0 (on an OpenBSD router; the
#   intended changes are in tests/baseline/v0-changes.sed); ROOT=1 adds
#   "doas make test-root" (on a test machine only).
# Linux and others: gcc and clang, each plain and with ASan and UBSan;
#   allocation failures under ASan; bmake; the analyser; FUZZTIME seconds
#   of fuzzing (default 60, 0 to skip).
#
# Logs go to a new directory under ${TMPDIR:-/tmp}, kept only when a
# check fails.

set -u

logs=$(mktemp -d "${TMPDIR:-/tmp}/iflist-check.XXXXXXXX") || exit 1
failed=0
san="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all"
strict="-O2 -g -Werror"

# step NAME COMMAND...: run COMMAND from a clean tree, report one line.
step() {
	name=$1
	shift
	make clean >/dev/null 2>&1
	if "$@" >"$logs/$name.log" 2>&1; then
		printf 'ok    %-22s %s\n' "$name" "$(tail -n 1 "$logs/$name.log")"
	else
		printf 'FAIL  %-22s see %s\n' "$name" "$logs/$name.log"
		failed=$((failed + 1))
	fi
}

have() {
	command -v "$1" >/dev/null 2>&1
}

if [ "$(uname)" = OpenBSD ]; then
	analyzer=$(ls /usr/local/bin/clang-[0-9]* 2>/dev/null | sort -V |
	    tail -n 1)
	step build-werror make CFLAGS="$strict" all iflist-fixture fuzz-replay \
	    rates-test
	step test env MALLOC_OPTIONS=S make CFLAGS="$strict" test
	step test-failalloc env MALLOC_OPTIONS=S make test-failalloc
	step test-pledge make test-pledge
	step package-check make package-check
	if [ -n "$analyzer" ]; then
		step analyze make analyze ANALYZER="$analyzer"
	else
		echo "skip  analyze                no clang-NN (pkg_add llvm)"
	fi
	if [ "${COMPARE_V0:-0}" = 1 ]; then
		step compare-v0 make compare-v0
	fi
	if [ "${ROOT:-0}" = 1 ]; then
		step test-root sh -c 'make all && doas make test-root'
	fi
else
	for c in gcc clang; do
		have "$c" || { echo "skip  $c                    not installed"; continue; }
		step "test-$c" make CC="$c" CFLAGS="$strict" test
		step "test-$c-asan" make CC="$c" CFLAGS="$san" \
		    LDFLAGS="-fsanitize=address,undefined" test
	done
	if have clang; then
		step test-failalloc make CC=clang CFLAGS="$san" \
		    LDFLAGS="-fsanitize=address,undefined" test-failalloc
		step analyze make analyze
		if [ "${FUZZTIME:-60}" -gt 0 ]; then
			step fuzz make fuzz FUZZTIME="${FUZZTIME:-60}"
		fi
	fi
	if have bmake; then
		step test-bmake bmake test
	fi
fi
make clean >/dev/null 2>&1

if [ "$failed" -eq 0 ]; then
	rm -rf "$logs"
	echo "check: all passed"
else
	echo "check: $failed failed; logs in $logs"
	exit 1
fi
