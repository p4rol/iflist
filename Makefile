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

# iflist builds with OpenBSD make, bmake and GNU make.
#
#   make              build iflist (OpenBSD only)
#   make test         run the fixture cases and the fuzz checks on them
#                     (any POSIX system)
#   make test-root    as root: create test interfaces and check them
#                     (OpenBSD test machine only)
#   make test-pledge  check unveil and pledge with ktrace (OpenBSD only)
#   make compare-v0   run iflist and v0.0.0 on this machine and compare
#                     (OpenBSD only)
#   make fuzz         fuzz for FUZZTIME seconds (clang with libFuzzer)
#   make analyze      clang static analyser; on OpenBSD ANALYZER=clang-22
#   make test-failalloc  fail each allocation in turn (any POSIX system)
#   make package-check   build iflist-VERSION.tgz and check it (OpenBSD);
#                     install it with: doas sh pkg/deploy.sh iflist-*.tgz

CC ?=		cc
CFLAGS ?=	-O2 -g
CWARN =		-Wall -Wextra -Wshadow -Wformat=2 -Wstrict-prototypes \
		-Wmissing-prototypes -Wpointer-arith -Wcast-qual
ALL_CFLAGS =	$(CFLAGS) $(CWARN) -I.

FUZZCC =	clang
FUZZTIME =	60
ANALYZER =	clang

# Package signing (README, "Build and install"): empty means unsigned.
PKG_KEY ?=
PKG_PUB ?=

PREFIX ?=	/usr/local
BINDIR =	$(PREFIX)/sbin
MANDIR =	$(PREFIX)/man/man8
# Where fish finds the completions of the programs it does not come with.
FISHDIR =	$(PREFIX)/share/fish/vendor_completions.d

PORTABLE =	model.o render.o cli.o
FUZZ_SRCS =	tests/fuzz/fuzz_fixture.c fixture.c model.c render.c cli.c

all: iflist

iflist: main.o collect.o $(PORTABLE)
	$(CC) $(LDFLAGS) -o $@ main.o collect.o $(PORTABLE)

iflist-fixture: tests/fixture_main.o fixture.o $(PORTABLE)
	$(CC) $(LDFLAGS) -o $@ tests/fixture_main.o fixture.o $(PORTABLE)

fuzz-replay: tests/fuzz/replay_main.o tests/fuzz/fuzz_fixture.o fixture.o \
    $(PORTABLE)
	$(CC) $(LDFLAGS) -o $@ tests/fuzz/replay_main.o \
	    tests/fuzz/fuzz_fixture.o fixture.o $(PORTABLE)

rates-test: tests/rates_test.o model.o
	$(CC) $(LDFLAGS) -o $@ tests/rates_test.o model.o

fuzz_fixture: $(FUZZ_SRCS) iflist.h
	$(FUZZCC) -g -O1 -fsanitize=fuzzer,address,undefined \
	    -fno-sanitize-recover=all $(CWARN) -I. -o $@ $(FUZZ_SRCS)

main.o: main.c iflist.h
	$(CC) $(ALL_CFLAGS) -c -o $@ main.c
collect.o: collect.c iflist.h
	$(CC) $(ALL_CFLAGS) -c -o $@ collect.c
model.o: model.c iflist.h
	$(CC) $(ALL_CFLAGS) -c -o $@ model.c
render.o: render.c iflist.h
	$(CC) $(ALL_CFLAGS) -c -o $@ render.c
cli.o: cli.c iflist.h
	$(CC) $(ALL_CFLAGS) -c -o $@ cli.c
fixture.o: fixture.c iflist.h
	$(CC) $(ALL_CFLAGS) -c -o $@ fixture.c
tests/fixture_main.o: tests/fixture_main.c iflist.h
	$(CC) $(ALL_CFLAGS) -c -o $@ tests/fixture_main.c
tests/rates_test.o: tests/rates_test.c iflist.h
	$(CC) $(ALL_CFLAGS) -c -o $@ tests/rates_test.c
tests/fuzz/fuzz_fixture.o: tests/fuzz/fuzz_fixture.c iflist.h
	$(CC) $(ALL_CFLAGS) -c -o $@ tests/fuzz/fuzz_fixture.c
tests/fuzz/replay_main.o: tests/fuzz/replay_main.c
	$(CC) $(ALL_CFLAGS) -c -o $@ tests/fuzz/replay_main.c

test: iflist-fixture fuzz-replay rates-test
	sh tests/run_cases.sh ./iflist-fixture tests/cases
	sh tests/run_cases_test.sh tests/run_cases.sh ./iflist-fixture
	./rates-test
	./fuzz-replay tests/cases/*.in
	sh tests/man.sh iflist.8
	sh tests/version.sh
	sh tests/fish.sh ./iflist-fixture
	sh tests/licence.sh .
	sh tests/screenshots.sh ./iflist-fixture tests/cases docs README.md

# The README's pictures, drawn from the fixture cases.
screenshots: iflist-fixture
	sh tests/screenshots.sh -w ./iflist-fixture tests/cases docs README.md

test-root: iflist
	sh tests/root/interfaces.sh ./iflist

test-pledge: iflist
	sh tests/pledge.sh ./iflist

compare-v0: iflist
	sh tests/compare_v0.sh ./iflist tests/baseline/list_interfaces-v0.0.0.c \
	    tests/baseline/v0-changes.sed

fuzz: fuzz_fixture
	sh tests/fuzz/run.sh ./fuzz_fixture $(FUZZTIME)

analyze:
	sh tests/analyze.sh $(ANALYZER)

# Allocation-failure build: every source sees tests/failalloc.h.
iflist-fixture-fa: tests/fixture_main.c fixture.c model.c render.c cli.c \
    tests/failalloc.c tests/failalloc.h iflist.h
	$(CC) $(ALL_CFLAGS) -include tests/failalloc.h $(LDFLAGS) -o $@ \
	    tests/fixture_main.c fixture.c model.c render.c cli.c \
	    tests/failalloc.c

test-failalloc: iflist-fixture-fa
	sh tests/failalloc.sh ./iflist-fixture-fa tests/cases

# OpenBSD package: iflist-VERSION.tgz, signed when PKG_KEY exists.
package: iflist
	sh pkg/build.sh ./iflist "$(PKG_KEY)"

package-check: package
	pub=; [ -n "$(PKG_PUB)" ] && [ -f "$(PKG_PUB)" ] && \
	    [ -n "$(PKG_KEY)" ] && [ -f "$(PKG_KEY)" ] && pub="$(PKG_PUB)"; \
	    sh tests/package.sh iflist-$$(./iflist -V | awk '{ print $$2 }').tgz \
	    ./iflist $$pub

install: iflist
	install -d $(DESTDIR)$(BINDIR) $(DESTDIR)$(MANDIR) $(DESTDIR)$(FISHDIR)
	install -m 555 iflist $(DESTDIR)$(BINDIR)/iflist
	install -m 444 iflist.8 $(DESTDIR)$(MANDIR)/iflist.8
	install -m 444 iflist.fish $(DESTDIR)$(FISHDIR)/iflist.fish

clean:
	rm -f iflist iflist-fixture iflist-fixture-fa fuzz-replay rates-test \
	    fuzz_fixture fuzz.log *.o tests/*.o tests/fuzz/*.o

.PHONY: all test test-root test-pledge compare-v0 fuzz analyze \
    test-failalloc package package-check install clean screenshots
