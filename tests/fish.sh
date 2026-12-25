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
# Check iflist.fish against the program: each option letter of
# parse_opts() in cli.c is completed and no other. Where fish is
# installed, fish must read the file and complete command lines as
# expected, with iflist-fixture serving tests/cases/chain_first.in as the
# interfaces.
#
#   sh tests/fish.sh ./iflist-fixture

set -u

driver=${1:?usage: sh tests/fish.sh ./iflist-fixture}
file=iflist.fish
fail=0
lines=0
problem() {
	echo "FAIL fish: $*"
	fail=1
}
export LC_ALL=C

letters=$(awk '/^parse_opts\(/ { on = 1 } on && /^}/ { exit }
    on && /case .*:$/ { gsub(/[^A-Za-z]/, "", $2); print $2 }' cli.c |
    sort | tr -d '\n')
[ -n "$letters" ] || problem "no options read from cli.c"
have=$(sed -n 's/^complete -c iflist .*-s \([^ ]\) .*/\1/p' "$file" | sort |
    tr -d '\n')
[ "$letters" = "$have" ] ||
    problem "the options are \"$letters\", but $file completes \"$have\""

if ! command -v fish >/dev/null 2>&1; then
	[ "$fail" -eq 0 ] || exit 1
	echo "fish: ${#letters} options (no fish, so no completions were tried)"
	exit 0
fi

fish --no-execute "$file" || problem "fish cannot read $file"
if command -v fish_indent >/dev/null 2>&1; then
	fish_indent --check "$file" ||
	    problem "$file is not laid out as fish_indent lays it out"
fi

work=$(mktemp -d "${TMPDIR:-/tmp}/iflist-fish.XXXXXXXX") || exit 1
trap 'rm -rf "$work"' EXIT
mkdir "$work/bin" "$work/completions" "$work/none"
cp "$file" "$work/completions/"
# iflist, as iflist-fixture with the fixture's interfaces
fixture=$(cd tests/cases && pwd)/chain_first.in
drv=$(cd "$(dirname "$driver")" && pwd)/$(basename "$driver")
printf '#!/bin/sh\nexec "%s" "%s" -- "$@"\n' "$drv" "$fixture" \
    >"$work/bin/iflist"
chmod +x "$work/bin/iflist"

# completions LINE: what fish completes for LINE, with only this file's
# completions, one a line, with its description after a tab. fish sources
# the file: fish 4.2 does not autoload completions for complete -C in
# fish -c, as 4.9 does. fish_complete_path is an empty directory, so no
# installed copy is loaded beside it.
completions() {
	env PATH="$work/bin:$PATH" XDG_CONFIG_HOME="$work/config" \
	    XDG_DATA_HOME="$work/data" fish --no-config -c \
	    'set fish_complete_path $argv[1]; source $argv[3]; complete -C $argv[2]' \
	    "$work/none" "$1" "$work/completions/$file" 2>"$work/err"
	[ ! -s "$work/err" ] ||
	    problem "\"$1\": fish wrote errors: $(cat "$work/err")"
}

# expect LINE WORDS: the completions of LINE are WORDS, sorted, separated
# by spaces.
expect() {
	lines=$((lines + 1))
	got=$(completions "$1" | cut -f 1 | sort | tr '\n' ' ')
	got=${got% }
	[ "$got" = "$2" ] || problem "\"$1\" gives \"$got\", not \"$2\""
}

options=$(printf '%s' "$letters" | fold -w 1 | sed 's/^/-/' | sort |
    tr '\n' ' ')
options=${options% }
expect "iflist " "bridge0 carp0 em0 vlan5"
expect "iflist -" "$options"
expect "iflist -HH -" "$options"
expect "iflist -H " "bridge0 carp0 em0 vlan5"
expect "iflist em0 " "bridge0 carp0 vlan5"
expect "iflist em0 -" ""
expect "iflist -- -" ""
expect "iflist -r -i " "1 10 2 30 5 60"
expect "iflist -ri " "1 10 2 30 5 60"
expect "iflist -r -i 5 " "bridge0 carp0 em0 vlan5"
expect "iflist -r -i 5 -" "$options"
expect "iflist -ri5 " "bridge0 carp0 em0 vlan5"
expect "iflist -w -c " "10 3600 60"
expect "iflist -wc " "10 3600 60"
expect "iflist -w -c 3 " "bridge0 carp0 em0 vlan5"
expect "iflist -w -c 3 -" "$options"
expect "iflist -wc3 -i 2 " "bridge0 carp0 em0 vlan5"
expect "iflist -uc " "10 3600 60"
expect "iflist -u -c 3 " "bridge0 carp0 em0 vlan5"
completions "iflist " | grep -qx "carp0	Other 192.0.2.50" ||
    problem "carp0 does not have its type and address as the description"
completions "iflist " | grep -qx "em0	Ethernet" ||
    problem "em0 does not have its type as the description"

[ "$fail" -eq 0 ] || exit 1
echo "fish: ${#letters} options, $lines command lines"
