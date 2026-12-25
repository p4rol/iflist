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
# Run the libFuzzer target for a number of seconds (Linux, clang).
#
#   sh tests/fuzz/run.sh ./fuzz_fixture 60
#
# The corpus grows in fuzz-corpus/ (or $FUZZ_CORPUS) and is seeded from
# tests/cases. A failed check or a sanitiser error leaves the input in
# fuzz-crashes/; turn each one into a case in tests/cases.

set -u

bin=$1
secs=$2
corpus=${FUZZ_CORPUS:-fuzz-corpus}
mkdir -p "$corpus" fuzz-crashes || exit 1

"$bin" -max_total_time="$secs" -max_len=4096 -timeout=10 \
    -dict=tests/fuzz/fixture.dict -artifact_prefix=fuzz-crashes/ \
    -print_final_stats=1 "$corpus" tests/cases >fuzz.log 2>&1
rc=$?
grep -E '^(stat::number_of_executed_units|stat::peak_rss_mb|Done)' fuzz.log
echo "corpus: $(ls "$corpus" | wc -l | tr -d ' ') inputs in $corpus"
if [ "$rc" -ne 0 ]; then
	echo "fuzz: FAILED (exit $rc); see fuzz.log and fuzz-crashes/"
	grep -E 'check failed|ERROR|SUMMARY' fuzz.log | head -5
	exit 1
fi
echo "fuzz: no failures in ${secs}s"
