# The Devpost entry: a draft

**A draft for the owner, who submits it.** Parts in [square brackets]
wait for the first run on QNX 8.0 and must be filled in from what
actually happened, or the claim taken out. Nothing here says carside
has run on QNX until it has.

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
| `carbus` (`qnx/carbus.c`) | A resource manager that is a CAN bus in software. It answers the same `devctl` requests as QNX's `dev-can-*` drivers (`CAN_DEVCTL_RX_FRAME_RAW_BLOCK`, `_NOBLOCK`, `CAN_DEVCTL_TX_FRAME_RAW`), so the other programs would read a real CAN controller unchanged. **rx and tx are attached on two different channels**, which is what lets the policy say "may read the bus, may not write it". A blocked reader's reply is held (`_RESMGR_NOREPLY`) and sent with `MsgReply` the moment a frame arrives. |
| `carsided` (`qnx/carsided.c`) | A resource manager publishing `/dev/carside/status`, `signals`, `orders`, `events`, `logbook`, `check`, `last`, `journal`. It decodes the bus, keeps the signals, checks the standing orders and keeps the logbook. `cat /dev/carside/status` works from a shell. |
| `carside-act` (`qnx/carside_act.c`) | The only program that commands the car. A server on a named channel (`name_attach`, `MsgReceive`, `MsgReply`); it reads "parked" from the bus itself rather than trusting anyone, and records every command. |
| `carsim` (`qnx/carsim_main.c`) | The car body model, as its own process on the bus. |
| `carside-mcp` (`qnx/carside_mcp.c`) | The MCP server the agent talks to over ssh. It reads `/dev/carside/*` and sends acts to `carside-act` by `MsgSend`. **It can never open the bus**: the policy gives its type no rule for either bus channel. |
| The policy (`qnx/secpol-carside.txt`) | Nine security types, one per program and channel; `allow_attach` and `channel connect` rules. `qnx/check-policy.sh` shows each refusal on the target. |
| Start (`qnx/start.sh`) | Each program under its type (`on -T`) and priority (`on -p`), below the network stack; `carsided` restarted if it ends. |

Build: `qcc -Vgcc_ntox86_64` through the `Makefile`; target QEMU x86_64,
QNX 8.0 (QNX Everywhere).

[After the run: what the run showed, e.g. the 14 unit tests passing on
the target, `check-policy.sh`'s output, and what had to change from the
first draft.]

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
- [After the run: what QNX itself taught us.]

### What's next

A real CAN board (`can-mcp2515` on a Raspberry Pi 4, the profile's
`qnx =` line), `ionotify` instead of polling for new reports, starting
under SLM instead of a shell loop.

## Built with

C, QNX 8.0, QNX Momentics/qcc, QEMU, MCP, COVESA VSS, DBC (opendbc),
harness (Zig)

## Links

- Repository: [the owner creates it; MIT licence, visible in About]
- Video: [YouTube link, public]
- Tutorial: [link, if entered]

## Build and run (for the form's instructions field)

QNX 8.0 (QNX Everywhere), target QEMU x86_64 (`mkqnximage --type=qemu`),
toolchain `qcc -Vgcc_ntox86_64` from SDP 8.0. Steps in `docs/qnx.md`:
`source qnxsdp-env.sh`, `make`, copy to the image, `qnx/start.sh`, then
point an MCP client at `ssh … on -T carside_mcp_t
/data/carside/bin/carside-mcp`. Off QNX: `CC="zig cc" sh
scripts/build.sh` and `./build/carside serve …`.
