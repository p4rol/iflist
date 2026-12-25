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
# Check that every source file starts with the notice in LICENSE: C
# sources and headers, shell and sed scripts, fish completions, the
# manual and the Makefile. The fixture cases in tests/cases are data, and
# LICENSE covers them and the Markdown files.
#
#   sh tests/licence.sh [DIRECTORY]

set -u

dir=${1:-.}
fail=0
checked=0

# norm: the text without comment marks, on one line, blanks squeezed.
norm() {
	awk '
	/^#!/ { next }
	{
		sub(/^\.\\" ?/, "")
		sub(/^\/\*$/, "")
		sub(/^ \*\/$/, "")
		sub(/^ \* ?/, "")
		sub(/^ \*$/, "")
		sub(/^# ?/, "")
		printf "%s ", $0
	}' | tr -s ' \t' '  '
}

if [ ! -f "$dir/LICENSE" ]; then
	echo "FAIL no LICENSE in $dir"
	exit 1
fi
want=$(norm <"$dir/LICENSE")

list=$(find "$dir" -type f \( -name '*.[ch]' -o -name '*.sh' \
    -o -name '*.sed' -o -name '*.fish' -o -name '*.8' -o -name Makefile \) \
    ! -path "$dir/tests/cases/*" | sort)
for f in $list; do
	checked=$((checked + 1))
	got=$(head -n 24 "$f" | norm)
	case $got in
	*"$want"*) ;;
	*) echo "FAIL ${f#"$dir"/} does not start with the notice in LICENSE"
	   fail=$((fail + 1)) ;;
	esac
done

if [ "$checked" -eq 0 ]; then
	echo "FAIL no source files under $dir"
	exit 1
fi
if [ "$fail" -ne 0 ]; then
	echo "licence: $fail of $checked files without the notice"
	exit 1
fi
echo "licence: $checked files carry the notice in LICENSE"
