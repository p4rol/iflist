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

# Intended differences from v0.0.0's table, applied by tests/compare_v0.sh
# to v0.0.0's fields ("field|field|...", column widths removed) before it
# compares them with iflist's. One line per change, with the change that
# made it. iflist's Link column, which v0.0.0 did not have, is left out.

# Speeds are formatted from bits per second.
s/|1000 Mbps|/|1 Gbps|/g

# 0.4.0: Status is called Admin; its values (IFF_UP) are the same.
s/|Status|/|Admin|/

# The type comes from the kernel (ifi_type), not from the name.
# v0.0.0's name guess calls veb (IFT_BRIDGE), vport and tap (IFT_ETHER)
# interfaces "Other".
s/^\(veb[0-9]*|.*\)|Other$/\1|Bridge/
s/^\(vport[0-9]*|.*\)|Other$/\1|Ethernet/
s/^\(tap[0-9]*|.*\)|Other$/\1|Ethernet/
