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
# Check the time limit of tests/run_cases.sh with fake drivers.
#
#   sh tests/run_cases_test.sh tests/run_cases.sh ./iflist-fixture
#
# 1. A driver that exits at once must never wait for the time limit, also
#    when every CPU is busy (a one-CPU machine waited 10 seconds a run).
# 2. A driver that hangs until its -t alarm must be reported as killed.
# 3. iflist-fixture -t 1 on a fixture that never comes (a FIFO nobody
#    writes) is killed by SIGALRM after a second.

set -u

runner=$1
driver=$2
# The fast driver runs with the usual 10-second limit: a run that waits
# for it leaves a gap of 10 seconds, far above any stall the busy CPUs
# cause. The hanging driver gets 3, to keep the test short.
fastlimit=10
limit=3
ncase=200
fail=0
work=$(mktemp -d "${TMPDIR:-/tmp}/iflist-runner.XXXXXXXX") || exit 1
hogs=
trap 'for h in $hogs; do kill "$h" 2>/dev/null; done; rm -rf "$work"' EXIT

mkdir "$work/fast" "$work/hang"
# The fast driver logs the second it starts in, so a wait shows as a gap.
printf '#!/bin/sh\ndate +%%s >>"%s/starts"\necho ok\n' "$work" \
    >"$work/fast.sh"
# The hanging driver dies of SIGALRM after its -t seconds, as
# iflist-fixture does; without -t it hangs for 30.
printf '#!/bin/sh\n[ "$1" = -t ] && sleep "$2" && kill -ALRM $$\nsleep 30\n' \
    >"$work/hang.sh"
chmod +x "$work/fast.sh" "$work/hang.sh"
# Cases of one interface: three runs each (as it is, -k 0, -R -k 0).
i=0
while [ "$i" -lt "$ncase" ]; do
	echo 'iface x0' >"$work/fast/c$i.in"
	echo ok >"$work/fast/c$i.out"
	i=$((i + 1))
done
echo 'iface x0' >"$work/hang/h.in"
echo ok >"$work/hang/h.out"

# 1. Four busy loops for each CPU, so the runner's processes wait for a
# CPU as they do on a machine with one.
ncpu=$(sysctl -n hw.ncpuonline 2>/dev/null || getconf _NPROCESSORS_ONLN \
    2>/dev/null || echo 1)
i=0
while [ "$i" -lt $((4 * ncpu)) ]; do
	sh -c 'while :; do :; done' &
	hogs="$hogs $!"
	i=$((i + 1))
done
IFLIST_CASE_LIMIT=$fastlimit sh "$runner" "$work/fast.sh" "$work/fast" \
    >"$work/out1" 2>&1
rc=$?
for h in $hogs; do kill "$h" 2>/dev/null; done
hogs=
# The longest time between two runs, in whole seconds: a few at most
# unless the runner waited for the limit.
gap=$(awk 'NR > 1 && $1 - last > max { max = $1 - last }
    { last = $1 } END { print max + 0 }' "$work/starts")
runs=$(wc -l <"$work/starts" | tr -d ' ')
if [ "$rc" -ne 0 ] || ! grep -q "^fixture cases: $ncase passed, 0 failed\$" \
    "$work/out1" || [ "$runs" -ne $((3 * ncase)) ]; then
	echo "FAIL fast driver: exit $rc"
	sed 's/^/    /' "$work/out1"
	fail=$((fail + 1))
elif [ "$gap" -ge $((fastlimit - 2)) ]; then
	echo "FAIL fast driver: ${gap}s between two of $runs runs, the runner" \
	    "waited for the ${fastlimit}s limit"
	fail=$((fail + 1))
fi

# 2. The hanging driver is killed after the limit, once.
start=$(date +%s)
IFLIST_CASE_LIMIT=$limit sh "$runner" "$work/hang.sh" "$work/hang" \
    >"$work/out2" 2>&1
rc=$?
took=$(($(date +%s) - start))
if [ "$rc" -eq 0 ] || ! grep -q "^FAIL h: killed after ${limit}s\$" \
    "$work/out2" || ! grep -q '^fixture cases: 0 passed, 1 failed$' \
    "$work/out2"; then
	echo "FAIL hanging driver: exit $rc"
	sed 's/^/    /' "$work/out2"
	fail=$((fail + 1))
elif [ "$took" -gt $((limit + 3)) ]; then
	echo "FAIL hanging driver: killed after ${took}s, limit ${limit}s"
	fail=$((fail + 1))
fi

# 3. The real driver's alarm. A writer opens the FIFO after 10 seconds, so
# a driver without the alarm ends instead of hanging the test.
mkfifo "$work/fifo"
(sleep 10; exec 3<>"$work/fifo") &
safety=$!
start=$(date +%s)
"$driver" -t 1 "$work/fifo" >"$work/out3" 2>&1
rc=$?
took=$(($(date +%s) - start))
kill "$safety" 2>/dev/null
if [ "$rc" -ne 142 ] || [ "$took" -gt 3 ]; then
	echo "FAIL $driver -t 1: exit $rc after ${took}s, want 142 (SIGALRM)" \
	    "after 1s"
	sed 's/^/    /' "$work/out3"
	fail=$((fail + 1))
fi

if [ "$fail" -eq 0 ]; then
	echo "runner: 3 checks, 0 failed"
else
	echo "runner: 3 checks, $fail failed"
fi
[ "$fail" -eq 0 ]
