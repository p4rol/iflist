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
# Check the package built by pkg/build.sh (OpenBSD): its name and
# version, exactly the program, the manual page and the fish completions,
# no dependencies, the packaged program is this build and runs, the manual
# is iflist.8, the completions iflist.fish, and the signature verifies
# when a public key is given.
#
#   sh tests/package.sh iflist-VERSION.tgz ./iflist [PUBLIC-KEY]

set -eu

package=${1:?usage: tests/package.sh PACKAGE PROGRAM [PUBLIC-KEY]}
prog=${2:?usage: tests/package.sh PACKAGE PROGRAM [PUBLIC-KEY]}
pub=${3-}
work=$(mktemp -d "${TMPDIR:-/tmp}/iflist-package-test.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
fail=0
problem() {
	echo "package check failed: $*" >&2
	fail=1
}

tar -xzf "$package" -C "$work"
contents=$work/+CONTENTS
[ -f "$contents" ] || { problem "no +CONTENTS"; exit 1; }
version=$("$prog" -V | awk '{ print $2 }')

for line in "@name iflist-$version" "@cwd /usr/local" "@bin sbin/iflist" \
    "@man man/man8/iflist.8"; do
	grep -qxF "$line" "$contents" || problem "missing: $line"
done
grep -q '^@depend ' "$contents" && problem "unexpected dependency"
files=$(grep -E '^@(file|bin|man|rcscript|lib|shell|so|info) ' "$contents" |
    awk '{ print $2 }' | sort | tr '\n' ' ')
[ "$files" = "man/man8/iflist.8 sbin/iflist " ] ||
    problem "unexpected files: $files"

if [ -x "$work/sbin/iflist" ]; then
	[ "$("$work/sbin/iflist" -V)" = "iflist $version" ] ||
	    problem "packaged program is not $version"
	"$work/sbin/iflist" -H >/dev/null || problem "packaged program fails"
else
	problem "sbin/iflist not in the archive or not executable"
fi
cmp -s "$work/man/man8/iflist.8" iflist.8 ||
    problem "packaged manual differs from iflist.8"
fish=share/fish/vendor_completions.d/iflist.fish
grep -qxF "$fish" "$contents" || problem "missing: $fish"
cmp -s "$work/$fish" iflist.fish ||
    problem "packaged fish completions differ from iflist.fish"

if [ -n "$pub" ]; then
	signify -qVz -p "$pub" -x "$package" -m /dev/null ||
	    problem "signature does not verify with $pub"
fi
[ "$fail" -eq 0 ] || exit 1
echo "package: $(basename "$package"): program $version, manual," \
    "fish completions, no dependencies${pub:+, signature}"
