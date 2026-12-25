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
# Root test (OpenBSD): create a vether, a VLAN on it and a PPPoE interface
# on the VLAN, check iflist's rows for them and their traffic with -r,
# and destroy them again.
#
#   doas sh tests/root/interfaces.sh ./iflist
#
# Run it on a test machine, not on a router: it adds 192.0.2.90/24 to
# vlan90 while it runs, and pppoe90 sends PPPoE discovery packets on
# vlan90 and pings to 192.0.2.91 send ARP requests there (they go
# nowhere: vether90 has no peer). It refuses to start if
# any of its interfaces already exists.

set -u

bin=$1
ifs="pppoe90 vlan90 vether90"
pass=0
fail=0

if [ "$(id -u)" -ne 0 ]; then
	echo "tests/root/interfaces.sh: must run as root" >&2
	exit 1
fi
for i in $ifs; do
	if ifconfig "$i" >/dev/null 2>&1; then
		echo "tests/root/interfaces.sh: $i exists; not touching it" >&2
		exit 1
	fi
done

cleanup() {
	for i in $ifs; do
		ifconfig "$i" destroy 2>/dev/null
	done
}
trap cleanup EXIT INT TERM

ifconfig vether90 create &&
    ifconfig vether90 lladdr 02:00:00:00:90:01 up &&
    ifconfig vlan90 create &&
    ifconfig vlan90 vnetid 90 parent vether90 up &&
    ifconfig vlan90 inet 192.0.2.90/24 &&
    ifconfig pppoe90 create &&
    ifconfig pppoe90 pppoedev vlan90 up || {
	echo "tests/root/interfaces.sh: could not create the interfaces" >&2
	exit 1
}

# An empty PATH: iflist must read everything from the kernel itself, not
# by running ifconfig as v0.0.0 did for PPPoE parents.
case $bin in
/*) ;;
*) bin=$(pwd)/$bin ;;
esac
out=$(PATH=/var/empty MALLOC_OPTIONS=S "$bin" 2>&1)
rc=$?

# expect NAME REGEX: the row for NAME must match REGEX (extended).
expect() {
	row=$(printf '%s\n' "$out" | awk -v n="$1" '$1 == n')
	if printf '%s\n' "$row" | grep -Eq "$2"; then
		pass=$((pass + 1))
	else
		echo "FAIL $1: row \"$row\" does not match /$2/"
		fail=$((fail + 1))
	fi
}

if [ "$rc" -ne 0 ]; then
	echo "FAIL iflist exited $rc"
	fail=$((fail + 1))
fi
# Columns from Link-Speed on: speed, Admin, Link, Type.
expect vether90 '^vether90 +02:00:00:00:90:01 +- +- +- +.* +up +up +Ethernet *$'
expect vlan90 '^vlan90 +vether90 +192\.0\.2\.90 +/24 +256 +- +up +up +VLAN *$'
# pppoe90 is set up but has no PPPoE peer: Admin up, Link down.
expect pppoe90 '^pppoe90 +vlan90 +- +- +- +- +up +down +PPPoE *$'

# The chain is one group: pppoe90, vlan90, vether90 on consecutive lines.
order=$(printf '%s\n' "$out" | awk '
	$1 == "pppoe90" { p = NR } $1 == "vlan90" { v = NR }
	$1 == "vether90" { e = NR }
	END { print (p && v == p + 1 && e == v + 1) ? "ok" : "bad" }')
if [ "$order" = ok ]; then
	pass=$((pass + 1))
else
	echo "FAIL order: pppoe90, vlan90 and vether90 are not consecutive"
	fail=$((fail + 1))
fi

[ "$fail" -ne 0 ] && printf '%s\n' "$out" | sed 's/^/    /'

# Traffic (-r): pings to 192.0.2.91, which nobody has, make the kernel
# send ARP requests out of vlan90 and so out of vether90 during the
# interval; nothing comes back, as vether90 has no peer. Columns from
# Link-Speed on: speed, Admin, Link, In-Pkt/s, Out-Pkt/s, In-Rate,
# Out-Rate, Type.
ping -n -c 30 -i 0.1 192.0.2.91 >/dev/null 2>&1 &
pingpid=$!
out=$(PATH=/var/empty "$bin" -r -i 2 vlan90 2>&1)
rc=$?
wait "$pingpid"
if [ "$rc" -ne 0 ]; then
	echo "FAIL iflist -r exited $rc"
	fail=$((fail + 1))
fi
sent='[1-9][0-9.]*[kMG]? +0 bps +[1-9][0-9.]* [kMG]?bps'
expect vlan90 "^vlan90 +- +up +up +0 +$sent +VLAN *\$"
expect vether90 "^vether90 +- +up +up +0 +$sent +Ethernet *\$"
[ "$fail" -ne 0 ] && printf '%s\n' "$out" | sed 's/^/    /'

# The administrator's intent: after "ifconfig vlan90 down", Admin is down.
if ifconfig vlan90 down; then
	out=$(PATH=/var/empty "$bin" vlan90 2>&1)
	expect vlan90 '^vlan90 +vether90 +192\.0\.2\.90 +/24 +256 +- +down +[a-z-]+ +VLAN *$'
	[ "$fail" -ne 0 ] && printf '%s\n' "$out" | sed 's/^/    /'
else
	echo "FAIL ifconfig vlan90 down"
	fail=$((fail + 1))
fi
echo "root interfaces: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
