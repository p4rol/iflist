# iflist

List the network interfaces of an OpenBSD system in one table: MAC
address, first IPv4 address, netmask and network size, link speed,
administrative state (Admin), link state (Link) and type. VLAN and
PPPoE interfaces show their parent and are listed next to it.

![iflist on a router: pppoe0 on vlan100 on ix0, the LAN on em0, then enc0, lo0 and pflog0](docs/iflist.svg)

<details>
<summary>The same table as text</summary>

```
Interface MAC-Address       IPv4-Address  Netmask Network-Size Link-Speed Admin Link Type
--------- ----------------- ------------- ------- ------------ ---------- ----- ---- --------
pppoe0    vlan100           203.0.113.200 /32     1            -          up    up   PPPoE
vlan100   ix0               -             -       -            -          up    up   VLAN
ix0       02:00:00:00:00:01 -             -       -            1 Gbps     up    up   Ethernet
em0       02:00:00:00:00:02 192.168.10.1  /24     256          1 Gbps     up    up   Ethernet
enc0      -                 -             -       -            -          down  up   enc
lo0       -                 127.0.0.1     /8      16777216     -          up    -    Loopback
pflog0    -                 -             -       -            -          up    -    pflog
```

</details>

The pictures and tables in this README are drawn from the test cases: the
router is made up.

## Usage

Admin is what the administrator set with `ifconfig ... up` or `down`.
Link is what the kernel reports of the link: `down` for no cable, no
carrier or no PPPoE session, `-` when the interface reports nothing.

```
iflist [-HhruVw] [-c count] [-i seconds] [interface ...]
```

- `-H` leaves out the header.
- `-r` reads the interfaces twice, a second apart, and prints the
  traffic per second instead of the addresses:

  ![iflist -r pppoe0 em0: packets and bits per second in and out of pppoe0,
  vlan100, ix0 and em0](docs/iflist-traffic.svg)

  <details>
  <summary>The same table as text</summary>

  ```
  Interface Link-Speed Admin Link In-Pkt/s Out-Pkt/s   In-Rate Out-Rate Type
  --------- ---------- ----- ---- -------- --------- --------- -------- --------
  pppoe0    -          up    up       1020       712  9.8 Mbps 1.2 Mbps PPPoE
  vlan100   -          up    up       1023       715 10.1 Mbps 1.3 Mbps VLAN
  ix0       1 Gbps     up    up       1025       716 10.2 Mbps 1.3 Mbps Ethernet
  em0       1 Gbps     up    up        731      1015  1.4 Mbps 9.9 Mbps Ethernet
  ```

  </details>

- `-w` goes on: a traffic table every second, each under the one before
  and after a line with the time, until Ctrl-C. Each reading ends one
  interval and starts the next, so every packet is counted in exactly
  one table and the tables add up. `-c count` stops after count tables.
- `-u` is `-w` with each table written over the one before, on a
  terminal.
- `-i seconds` (with `-r`, `-u` or `-w`) sets the time between
  readings: 1 to 60 seconds, 1 by default.
- Interface names show only those interfaces and their groups:
  `iflist pppoe0` shows pppoe0, vlan100 and ix0.
- Exit status: 0; 1 on a system error; 2 on a usage error; 3 when a
  named interface does not exist.

## Build and install

```
make                       # iflist (OpenBSD)
make package-check         # iflist-VERSION.tgz, built and checked
doas sh pkg/deploy.sh iflist-VERSION.tgz   # pkg_add it, replacing any
                                           # installed iflist
```

iflist needs OpenBSD and nothing outside the base system; it is tested
on OpenBSD 8.0.

The package is unsigned unless `PKG_KEY` names a signify(1) secret key
of your own, for example `make package-check PKG_KEY=~/keys/my-pkg.sec
PKG_PUB=/etc/signify/my-pkg.pub`; `PKG_PUB` makes the check verify the
signature too. `pkg_add` accepts a signed package when the public key is
in `/etc/signify`, and an unsigned one only with `-D unsigned`
(`pkg/deploy.sh` asks for `IFLIST_UNSIGNED=1`). Remove it with
`doas pkg_delete iflist`. `make install` copies the program, manual and
fish completions into `/usr/local` without a package.

The package also puts completions for the fish shell in
`/usr/local/share/fish/vendor_completions.d`. In fish, Tab then completes
the options and the names of the interfaces, with the type and address of
each.

## Test

```
make test       # fixture cases, fuzz checks and fish completions; any
                # POSIX system (fish completions are tried only with fish)
make fuzz       # fuzz for 60 s (clang with libFuzzer, e.g. Linux)
make compare-v0 # compare with v0.0.0 on this machine (OpenBSD)
make screenshots    # draw the README's pictures again from the test
                    # cases (make test checks they are current)
doas make test-root  # create test interfaces and check them (OpenBSD
                     # test machine, not a router)
```

`sh tests/check.sh` runs every check the host can run, one line each:
on Linux the sanitiser builds, allocation-failure tests, the analyser and
a minute of fuzzing; on OpenBSD the same with `MALLOC_OPTIONS=S`
(`COMPARE_V0=1` and `ROOT=1` add the comparison and the root test).

`collect.c` reads the kernel and is OpenBSD only. `model.c` and
`render.c` make no system calls, so `make test` feeds them interface
records from text files in `tests/cases` instead (format in `fixture.c`).

iflist started as `list_interfaces.c` in a private collection of
scripts.

## Bugs

Report bugs in [GitHub Issues](https://github.com/p4rol/iflist/issues).
Report security problems privately, as [SECURITY.md](SECURITY.md) describes.

## Licence

iflist is free software under the ISC licence, the licence OpenBSD
prefers for new code: see [LICENSE](LICENSE). Each source file carries
the same notice, and `make test` checks that it does.
