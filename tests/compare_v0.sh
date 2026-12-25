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
# Run iflist and the frozen v0.0.0 source on this machine and compare their
# tables (OpenBSD only).
#
#   sh tests/compare_v0.sh ./iflist tests/baseline/list_interfaces-v0.0.0.c \
#       tests/baseline/v0-changes.sed
#
# Both tables are split into fields at the header's column positions and
# written as "field|field|...", so that differences in column width do not
# count. Columns v0.0.0 did not have (Link) are left out of iflist's. The
# sed script then turns v0.0.0's fields into what iflist should print now;
# each intended change is a line in it. Any other difference fails.

set -u

new=$1
old_src=$2
changes=$3
work=$(mktemp -d "${TMPDIR:-/tmp}/iflist-v0.XXXXXXXX") || exit 1
trap 'rm -rf "$work"' EXIT

# fields [DROP]: the table on stdin as "|"-separated fields, leaving out
# the column whose header is DROP.
fields() {
	awk -v drop="${1-}" '
	NR == 1 {
		n = 0
		for (i = 1; i <= length($0); i++)
			if (substr($0, i, 1) != " " &&
			    (i == 1 || substr($0, i - 1, 1) == " "))
				start[++n] = i
	}
	/^[- ]+$/ { next }
	{
		out = ""
		for (k = 1; k <= n; k++) {
			len = k < n ? start[k + 1] - start[k] : length($0)
			f = substr($0, start[k], len)
			gsub(/^ +| +$/, "", f)
			if (NR == 1)
				head[k] = f
			if (head[k] == drop)
				continue
			out = out "|" f
		}
		print substr(out, 2)
	}'
}

${CC:-cc} -O2 -o "$work/list_interfaces" "$old_src" 2>"$work/cc.log" || {
	cat "$work/cc.log"
	exit 1
}
"$work/list_interfaces" >"$work/v0.txt" || exit 1
"$new" >"$work/new.txt" || exit 1
fields <"$work/v0.txt" >"$work/v0.f"
sed -f "$changes" "$work/v0.f" >"$work/want.f" || exit 1
fields Link <"$work/new.txt" >"$work/new.f"

if cmp -s "$work/want.f" "$work/new.f"; then
	n=$(diff "$work/v0.f" "$work/new.f" | grep -c '^>')
	echo "compare-v0: as v0.0.0 with the intended changes" \
	    "($n of $(wc -l <"$work/new.f" | tr -d ' ') lines differ)"
	exit 0
fi
echo "compare-v0: unexpected difference (- v0.0.0 with intended changes," \
    "+ iflist)"
diff -u "$work/want.f" "$work/new.f"
exit 1
