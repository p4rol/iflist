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
# Check that iflist restricts itself (OpenBSD): unveil(NULL, NULL) before
# reading the kernel, pledge() once the kernel has been read and before
# the table is written, and no ioctl or socket call after pledge. With
# -r, both readings, with the sleep between them, come before pledge, and
# without -r there is no sleep. With -w, pledge comes after the first
# reading, and then each table follows a sleep and a sysctl (getifaddrs
# reading the counters), with no ioctl or socket. -u adds one fcntl
# (F_ISATTY: isatty(3) on OpenBSD) before the kernel is read, and nothing
# after pledge (its output here is a file, so it scrolls); no other run
# makes one. Needs ktrace(1), not root. (kdump does not show pledge's promise string; a promise too
# narrow for what follows would kill iflist, and each run must exit 0
# with a table.)
#
#   sh tests/pledge.sh ./iflist

set -u

bin=$1
work=$(mktemp -d "${TMPDIR:-/tmp}/iflist-pledge.XXXXXXXX") || exit 1
trap 'rm -rf "$work"' EXIT
fail=0

# trace WANT ARG...: run iflist ARG... under ktrace; the calls that
# matter, in order, runs of the same call folded into one, must be WANT.
# sysctl counts only after pledge: libc makes its own before main.
trace() {
	want=$1
	shift
	if ! ktrace -f "$work/ktrace.out" -t c "$bin" "$@" >"$work/out" 2>&1
	then
		echo "FAIL iflist $* exited non-zero under ktrace"
		sed 's/^/    /' "$work/out"
		fail=1
		return
	fi
	kdump -f "$work/ktrace.out" >"$work/kdump" 2>&1
	seq=$(awk '
		$3 != "CALL" { next }
		{ c = $4; sub(/\(.*/, "", c) }
		c == "pledge" { pledged = 1 }
		c == "unveil" || c == "pledge" || c == "write" ||
		    c == "ioctl" || c == "socket" || c == "nanosleep" ||
		    c == "fcntl" ||
		    (c == "sysctl" && pledged) {
			if (c != last)
				printf "%s ", c
			last = c
		}' "$work/kdump")
	if [ "$seq" != "$want" ]; then
		echo "FAIL iflist $*: calls \"$seq\""
		echo "     want \"$want\""
		fail=1
	fi
	if ! head -n 2 "$work/out" | grep -q '^Interface '; then
		echo "FAIL iflist $*: no table header"
		fail=1
	fi
}

trace "unveil socket ioctl pledge write "
trace "unveil socket ioctl nanosleep socket ioctl pledge write " -r
trace "unveil socket ioctl pledge nanosleep sysctl write nanosleep sysctl write " \
    -w -c 2
trace "unveil fcntl socket ioctl pledge nanosleep sysctl write nanosleep sysctl write " \
    -u -c 2
[ "$fail" -eq 0 ] &&
    echo "pledge: unveil, the kernel (twice with -r), pledge, the table;" \
    "-w: pledge, then the counters and a table each interval"
exit "$fail"
