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
# Fail each allocation in turn and check that iflist-fixture stops
# cleanly: exit 1 or 2 with "out of memory" on standard error, no crash,
# and (in a sanitiser build) no sanitiser or leak report.
#
#   sh tests/failalloc.sh ./iflist-fixture-fa tests/cases
#
# For each case with a .out file, and each option case with -r or -w
# (opts/NAME.args), a first run counts the allocations; then every one
# of them is failed once. With -w some tables may come out before the
# failure; only the exit status and the message count.

set -u

bin=$1
dir=$2
cases=0
runs=0
fail=0
work=$(mktemp -d "${TMPDIR:-/tmp}/iflist-fa.XXXXXXXX") || exit 1
trap 'rm -rf "$work"' EXIT

# try NAME FIXTURE [ARG ...]: fail each allocation of one run in turn.
try() {
	cname=$1
	fx=$2
	shift 2
	IFL_FAIL_COUNT=1 "$bin" "$fx" -- "$@" >/dev/null 2>"$work/err"
	k=$(sed -n 's/^allocations: //p' "$work/err")
	if [ -z "$k" ]; then
		echo "FAIL $cname: no allocation count"
		fail=$((fail + 1))
		return
	fi
	cases=$((cases + 1))
	n=1
	while [ "$n" -le "$k" ]; do
		IFL_FAIL_AT=$n "$bin" "$fx" -- "$@" >"$work/out" 2>"$work/err"
		rc=$?
		runs=$((runs + 1))
		if { [ "$rc" -ne 1 ] && [ "$rc" -ne 2 ]; } ||
		    ! grep -q 'out of memory' "$work/err" ||
		    grep -q 'ERROR:' "$work/err"; then
			echo "FAIL $cname: allocation $n of $k (exit $rc)"
			sed 's/^/    /' "$work/err" | head -20
			fail=$((fail + 1))
		fi
		n=$((n + 1))
	done
}

for fx in "$dir"/*.in; do
	[ -f "${fx%.in}.out" ] || continue
	try "$(basename "${fx%.in}")" "$fx"
done
for args in "$dir"/opts/*.args; do
	name=${args%.args}
	[ -f "$name.out" ] || continue
	set -- $(cat "$args")
	fx=$dir/$1.in
	shift
	rates=
	for a in "$@"; do
		case $a in
		--) break ;;
		-*[rw]*) rates=1 ;;
		-*) ;;
		*) break ;;
		esac
	done
	[ -n "$rates" ] || continue
	try "opts/$(basename "$name")" "$fx" "$@"
done

echo "allocation failures: $runs runs over $cases cases, $fail failed"
[ "$fail" -eq 0 ]
