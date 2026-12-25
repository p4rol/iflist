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
# Run every fixture case through iflist-fixture.
#
#   sh tests/run_cases.sh ./iflist-fixture tests/cases
#
# NAME.in is the fixture. With NAME.out, the driver must exit 0 and print
# exactly NAME.out, and print it again for every rotation of the records,
# forwards and reversed: the table must not depend on the order the kernel
# lists interfaces in. Every line of the table must have the same length,
# since every column is padded. With NAME.err, it must exit 2 and print exactly
# NAME.err on standard error. A run that takes over 10 seconds
# (IFLIST_CASE_LIMIT) is killed by timeout(1) and fails.

set -u

driver=$1
dir=$2
limit=${IFLIST_CASE_LIMIT:-10}
pass=0
fail=0
work=$(mktemp -d "${TMPDIR:-/tmp}/iflist-cases.XXXXXXXX") || exit 1
trap 'rm -rf "$work"' EXIT

command -v timeout >/dev/null || {
	echo "run_cases.sh: needs timeout(1)" >&2
	exit 1
}

# run ARGS...: run the driver with a time limit; sets rc (124: killed).
# timeout sends TERM after the limit, KILL a second later (exit 137). No
# watchdog shell is signalled: ksh can take a trapped signal just before
# it waits, and then waits for the whole limit.
run() {
	timeout -k 1 "$limit" "$driver" "$@" >"$work/out" 2>"$work/err"
	rc=$?
	case $rc in
	124|137) rc=124 ;;
	esac
}

# report CASE WHAT WANT GOT
report() {
	if [ "$rc" -eq 124 ]; then
		echo "FAIL $1$2: killed after ${limit}s"
	else
		echo "FAIL $1$2 (exit $rc)"
		diff -u "$3" "$4" | sed 's/^/    /'
		[ -s "$work/err" ] && sed 's/^/    stderr: /' "$work/err"
	fi
	fail=$((fail + 1))
}

for fx in "$dir"/*.in; do
	name=${fx%.in}
	cname=$(basename "$name")
	if [ -f "$name.out" ]; then
		run "$fx"
		if [ "$rc" -ne 0 ] || ! cmp -s "$work/out" "$name.out" ||
		    [ -s "$work/err" ]; then
			report "$cname" "" "$name.out" "$work/out"
			continue
		fi
		lens=$(awk '{ print length($0) }' "$work/out" | sort -u |
		    wc -l | tr -d ' ')
		if [ "$lens" -ne 1 ]; then
			echo "FAIL $cname: lines of $lens different lengths"
			fail=$((fail + 1))
			continue
		fi
		n=$(grep -c '^[[:space:]]*iface[[:space:]]' "$fx")
		k=0
		bad=
		while [ "$k" -lt "$n" ] && [ -z "$bad" ]; do
			for r in "" -R; do
				run $r -k "$k" "$fx"
				if [ "$rc" -ne 0 ] ||
				    ! cmp -s "$work/out" "$name.out"; then
					report "$cname" " with $r -k $k" \
					    "$name.out" "$work/out"
					bad=1
					break
				fi
			done
			k=$((k + 1))
		done
		[ -z "$bad" ] && pass=$((pass + 1))
	elif [ -f "$name.err" ]; then
		run "$fx"
		if [ "$rc" -eq 2 ] && cmp -s "$work/err" "$name.err" &&
		    [ ! -s "$work/out" ]; then
			pass=$((pass + 1))
			continue
		fi
		report "$cname" "" "$name.err" "$work/err"
	else
		echo "FAIL $cname: no $cname.out or $cname.err"
		fail=$((fail + 1))
	fi
done

# Option cases: opts/NAME.args holds a fixture case name and iflist's
# arguments. stdout must equal NAME.out, stderr NAME.err and the exit
# status NAME.exit; a missing file means empty output or exit 0. The
# output must not change with the order of the records either.
empty=$work/empty
: >"$empty"
for args in "$dir"/opts/*.args; do
	[ -f "$args" ] || continue
	name=${args%.args}
	cname=opts/$(basename "$name")
	set -- $(cat "$args")
	fx=$dir/$1.in
	shift
	want_out=$empty want_err=$empty want_rc=0
	[ -f "$name.out" ] && want_out=$name.out
	[ -f "$name.err" ] && want_err=$name.err
	[ -f "$name.exit" ] && want_rc=$(cat "$name.exit")
	n=$(grep -c '^[[:space:]]*iface[[:space:]]' "$fx")
	[ "$n" -eq 0 ] && n=1
	k=0
	bad=
	while [ "$k" -lt "$n" ] && [ -z "$bad" ]; do
		for r in "" -R; do
			run $r -k "$k" "$fx" -- "$@"
			if [ "$rc" -ne "$want_rc" ]; then
				echo "FAIL $cname with $r -k $k: exit $rc, want $want_rc"
				sed 's/^/    stderr: /' "$work/err"
				fail=$((fail + 1))
				bad=1
			elif ! cmp -s "$work/out" "$want_out"; then
				report "$cname" " with $r -k $k" "$want_out" \
				    "$work/out"
				bad=1
			elif ! cmp -s "$work/err" "$want_err"; then
				report "$cname" " (stderr) with $r -k $k" \
				    "$want_err" "$work/err"
				bad=1
			fi
			[ -n "$bad" ] && break
		done
		k=$((k + 1))
	done
	[ -z "$bad" ] && pass=$((pass + 1))
done

echo "fixture cases: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
