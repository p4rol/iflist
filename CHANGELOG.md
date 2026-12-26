# Changelog

Each fix names the test that fails without it.

## 0.10.2 (2026-12-26)

### Added

- Pictures in the README of `iflist` and `iflist -r pppoe0 em0`, drawn as
  SVG from the made-up router of the test cases by `make screenshots`;
  the tables stay under them as text. Test: `tests/screenshots.sh` in
  `make test` draws them again and fails when a picture, or the README's
  text of it, differs from the program's output.

### Fixed

- `make test` on a machine with one CPU: after many fixture runs
  `run_cases.sh` waited the whole 10-second limit, although the run had
  ended (ksh took the watchdog's TERM just before it waited), so the
  cases would take hours. OpenBSD's timeout(1), tried first, does the
  same now and then (a child that exits at once). Now `iflist-fixture
  -t seconds` sets an alarm and SIGALRM kills a run that takes longer,
  so no second process times it; `IFLIST_CASE_LIMIT` sets the limit.
  Results were never wrong. Test: `tests/run_cases_test.sh` (600
  instant runs with every CPU busy: no wait for the limit; a driver that
  hangs until its alarm is reported as killed; `iflist-fixture -t 1` on a
  FIFO nobody writes dies of SIGALRM after a second).

## 0.10.1 (2026-12-25)

### Added

- SECURITY.md: how to report a security problem privately. The README
  says where to report bugs and which OpenBSD release iflist is tested on.

### Changed

- The example router in the README, the manual and the test cases is a
  made-up one: PPPoE over vlan100 on ix0, the LAN on em0. Only names and
  row order change in the expected outputs (em0 now sorts before enc0).

## 0.10.0 (2026-12-24)

### Added

- iflist is free software under the ISC licence: `LICENSE`, and the same
  notice at the top of each source file, script, the manual and the
  Makefile. The manual has an AUTHORS section. Test: `tests/licence.sh`
  in `make test` (fails on 0.9.0: no `LICENSE`).

### Changed

- The package is unsigned unless `PKG_KEY` names a secret key; there is
  no default key any more. `PKG_PUB` makes `make package-check` verify
  the signature, and is used only when both keys are given and exist.
  Test: `make package-check` with and without the keys.
- The docs and tests name no host: the speed fixture's interfaces are
  `sp00` to `sp12`.

## 0.9.0 (2026-12-23)

### Added

- `-u` is `-w` with each table written over the one before instead of
  under it, when the output is a terminal; to a file or
  a pipe it prints exactly what `-w` prints. It moves the cursor
  back up over the table before with ANSI codes, clears the rest of
  each line and, after the table, the rest of the screen: no curses, no
  flicker, no alternate screen, and the pledge is still
  `"stdio route"`. Whether the output is a terminal is asked once,
  before pledge, and only with `-u`. A table taller than the window is
  a caveat. Fixtures take `terminal` (standard output is a
  terminal). Tests: `opts/inplace*` (tables that lose a row, gain a
  wider Type and get shorter lines; `-uH`; a name; `-u` to a pipe is
  `-w`; `-w` on a terminal still scrolls; `-r -u -i 2`),
  `err_terminal_*`, `tests/pledge.sh` (`-u -c 2`: one fcntl, F_ISATTY, before
  the kernel is read, nothing more after pledge), `tests/man.sh` and
  `tests/fish.sh` (`-u`); the fuzzer checks the line count the renderer
  returns.

## 0.8.0 (2026-12-23)

### Changed

- `-w` shows an interface made while it runs, such as the tap
  interface of a VM that starts, from the next table on, with "-" for
  its first interval (until now it was not shown at all).
  Without the ioctls of the first reading its Type comes from its
  interface type and its Link-Speed from what it reports: a new VLAN is
  listed on its own, a new PPPoE interface shows as PPP. An interface of
  the first reading keeps that reading's facts, also when it is
  destroyed and made again. The pledge is still `"stdio route"`. Tests:
  `opts/watch_new_kinds` (a new VLAN, PPP, tap, WireGuard and network
  card, and a tap made again under the same name), `opts/watch_new_named`
  (a new interface is outside a named group), `opts/watch*` (new0 now
  shown), `rates-test` (`ifl_refresh` adds the new interfaces); the
  fuzzer checks that each new interface is added as the reading has it.

## 0.7.0 (2026-12-23)

### Added

- `-w` prints the traffic view every interval (1 second, or `-i`), each
  table under the one before, after a blank line and a line with the
  local time, until it is interrupted; `-c count` stops after count
  tables (1 to 1000000000; only with `-w`). Each reading ends one
  interval and starts the next, so the intervals join up and every
  packet is counted in exactly one table. Only `getifaddrs` is
  repeated, after `pledge("stdio route")`: Admin, Link and the counters
  come from each reading, Link-Speed, Type and parents from the first.
  An interface destroyed while `-w` runs drops out of the next table;
  one made while it runs is not shown; a named interface that does not
  exist stops `-w` before the first table (exit 3). The rate columns
  are at least 9 characters wide, so the tables line up. Tests:
  `opts/watch*` (three intervals of 1, 2 and 0.5 seconds with
  different traffic in each, `-c 2`, `-wH`, `-Hwc1`, names, a destroyed
  and a new interface, a missing name, `-w -r -i 5`), `opts/c_*`
  (without `-w`, 0, a word, too large, the largest, no value),
  `rates-test` (`ifl_refresh`, and joined intervals that add up to the
  first and last readings), `tests/pledge.sh` (`-w -c 2`: pledge, then
  only a sleep, a sysctl and a write for each table), `tests/man.sh`
  (`-w`, `-c count`, the `-w` example), `tests/fish.sh` (`-c` and its
  values, `-w`), `tests/failalloc.sh` (now also the `-r` and `-w` option
  cases); the fuzzer checks each later reading refreshed into the first,
  and that each row's rates are the interface's own.
- Fixtures take any number of readings: `reading [SECONDS]` starts the
  next one, SECONDS after the one before (default: `elapsed`, or 1).
  Tests: `err_reading_extra` (`reading 2 seconds`), `err_reading_zero`,
  `opts/r_three_readings` (`-r` compares the last two).

### Fixed

- `tests/man.sh` checked only the last option with a value in the usage
  line; it now checks each one. Test: with the old `tests/man.sh`, an
  `iflist.8` that does not describe `-c count` passes.

## 0.6.0 (2026-12-23)

### Added

- `-r` prints the traffic view: Interface, Link-Speed, Admin, Link,
  In-Pkt/s, Out-Pkt/s, In-Rate, Out-Rate and Type, the rates
  right-aligned, from two readings of the kernel one second apart.
  `-i seconds` sets the time between them (1 to 60; only with `-r`).
  Both readings come before `pledge("stdio")`. Tests: `opts/traffic*`
  (the view, `-H`, a name, `-i 5`, `-ri5`, `-i 60`, one reading, no
  counters, each "-"), `opts/i_*` (without `-r`, 0, 61, a word, a sign,
  a huge number, no value), `tests/pledge.sh` (a run with `-r`), the
  root test (ARP requests out of vlan90 and vether90 during the
  interval), `tests/man.sh` (the new columns, `-i seconds`, the traffic
  example), `tests/fish.sh` (`-r`, `-i` and its values); the fuzzer
  checks the traffic view's lines.

- iflist reads each interface's packet and byte counters, in and out,
  from `if_data`, for the traffic rates to come; the table does not
  change yet. Fixtures take them with `counters IPKTS OPKTS IBYTES
  OBYTES`. Tests: `counters` (the same table as without the counters),
  `err_counters_*` and `err_repeated_counters` (a missing, extra,
  signed, non-numeric or too large value, and a repeat).
- Traffic rates between two readings (not shown until `-r`): packets
  per second (`1020`, `12.3k`) and bits per second (`9.8 Mbps`), in and
  out; `-` for an interface that was made between the readings, has no
  counters, or whose counters went down. Fixtures take a second reading
  after `reading`, `elapsed SECONDS` apart. Tests: `tests/rates_test.c`
  (57 checks, in `make test`), `two_readings`, `elapsed_max`,
  `err_elapsed_*`, `err_reading_*`; the fuzzer checks the rates.

### Removed

- `-j` and the JSON output. Nothing used it; it had come with the
  options in 0.3.0 as a usual feature, not for a known need. `-j` is now
  an unknown option (exit 2). Test: `opts/j_removed`. The case
  `json_escape` is now `nonascii` (the table's "?" for bytes outside
  printable ASCII); `opts/grouped` groups `-HH`.

### Changed

- The package description names the Admin and Link columns in place of
  the old status.

## 0.5.0 (2026-12-04)

### Added

- Completions for the fish shell, `iflist.fish`: the options, while
  options can still come, and the names of the interfaces that iflist
  shows, with the type and IPv4 address of each, leaving out the names
  already given. The package, `make install` and `pkg/deploy.sh` put it
  in `/usr/local/share/fish/vendor_completions.d`, where fish finds it.
  Tests: `tests/fish.sh` (in `make test`) fails when an option of
  `parse_opts()` in `cli.c` is not completed; with fish installed, it
  also checks the file with `fish --no-execute` and `fish_indent
  --check`, and completes 7 command lines with `iflist-fixture` serving
  `tests/cases/chain_first.in`. `tests/package.sh` checks that the
  package holds the file, unchanged.

## 0.4.0 (2026-11-16)

### Changed

- The Status column is now Admin and shows only what the administrator
  set: `up` or `down` (IFF_UP). The link state has its own Link column
  next to it: `up`, `down`, or `-` when the interface reports none. Up to
  0.3.0 Status showed "no link" in place of "up" for an interface whose
  link was down, which mixed the two. JSON: `status` is replaced by
  `admin` and `link`. Tests: `status`, `router` (now with the router's
  link states), the option cases; `make test-root` expects Admin up and
  Link down for pppoe90 (0.3.0 shows "no link") and Admin down after
  `ifconfig vlan90 down`. `make compare-v0` now compares fields, leaving
  out the Link column.

### Added

- An OpenBSD package: `make package-check` builds iflist-VERSION.tgz with
  pkg_create, signs it with pkg_sign and checks it (`tests/package.sh`:
  contents, no dependencies, the packaged program's version and a run,
  the manual, the signature); `pkg/deploy.sh` installs it with pkg_add in
  place of any installed iflist and checks the result. 0.3.0 is
  installed this way on the router.

## 0.3.0 (2026-11-16)

### Added

- Options: `-H` (no header), `-j` (JSON, one object per interface with
  typed values), `-h` (usage), `-V` (version), and interface names to
  show only their groups. Exit status 2 for a usage error and 3 when a
  named interface does not exist. Tests: `tests/cases/opts` (15 cases),
  `json_escape`; the fuzzer checks the JSON and the selection.
- iflist restricts itself: `unveil(NULL, NULL)` before reading the
  kernel, `pledge("stdio")` before building and printing the table.
  Test: `make test-pledge` (ktrace); the previous version makes neither
  call.

### Changed

- New manual page in mdoc(7), describing every column, option, JSON
  member and exit status. The old one claimed Linux support and left out
  the Link-Speed and Type columns. Test: `tests/man.sh` (in `make test`).
- The table shows bytes outside printable ASCII as "?", so a name cannot
  send control sequences to the terminal. Test: `json_escape`.

## 0.2.0 (2026-11-16)

### Added

- `tests/check.sh` runs every check the host can run, one line each, in
  place of CI.
- `make test-failalloc` fails each allocation in turn on every fixture
  case and checks for a clean "out of memory" exit with no crash or
  leak. This is the test for the allocation checks added in 0.1.0.
- `make analyze` runs clang's static analyser on all sources and fails
  on any warning (on OpenBSD with the llvm package's clang).
- Fuzzing: `make fuzz` (clang with libFuzzer) runs fixture text through
  the reader, the model and the table, and checks that every line has
  the same length, every interface has one row, each group is contiguous
  with children before parents, and the reversed input gives the same
  table. `make test` runs the same checks on every fixture case, also on
  OpenBSD. Test: `name_ties` (em0 and em00 must keep their order), from
  an input the fuzzer found when the name tie-break was removed.

## 0.1.0 (2026-11-16)

The bugs found in v0.0.0, each with its test.

### Fixed

- Interfaces in parent chains are listed in a fixed order: each chain is a
  group (child before parent), groups in name order, then the interfaces
  with no chain. v0.0.0's sort rules contradicted each other when there
  were two unrelated chains, such as pppoe0 on em0 and vlan10 on em1, so
  the order depended on `qsort` and on the order of the input.
  Tests: `two_chains`, and `run_cases.sh` now checks every case in every
  rotation of its records, forwards and reversed.
- A parent cycle no longer makes iflist loop forever; the link that
  would close the cycle is not made, and an interface that names itself
  as parent gets none. The kernel cannot build a cycle, but test input
  can. Tests: `parent_cycle`, `self_parent`; `run_cases.sh` kills a run
  after 10 seconds.
- The MAC column is wide enough for the parent names it shows for VLAN
  and PPPoE interfaces; v0.0.0 measured only the MAC addresses, so a
  parent name longer than 11 characters with no MAC address in the table
  pushed the rest of its row out of line. Tests: `missing_pppoe_parent`, and
  `run_cases.sh` checks that every line of a table has the same length.
- Network size is right for every netmask: /0 is 4294967296 and /1 is
  2147483648 (v0.0.0's `1 << 32` and `1 << 31` on an int were undefined).
  A mask whose one bits are not contiguous is shown in dotted form, such
  as 255.0.255.0, with 2 to the number of zero bits as its size; v0.0.0
  counted only the leading ones. Test: `netmasks` (UBSan on Linux).
- The link-level address is read with its real length. v0.0.0 printed
  six bytes whatever the length, reading past the empty addresses of lo0,
  enc0 and pflog0. Only a 6-byte address is shown; other lengths print
  "-". Tests: `lladdr_lengths`, `err_long_lladdr` (the model side); the
  read itself happens in `collect.c`, checked with `compare-v0` on the
  router (still "-" for those interfaces).
- The Type column comes from the kernel, not from the interface name:
  an interface that answers SIOCGETVLAN is a VLAN, one that answers
  PPPOEGETPARMS is PPPoE, and the rest are labelled by `ifi_type` (and
  802.11 media for wireless). v0.0.0 guessed from the name, so vether,
  vio, iwm and lo1 were "Other", and service VLANs (svlan) got no parent.
  New labels: Wireless, PPP, pfsync, Bridge, CARP, Tunnel, WireGuard.
  Tests: `types`, `svlan`, `err_unknown_kind`; `make test-root` expects
  "Ethernet" for vether90 (the previous version shows "Other").
- Link speed covers every rate the kernel knows: the active media's rate
  from the kernel's media table, or `ifi_baudrate` for an interface
  without media. v0.0.0 knew only 10, 100 and 1000 Mbps, so a 2.5 Gbps
  igc port showed "-". Speeds are shown as "100 Mbps", "1 Gbps",
  "2.5 Gbps" (so "1000 Mbps" is now "1 Gbps"). Tests: `speeds`,
  `err_bad_baudrate`, `err_big_baudrate`; the fixture `speed` text is
  now `baudrate` in bits per second.
- Status shows "no link" for an interface that is up but whose link the
  kernel reports down: no cable, no carrier, no PPPoE session. v0.0.0
  showed only the up flag. Tests: `status`, `err_bad_link`;
  `make test-root` brings up pppoe90 without a peer and expects
  "no link" (the previous version shows "up").
- A VLAN or PPPoE parent missing from the interface list no longer
  crashes iflist; it gets a row with "-" in every field.
  Tests: `missing_vlan_parent`, `missing_pppoe_parent`.

### Changed

- Interfaces are ordered by driver and then unit number, so em2 comes
  before em10 and vether9 before vether10; groups follow the same order.
  v0.0.0 compared names as text. Test: `units` (and `netmasks`, whose
  vether10 and vether11 now follow vether9).
- The parent of a PPPoE interface comes from the PPPOEGETPARMS ioctl.
  v0.0.0 ran `ifconfig pppoeN` through a shell and searched its output
  for "dev:", so iflist depended on PATH and on ifconfig's wording.
  Test: `make test-root` (as root on a test machine) creates vether90,
  vlan90 and pppoe90 and runs iflist with an empty PATH; the previous
  version loses the PPPoE parent there. The fixture keyword `ifconfig` is
  replaced by `pppoe-parent`.

- `list_interfaces.c` is now `iflist`: `collect.c` reads the kernel,
  `model.c` and `render.c` make no system calls and are tested with
  fixtures (`make test`). `make compare-v0` compares the table with
  v0.0.0 on a real system.
- The fixture reader rejects a repeated interface name.
  Test: `err_repeated_iface`.
