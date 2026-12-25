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
# Check that iflist.8 matches the program:
#   - mandoc -Tlint -Wstyle reports nothing (skipped without mandoc).
#     -Wstyle on purpose: plain -Tlint on OpenBSD adds the base system's
#     own conventions (a CVS $Mdocdate$ and $OpenBSD$ id), which apply
#     to pages in OpenBSD's source tree, not to iflist;
#   - every column header (render.c), option (cli.c), type label
#     (model.c) and exit status (iflist.h) is described;
#   - the example tables are tests/cases/router.out,
#     tests/cases/opts/traffic.out and tests/cases/opts/watch_example.out
#     without trailing blanks; a time line (hh:mm:ss) matches any other.
#
#   sh tests/man.sh iflist.8

set -u

man=$1
fail=0
checked=0

bad() {
	echo "FAIL $*"
	fail=$((fail + 1))
}

# has LINE: the page has this exact line.
has() {
	checked=$((checked + 1))
	grep -Fxq -- "$1" "$man" || bad "iflist.8 has no line \"$1\""
}

if command -v mandoc >/dev/null 2>&1; then
	checked=$((checked + 1))
	lint=$(mandoc -Tlint -Wstyle "$man" 2>&1)
	[ -z "$lint" ] || bad "mandoc -Tlint: $lint"
else
	echo "skip mandoc -Tlint (no mandoc)"
fi

# Column headers: the strings in render.c's headers[] table.
for h in $(sed -n '/^static const char \*headers\[NCOLS\]/,/^};/p' render.c |
    grep -o '"[^"]*"' | tr -d '"'); do
	has ".It $h"
done

# Options: the letters in cli.c's usage line.
letters=$(sed -n 's/^#define USAGE.*\[-\([A-Za-z]*\)\].*/\1/p' cli.c)
[ -n "$letters" ] || bad "no options found in cli.c"
has ".Op Fl $letters"
for c in $(echo "$letters" | sed 's/./& /g'); do
	has ".It Fl $c"
done
# Options with a value, such as "[-i seconds]".
valued=$(sed -n '/^#define USAGE/,/[^\\]$/p' cli.c |
    grep -o '\[-[a-z] [a-z]*\]' | sed 's/^\[-\(.\) \(.*\)\]$/\1 \2/')
[ -n "$valued" ] || bad "no option with a value found in cli.c"
while read -r c arg; do
	[ -n "$c" ] || continue
	has ".Op Fl $c Ar $arg"
	has ".It Fl $c Ar $arg"
done <<EOF
$valued
EOF


# Type labels: the second string of each entry in model.c's kinds[].
for t in $(sed -n 's/^.*\[IFL_KIND_[A-Z]*\] =.*"[a-z]*",[[:space:]]*"\([A-Za-z]*\)".*/\1/p' model.c); do
	checked=$((checked + 1))
	grep -Eq "^\\.Li $t( [,.])?\$" "$man" || bad "type $t not in iflist.8"
done

# Exit statuses: the values of IFL_EXIT_* in iflist.h.
for v in $(sed -n 's/^#define IFL_EXIT_[A-Z]*[[:space:]]*\([0-9]*\).*/\1/p' iflist.h); do
	has ".It $v"
done

# example N CASE: the Nth literal block, without its .Bd line, its
# command line and its .Ed, is the output of fixture case CASE without
# trailing blanks. Time lines are compared as "hh:mm:ss": a fixture's
# clock starts at 00:00:00.
example() {
	checked=$((checked + 1))
	ex=$(awk -v n="$1" '
	    /^\.Bd -literal/ { k++; inb = 1; first = 1; next }
	    /^\.Ed/ { inb = 0; next }
	    inb && k == n { if (first) first = 0; else print }' "$man" |
	    sed 's/^[0-9][0-9]:[0-9][0-9]:[0-9][0-9]$/hh:mm:ss/')
	want=$(sed -e 's/ *$//' \
	    -e 's/^[0-9][0-9]:[0-9][0-9]:[0-9][0-9]$/hh:mm:ss/' \
	    "tests/cases/$2")
	[ "$ex" = "$want" ] || bad "example $1 differs from tests/cases/$2"
}
example 1 router.out
example 2 opts/traffic.out
example 3 opts/watch_example.out

echo "man: $checked checks, $fail failed"
[ "$fail" -eq 0 ]
