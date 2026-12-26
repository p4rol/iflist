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
# The README's screenshots: SVG pictures of a terminal, drawn from the
# made-up fixture cases, never from a real machine.
#
#   sh tests/screenshots.sh ./iflist-fixture tests/cases docs README.md
#   sh tests/screenshots.sh -w ./iflist-fixture tests/cases docs README.md
#
# Each picture is a "$ iflist ARGS" line and the driver's output for a
# fixture case and those arguments. The check draws every picture again
# and fails when one differs from its file in the directory, so a
# picture cannot fall behind the program or show anything that is not
# in the fixtures. make screenshots writes them (-w). The README must also
# show each output as text, line for line (indented or not).

set -u

write=
if [ "${1:-}" = -w ]; then
	write=1
	shift
fi
driver=$1
cases=$2
dir=$3
readme=$4
fail=0
n=0
work=$(mktemp -d "${TMPDIR:-/tmp}/iflist-shots.XXXXXXXX") || exit 1
trap 'rm -rf "$work"' EXIT

cat >"$work/svg.awk" <<'EOF'
# Lines of text to an SVG picture of a terminal; the first line is the
# command, drawn in green. Every column has the same width, so the
# picture is as wide as the longest line.
function esc(s) {
	gsub(/&/, "\\&amp;", s)
	gsub(/</, "\\&lt;", s)
	gsub(/>/, "\\&gt;", s)
	return s
}
{
	sub(/ +$/, "")
	line[NR] = $0
	if (length($0) > max)
		max = length($0)
}
END {
	cw = 8.4; lh = 18; pad = 16; top = 40
	w = int(max * cw + 2 * pad + 0.5)
	h = top + NR * lh + pad - 4
	printf "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%d\" " \
	    "height=\"%d\" viewBox=\"0 0 %d %d\" xml:space=\"preserve\" " \
	    "role=\"img\" aria-label=\"%s\">\n", w, h, w, h, esc(line[1])
	printf "<title>%s</title>\n", esc(line[1])
	printf "<style>text{font-family:ui-monospace,SFMono-Regular,Menlo," \
	    "Consolas,\"DejaVu Sans Mono\",\"Liberation Mono\",monospace;" \
	    "font-size:14px;fill:#d4d4d4;white-space:pre}" \
	    ".c{fill:#8fd18f}</style>\n"
	printf "<rect width=\"%d\" height=\"%d\" rx=\"8\" fill=\"#1e1e1e\"/>\n",
	    w, h
	printf "<circle cx=\"20\" cy=\"16\" r=\"5\" fill=\"#ff5f57\"/>\n"
	printf "<circle cx=\"38\" cy=\"16\" r=\"5\" fill=\"#febc2e\"/>\n"
	printf "<circle cx=\"56\" cy=\"16\" r=\"5\" fill=\"#28c840\"/>\n"
	for (i = 1; i <= NR; i++)
		printf "<text x=\"%d\" y=\"%d\"%s>%s</text>\n", pad,
		    top + (i - 1) * lh + 12, (i == 1 ? " class=\"c\"" : ""),
		    esc(line[i])
	printf "</svg>\n"
}
EOF

# NAME FIXTURE [ARGS...]: docs/NAME.svg shows "$ iflist ARGS" with the
# output for tests/cases/FIXTURE.in.
while read -r name fx args; do
	n=$((n + 1))
	{
		echo "\$ iflist${args:+ $args}"
		# shellcheck disable=SC2086
		"$driver" "$cases/$fx.in" -- $args
	} >"$work/text" 2>"$work/err"
	rc=$?
	if [ "$rc" -ne 0 ] || [ -s "$work/err" ]; then
		echo "FAIL $name: driver exit $rc"
		sed 's/^/    stderr: /' "$work/err"
		fail=$((fail + 1))
		continue
	fi
	if ! awk -f "$work/svg.awk" "$work/text" >"$work/$name.svg" ||
	    ! grep -q '^</svg>$' "$work/$name.svg"; then
		echo "FAIL $name: no picture drawn"
		fail=$((fail + 1))
		continue
	fi
	if ! sed 1d "$work/text" | awk -v f="$readme" '
	    { sub(/ +$/, ""); want[++n] = $0 }
	    END {
		while ((getline l < f) > 0) {
			sub(/^ +/, "", l)
			sub(/ +$/, "", l)
			got[++m] = l
		}
		for (i = 1; i + n - 1 <= m; i++) {
			for (j = 1; j <= n && got[i + j - 1] == want[j]; j++)
				;
			if (j > n)
				exit 0
		}
		exit 1
	    }'; then
		echo "FAIL $name: $readme does not show the output of" \
		    "\"iflist${args:+ $args}\" as text"
		fail=$((fail + 1))
	fi
	if [ -n "$write" ]; then
		cp "$work/$name.svg" "$dir/$name.svg"
	elif ! cmp -s "$work/$name.svg" "$dir/$name.svg"; then
		echo "FAIL $name: $dir/$name.svg is not the picture of" \
		    "\"iflist${args:+ $args}\" (make screenshots)"
		fail=$((fail + 1))
	fi
done <<'EOF'
iflist router
iflist-traffic traffic -r pppoe0 em0
EOF

if [ -n "$write" ]; then
	echo "screenshots: $((n - fail)) written to $dir, $fail failed"
else
	echo "screenshots: $n checked, $fail failed"
fi
[ "$fail" -eq 0 ]
