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
# Check that the version is the same everywhere it is written:
#   - IFLIST_VERSION in iflist.h;
#   - the newest section of CHANGELOG.md, unless it is "Unreleased";
#   - the expected output of "iflist -V" (tests/cases/opts/version.out).
#
#   sh tests/version.sh

set -u

fail=0
v=$(sed -n 's/^#define IFLIST_VERSION[[:space:]]*"\(.*\)"$/\1/p' iflist.h)
if [ -z "$v" ]; then
	echo "FAIL no IFLIST_VERSION in iflist.h"
	exit 1
fi

top=$(sed -n 's/^## \([^ ]*\).*/\1/p' CHANGELOG.md | head -n 1)
case $top in
Unreleased) ;;
"$v") ;;
*)
	echo "FAIL CHANGELOG.md's newest section is $top, iflist.h says $v"
	fail=1
	;;
esac

if [ "$(cat tests/cases/opts/version.out)" != "iflist $v" ]; then
	echo "FAIL tests/cases/opts/version.out is not \"iflist $v\""
	fail=1
fi

[ "$fail" -eq 0 ] && echo "version: $v (CHANGELOG: $top)"
exit "$fail"
