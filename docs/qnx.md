# carside on QNX 8.0

**None of this has run on QNX yet.** The programs in `qnx/` were written
from QNX's documentation on 2026-12-03, before the SDP was installed, and
type-checked off QNX against stand-in declarations (`qnx/stub`,
`scripts/qnx-typecheck.sh`). The first build with `qcc` will find what
the stand-ins could not.

## The programs

| Program | Source | Security type | Reaches |
|---|---|---|---|
| `carbus` | `qnx/carbus.c` | `carbus_t` | publishes `/dev/can0/rx0`, `/dev/carbus/clock` (one channel) and `/dev/can0/tx0` (another) |
| `carsim` | `qnx/carsim_main.c` | `carsim_t` | reads rx0 and the clock, writes tx0 |
| `carsided` | `qnx/carsided.c` | `carsided_t` | reads rx0 and the clock; publishes `/dev/carside/*` |
| `carside-act` | `qnx/carside_act.c` | `carside_act_t` | reads rx0, writes tx0, writes `/dev/carside/journal`; publishes the name `carside-act` |
| `carside-mcp` | `qnx/carside_mcp.c` | `carside_mcp_t` | reads and writes `/dev/carside/*`, sends to `carside-act`; never the bus |

`carbus` answers `CAN_DEVCTL_RX_FRAME_RAW_BLOCK` (a reader waiting for a
frame gets it the moment one comes: the reply is held, `_RESMGR_NOREPLY`,
and sent from the thread that has the frame), `_NOBLOCK`, and
`CAN_DEVCTL_TX_FRAME_RAW`. On a board with a CAN controller
(`can-mcp2515` on a Raspberry Pi 4) the other programs would open that
driver's `/dev/can0` instead: the profile's `qnx =` line.

`carsided`'s files, from a shell:

```
cat /dev/carside/status
cat /dev/carside/events
cat /dev/carside/logbook
```

A query is written to the file and its answer read back on the same open
file (`/dev/carside/signals`: a word; `/dev/carside/check`: a condition).

## What changed from the spec while writing them

- `carside-mcp` looks for new reports five times a second (it reads
  `/dev/carside/last`) instead of waiting with `ionotify()`: simpler, and
  cheap. ionotify is left for later.
- `carsided` is started again by a loop in `qnx/start.sh`, not by SLM.
- The three programs that need the car's time read it from carbus
  (`/dev/carbus/clock`), so a scenario's fast night is fast for all.
- The actuator writes each command to the logbook through
  `/dev/carside/journal`.

## Steps (the owner's first, then the build)

1. A QNX account, the QNX Everywhere licence (non-commercial), and in the
   QNX Software Center: SDP 8.0 and the QEMU quick-start image
   (`com.qnx.qnx800.quickstart.qemu`). QNX documents QEMU on an Ubuntu
   host; on Windows, VMware or VirtualBox images (also accepted by the
   hackathon), or QEMU in WSL with user-mode networking and ssh forwarded,
   as other entrants report.
2. Build, on Linux or Windows with the SDP's environment:

   ```
   source ~/qnx800/qnxsdp-env.sh      # qnxsdp-env.bat on Windows
   make                               # build/qnx-gcc_ntox86_64/
   ```

3. An image with a policy recorded: `mkqnximage --type=qemu --secpol=open`,
   copy `build/qnx-*/`, `profiles/`, `dbc/`, `scenarios/` and `data/` to
   `/data/carside/bin` and `/data/carside/share`, run `qnx/start.sh` (with
   `--secpol=open`, `on -T` gives the types), use the car, then take
   `/dev/secpolgenerate/policy`, add `qnx/secpol-carside.txt`, compile it
   (`secpolcompile`), and build again with `--secpol=secure --policy=FILE`.
4. On the target: `./carside-tests` (the same 14 unit tests), then
   `qnx/check-policy.sh`.
5. harness on the host:

   ```ini
   [car]
   command = ssh -p 2222 -o BatchMode=yes root@127.0.0.1 on -T carside_mcp_t /data/carside/bin/carside-mcp
   reads = hints
   ```

## Licence notes

No QNX binaries, images or headers go in this repository (QNX's licence);
`qnx/stub` holds declarations written for carside, not QNX's files. No
performance numbers of QNX are published.
