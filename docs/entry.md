# The Devpost entry: a draft

**A draft for the owner, who submits it.** carside was built and run on
QNX 8.0 on 2026-12-14 (docs/qnx.md has what ran); the parts still in
[square brackets] are the owner's links.

Category: **Automotive & Mobility**. Bonus prizes it can enter: **Best
use of QNX-specific technologies** (resource managers, message passing,
security policy), and **Best Codelab/Tutorial** with `docs/tutorial.md`
once its steps have been run on QNX and it is published.

---

## Name

carside: the car's side of a household butler

## Tagline (one line)

The agent that runs your errands gets a car it can watch over, and that
only lets it act when it is parked and you said yes.

## About the project

### What it is

People are starting to hand errands to an AI agent: the calendar, the
calls, the bookings. The car is where those errands meet the real
world: it has to be charged before the trip, warm on a winter morning,
locked at night. carside gives such an agent the car, the way a butler
has the car: it has it ready, keeps watch over it, keeps its book, and
does the few things a butler may do to a car only when it is parked and
the person agreed.

carside is a set of small C programs on the car's computer, running
QNX 8.0. The agent (here, harness, an open-source agent runtime) reaches
it as an MCP server over ssh:

- **Reads** (run without asking): `car_status` (the car summed up for a
  person, then every value under its COVESA VSS name), `car_signals`,
  `car_events`, `car_logbook`, `car_orders`, `car_wait`.
- **Standing orders**, which the car checks itself on every change, so
  the agent does not have to poll: *"when the car has been parked
  unlocked for 10 minutes, say so"*, *"when a tyre is under 250 kPa"*,
  *"when it is unplugged with the charge under 50 %"*. A report reaches
  the agent at once (the MCP resource `car://events`), and the agent
  tells the person and offers what it can do.
- **Acts**, asked every time: `car_lock`, `car_windows_close`,
  `car_climate`, `car_charging`. Each is marked for the agent as needing
  a person, and the car refuses each unless it is in Park, standing
  still, with the parking brake on, whatever the agent says.
- **The logbook**, kept on the car: trips, charging, reports, and every
  command with who asked for it.

There is no real car: the drive is one minute of a real Tesla Model 3's
CAN traffic (comma.ai's open dataset), and the locks, windows, battery,
climate and tyres are a model on the same bus.

### How QNX is used

The design leans on what QNX gives that a monolithic system does not:
each part is its own process, and what each process may reach is
enforced by the kernel's security policy, not by the code's good
behaviour.

| Program | What it is on QNX |
|---|---|
| `carbus` (`qnx/carbus.c`) | A resource manager that is a CAN bus in software. It answers the same `devctl` requests as QNX's `dev-can-*` drivers (`CAN_DEVCTL_RX_FRAME_RAW_BLOCK`, `_NOBLOCK`, `CAN_DEVCTL_TX_FRAME_RAW`), so the other programs would read a real CAN controller unchanged. rx and tx are attached on two channels, each with its own thread. A blocked reader's reply is held (`_RESMGR_NOREPLY`) and sent with `MsgReply` the moment a frame arrives. |
| `carsided` (`qnx/carsided.c`) | A resource manager publishing `/dev/carside/status`, `signals`, `orders`, `events`, `logbook`, `check`, `last`, `journal`. It decodes the bus, keeps the signals, checks the standing orders and keeps the logbook. `cat /dev/carside/status` works from a shell. |
| `carside-act` (`qnx/carside_act.c`) | The only program that commands the car. A server on a named channel (`name_attach`, `MsgReceive`, `MsgReply`); it reads "parked" from the bus itself rather than trusting anyone, and records every command. |
| `carsim` (`qnx/carsim_main.c`) | The car body model, as its own process on the bus. |
| `carside-mcp` (`qnx/carside_mcp.c`) | The MCP server the agent talks to over ssh. It reads `/dev/carside/*` and sends acts to `carside-act` by `MsgSend`. **It can never open the bus**: the policy gives its type no `channel_connect` ability for the bus's type, and the kernel answers "Operation not permitted". |
| The policy (`qnx/secpol-carside.txt`) | Five security types, one per program; `allow_attach` rules for the paths and the `channel_connect` ability per server type, made from what `secpolgenerate` recorded on an image built with `--secpol=open`. `qnx/check-policy.sh` shows each allowance and refusal on an image built with `--secpol=secure`: 7 checks. |
| Start (`qnx/start.sh`) | Each program under its type (`on -T`) and priority (`on -p`), below the network stack; `carsided` restarted if it ends. |

Build: `qcc -Vgcc_ntox86_64` through the `Makefile`; target QEMU x86_64,
QNX 8.0 (QNX Everywhere), images made with the SDP's `mkqnximage`.

What ran on QNX 8.0: the same 14 unit tests as off QNX, on the target,
0 failed; the four programs under their security types; the agent's MCP
session over ssh (the reads, a standing order that reported a low tyre,
acts done when parked and refused once the recorded drive began, the
logbook); and `check-policy.sh`, 7 of 7, with
`on -T carside_mcp_t cat /dev/can0/rx0` answered `Operation not
permitted`. The QNX programs had been written from the documentation
before we had the SDP; the first build needed five small fixes and the
design held, except for the policy (below).

### Why a real-time, partitioned system is the right base

An agent is the least trustworthy part of this system: it is a language
model reading mail and web pages. The car's side therefore cannot rely
on the agent asking nicely. On QNX the rule "the agent's process cannot
write to the bus" is enforced by the kernel, the gate that checks
"parked" runs in a separate process that reads the bus itself, and the
watch (standing orders) keeps running at its own priority whatever the
agent's connection does. A crash of the agent-facing program cannot take
the watch down with it, and the part that does the watching is
restarted on its own.

This is the shape a car maker would need before letting any outside
agent near a vehicle: read access is easy to give; write access is
narrow, gated by the car's own state, and logged.

### How it was built

Everything was written during the hackathon, from 3 December 2026. The
portable core (DBC decoding, VSS names, the condition language,
standing orders, the logbook, the body model, the gate, the MCP server)
is plain C11 and is tested off QNX too: 14 unit tests and a 21-check
MCP session, on Windows and Linux. The QNX programs then put the same
core behind resource managers and message passing.

### Challenges

- No car and no CAN hardware: a recorded drive replayed at its own
  timing, and a body model that answers commands on the same bus with
  its own DBC file, so the act path is end to end.
- Making a standing order cheap enough to check on every signal change
  (a small parsed tree, at most 32 terms, `for` durations).
- What QNX itself taught us: we had planned a policy that gave each
  channel of the bus its own type, so one process could read the bus
  and not write it. QNX 8.0's policy fences processes, not channels (a
  type holds `channel_connect` for a server's type), and
  `secpolgenerate` showed that in its first line of output. The policy
  now enforces what matters most, that the agent's program cannot reach
  the bus at all; splitting reading from writing would take the bus's
  tx side in a process of its own. The tutorial is written around that
  mistake.

### What's next

A real CAN board (`can-mcp2515` on a Raspberry Pi 4, the profile's
`qnx =` line), `ionotify` instead of polling for new reports, starting
under SLM instead of a shell loop.

## Built with

C, QNX 8.0, QNX Momentics/qcc, QEMU, MCP, COVESA VSS, DBC (opendbc),
harness (Zig)

## Links

- Repository: https://github.com/Legatia/carside (MIT; [the owner sets the About description so the licence shows])
- Video: https://youtu.be/Hyp95cRYrDE
- Tutorial: https://github.com/Legatia/carside/blob/main/docs/tutorial.md

## Build and run (for the form's instructions field)

QNX 8.0 (QNX Everywhere), target QEMU x86_64 (`mkqnximage --type=qemu`),
toolchain `qcc -Vgcc_ntox86_64` from SDP 8.0. Steps in `docs/qnx.md`:
`source qnxsdp-env.sh`, `make`, copy to the image, `qnx/start.sh`, then
point an MCP client at `ssh … on -T carside_mcp_t
/data/carside/bin/carside-mcp`. Off QNX: `CC="zig cc" sh
scripts/build.sh` and `./build/carside serve …`.
