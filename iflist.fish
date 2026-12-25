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

# fish completions for iflist(8). The package puts this file in
# /usr/local/share/fish/vendor_completions.d, where fish finds the
# completions of the programs it does not come with.
#
# tests/fish.sh checks that each option of cli.c is here, and tries the
# completions with fish if it is installed.

# True while options can still come: iflist reads them up to "--" or the
# first word that does not start with "-", as cli.c does. The word after
# -c or -i (alone or last in a group, as in -ri) is its value, not the
# end.
function __iflist_options_allowed
    set -l words (commandline -xpc)
    set -e words[1]
    set -l value 0
    for word in $words
        if test $value = 1
            set value 0
            continue
        end
        test "$word" = --; and return 1
        string match -q -- '-*' $word; or return 1
        test "$word" = -; and return 1
        string match -q -r -- '^-[A-Za-z]*[ci]$' $word; and set value 1
    end
    return 0
end

# The interfaces iflist shows, one a line as "NAME<tab>TYPE ADDRESS",
# leaving out those already given. The table's first column is the name,
# its third the IPv4 address and its last the type; only Link-Speed holds
# a space.
function __iflist_interfaces
    set -l given (commandline -xpc)
    set -e given[1]
    for line in (command iflist -H 2>/dev/null)
        set -l f (string split -n ' ' -- $line)
        contains -- $f[1] $given; and continue
        set -l about $f[-1]
        test "$f[3]" != -; and set about "$about $f[3]"
        printf '%s\t%s\n' $f[1] "$about"
    end
end

complete -c iflist -f
complete -c iflist -n __iflist_options_allowed -s c -x -a '10 60 3600' \
    -d 'tables -u or -w prints before it stops'
complete -c iflist -n __iflist_options_allowed -s H -d 'leave out the header'
complete -c iflist -n __iflist_options_allowed -s h -d 'print the usage'
complete -c iflist -n __iflist_options_allowed -s i -x -a '1 2 5 10 30 60' \
    -d 'seconds between readings for -r, -u and -w'
complete -c iflist -n __iflist_options_allowed -s r -d 'print the traffic per second'
complete -c iflist -n __iflist_options_allowed -s u -d 'print the traffic every interval, in place'
complete -c iflist -n __iflist_options_allowed -s V -d 'print the version'
complete -c iflist -n __iflist_options_allowed -s w -d 'print the traffic every interval'
complete -c iflist -a '(__iflist_interfaces)'
