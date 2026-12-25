# Security

## Reporting a problem

Please report a security problem privately: on GitHub, open the
repository's Security tab and choose "Report a vulnerability". Do not
open a public issue for it. Say which version you used (`iflist -V`), what
you did, and what happened.

## Supported versions

Only the latest release gets security fixes.

## What iflist can do

iflist needs no privileges. Before it reads anything it hides the whole
filesystem with unveil(2). Once it has read the kernel it calls pledge(2)
with only `"stdio"`, or `"stdio route"` with `-w` and `-u`, which go on
reading the counters. It never changes an interface.
