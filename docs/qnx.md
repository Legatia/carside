# carside on QNX 8.0

**Built and run on QNX 8.0** (SDP 8.0, `qcc -Vgcc_ntox86_64`, 12.2.0;
target x86_64 in QEMU, images made by the SDP's `mkqnximage`), on
2026-12-14. The programs in `qnx/` had been written from QNX's
documentation before the SDP was installed; "What the first build and
run changed" below is what that cost.

What ran on the target:

- `carside-tests`: the same 14 unit tests as off QNX, 0 failed.
- `qnx/start.sh`: the four programs, each under its security type, and
  `cat /dev/carside/status`.
- `carside-mcp` over ssh, under `carside_mcp_t`: the reads, a standing
  order that reported, the acts done when parked and refused when the
  car moved, the logbook.
- `qnx/check-policy.sh` on an image built with `--secpol=secure`: 7
  checks, all ok.
- harness on the host, with the `[car]` section below: `harness mcp
  list` starts the server over ssh and shows its 12 tools, 6 of them
  reads.

## The programs

| Program | Source | Security type | Reaches |
|---|---|---|---|
| `carbus` | `qnx/carbus.c` | `carbus_t` | publishes `/dev/can0/rx0`, `/dev/carbus/clock` and `/dev/can0/tx0` |
| `carsim` | `qnx/carsim_main.c` | `carsim_t` | connects to `carbus_t` |
| `carsided` | `qnx/carsided.c` | `carsided_t` | connects to `carbus_t`; publishes `/dev/carside/*` |
| `carside-act` | `qnx/carside_act.c` | `carside_act_t` | connects to `carbus_t` and `carsided_t` (the journal); publishes the name `carside-act` |
| `carside-mcp` | `qnx/carside_mcp.c` | `carside_mcp_t` | connects to `carsided_t` and `carside_act_t`; never the bus |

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

## What the first build and run changed

- Five compile errors, none in the design: the devctl reply is `struct
  _io_devctl_reply` (there is no `io_devctl_reply_t`); with
  `IOFUNC_OCB_T` set to our own structure, the library's own functions
  still take its `iofunc_ocb_t` (`&ocb->hdr`); and three of our names
  were QNX's already (`signal` through `<stdlib.h>`, `conj` as a
  compiler built-in, `mount` through `<sys/iomsg.h>`).
- The policy. We had written rules that gave each *channel* of the bus
  its own type, so that one process could read the bus and not write
  it. QNX 8.0 has no such thing: a process may connect to a server when
  its type holds the ability `channel_connect` for the server's
  *process* type. `secpolgenerate` showed it at once (`channel_connect:
  carbus_t`). The policy is now drawn around processes, and what it
  enforces is the part that matters most: the agent's program cannot
  connect to the bus at all. "carsided reads the bus and does not write
  it" is no longer a policy rule; carsided has no code that writes, and
  the next step would be the bus's tx side in a process of its own.
- Everything else ran as written: the resource managers, the held reply
  to a blocked reader, the name server, `on -T`, the 14 tests.

## Steps

1. The QNX Everywhere licence (non-commercial) and, from the QNX
   Software Center, SDP 8.0. Nothing more is needed for the image: the
   SDP's `mkqnximage` builds it. QEMU is installed separately (here QEMU
   11.1 for Windows; `mkqnximage --run` does not set up networking on a
   Windows host, so QEMU is started by hand, below).
2. Build, with the SDP's environment:

   ```
   source ~/qnx800/qnxsdp-env.sh      # qnxsdp-env.bat on Windows
   make                               # build/qnx-gcc_ntox86_64/
   ```

3. An image, and QEMU with ssh forwarded to port 2222:

   ```
   mkdir vm && cd vm
   mkqnximage --noprompt --type=qemu --arch=x86_64 --ssh-ident=$HOME/.ssh/id_ed25519.pub --data-size=200
   qemu-system-x86_64 -smp 2 -cpu max -m 1G \
     -drive file=output/disk-qemu.vmdk,if=ide,id=drv0 -kernel output/ifs.bin \
     -netdev user,id=net0,hostfwd=tcp:127.0.0.1:2222-:22 -device virtio-net-pci,netdev=net0 \
     -device virtio-rng-pci -display none -serial file:output/qemu.out
   ```

   (On Windows, run `mkqnximage` from `cmd` after `qnxsdp-env.bat`, so
   that the SDP's own `bash` runs it, and give its standard input
   `nul`.)
4. Copy carside to the target and run it:

   ```
   ssh -p 2222 root@127.0.0.1 'mkdir -p /data/carside/bin /data/carside/share/build'
   tar cf - -C build/qnx-gcc_ntox86_64 . | ssh -p 2222 root@127.0.0.1 'cd /data/carside/bin && tar xf - && chmod +x *'
   tar cf - profiles scenarios dbc data | ssh -p 2222 root@127.0.0.1 'cd /data/carside/share && tar xf -'
   # on the target:
   cd /data/carside/share && /data/carside/bin/carside-tests     # 14 tests, 0 failed
   ```

   Without a policy the programs start plainly (`carbus PROFILE
   SCENARIO &` and so on, as in `qnx/start.sh` without `on -T`).
5. The policy. Build a second image with `--secpol=open`, copy carside
   in, run `sh qnx/start.sh` (now `on -T` gives the types) and use the
   car; `cat /dev/secpolgenerate/policy` is then a policy for everything
   that ran. Take out what it recorded for carside's types, add
   `qnx/secpol-carside.txt`, and build a third image with
   `--secpol=secure --policy=FILE` (`mkqnximage` compiles it with
   `secpolcompile`). On that image:

   ```
   (sh /data/carside/start.sh >/data/carside/start.log 2>&1 </dev/null &)
   sh /data/carside/check-policy.sh
   ok 1 - carside-mcp's type may read the car's side
   ok 2 - carside-mcp's type may not open the bus to read
   ok 3 - carside-mcp's type may not open the bus to write
   ok 4 - carside-mcp's type may not read the bus's clock
   ok 5 - carsided's type may reach the bus
   ok 6 - carside-act's type may open the bus to write
   ok 7 - a type the policy does not know cannot be used
   # 7 checks
   ```

   (The programs' output goes to a file: under this policy their types
   may not open `/dev/null`, and with their output sent there three of
   the four ended at once.)

   The refusal itself: `on -T carside_mcp_t cat /dev/can0/rx0` answers
   `cat: /dev/can0/rx0: Operation not permitted`.
6. harness on the host:

   ```ini
   [car]
   command = ssh -p 2222 -o BatchMode=yes root@127.0.0.1 on -T carside_mcp_t /data/carside/bin/carside-mcp
   reads = hints
   ```

   On Windows use Git's `ssh.exe`; the one in `System32\OpenSSH` (9.5)
   ended this session with "Corrupted MAC on input".

## Licence notes

No QNX binaries, images or headers go in this repository (QNX's licence),
nor the policy `secpolgenerate` records for the rest of the system. No
performance numbers of QNX are published.
