# carside: the car's side of a household butler, on QNX 8.0

Working name. Written 2026-12-03 for the QNX Global Hackathon
(qnx.devpost.com, category Automotive & Mobility; deadline 2026-12-15).

## What it is

A household butler is an agent that manages things for the person it
works for: calendar, mail, calls, errands, the house. carside is what
that butler needs on the car: a small set of programs that run on the
car's computer (QNX 8.0), keep watch on the car's signals, keep its
logbook, and carry out the few things the butler may do to the car, only
when the car is parked and only after the person said yes.

The butler itself is [harness](https://github.com/Legatia/zigworks)
(an agent runtime in Zig). It reaches the car as an MCP server over ssh,
like any other MCP server. carside does not need harness: any MCP client
can use it.

What a butler does with a car, and where it is in carside:

| The butler | carside |
|---|---|
| Has it ready: charged, warm, defrosted before you leave | `car_climate`, `car_charging`; the calendar part is the butler's |
| Keeps watch: unlocked, a window open, lights on, charging stopped, a door opened at night | standing orders, checked on the car on every change |
| Minds its health: tyre pressure dropping, a warning, service due | standing orders and the logbook; the garage call is the butler's |
| Keeps the book: trips, distance, charging | the logbook, kept on the car |
| Knows its place: nothing while the car moves; each act asked first | the gate in `carside-act`; the tools are marked as needing a person |

## Not built

- Anything on a real car. There is no car: the drive is a recording of
  real CAN traffic, and the body and battery are a model (`carsim`).
- Driving functions of any kind. carside reads; its few acts are on a
  parked car's comfort and security (locks, climate, charging, windows).
- Opening the car from afar. `car_unlock` exists only when the profile
  turns it on, and is asked every time.
- Location. The car's position is not read, kept or sent.
- CAN FD on QNX: QNX's CAN interface carries 8 data bytes a frame.
- Any cloud. Everything is on the car and the butler's machine.

## Signals

Every value has a name from the COVESA Vehicle Signal Specification
(VSS), so the butler sees every car the same way, whatever is
underneath. A name outside VSS is marked as carside's own (an overlay)
in the profile. The names are checked against the VSS catalogue when
the profile is read (`carside check`).

Two sources put frames on one CAN bus:

1. **The drive**: real traffic recorded from a Tesla Model 3 (comma.ai's
   commaCarSegments), decoded with opendbc's `tesla_model3_party.dbc`:
   speed, gear, park brake, standstill, doors, lights, wipers.
2. **The body and battery**: `carsim`, a model of the parts the recording
   does not carry: locks, windows, charge level and charging, range,
   tyre pressures, cabin and outside temperature, odometer, service due.
   It sends its state as frames described by carside's own
   `carside_body.dbc`, and it takes commands as frames from the same
   file. It reads the drive's speed from the bus, so the charge falls
   and the odometer rises while the recording drives.

Both are decoded the same way, by a profile (an INI file) that maps
`BUS MESSAGE.SIGNAL` to a VSS name, with a unit and, for named values,
a table (`DI_GEAR_P` → `Park`).

A **scenario** (an INI file) says what happens: parked for a while, the
recorded drive played N times, parked again, and the body's events (a
tyre that loses 3 kPa an hour, a window left open, a plug put in) at
times in the scenario. A time scale lets a night pass in a minute for
the video.

## Standing orders

The butler leaves orders with the car; the car checks them, not the
model:

```
when Vehicle.Cabin.IsAnyDoorOpen == true and Vehicle.IsMoving == false
     and Vehicle.Cabin.Door.Row1.DriverSide.IsLocked == true
say  A door opened while the car was locked.
```

- A condition is comparisons (`== != < <= > >=`) of signals with
  numbers, `true`/`false` or named values, joined by `and`, `or`, `not`
  and brackets, with `for DURATION` to ask that it hold that long
  (`Vehicle.IsLocked == false for 10m`).
- An order fires when its condition becomes true (not while it stays
  true), then not again for its quiet time (default 1 hour), or never
  again if it is `once`.
- Orders are checked by `carsided` on every change of a signal they
  name, and every 100 ms for `for`. At most 64 orders of at most 32
  terms each: the work per change is bounded and known.
- Each firing is an event: a number, the time, the order, its text and
  the values it named. Events are kept on the car (the last 256 in
  memory, all in the logbook) and offered to the butler (below).
- Orders are kept in a file on the car and survive a restart.

## The logbook

Kept on the car in `/data/carside/logbook.jsonl` (one JSON object a
line), so it is there even when the butler was not reachable:

- **trips**: start and end time, distance, the charge used, top speed;
  a trip starts when the car leaves Park and ends when it is back in Park
  for a minute;
- **parked** stretches, **charging** sessions (from and to which charge),
  **events** of standing orders, and **commands** seen on the bus (what
  was asked, and whether the car did it).

## Acting

Five acts, each its own MCP tool, each marked
`anthropic/requiresUserInteraction` so a client asks the person every
time (harness does):

| Tool | Does | Also refused when |
|---|---|---|
| `car_lock` | locks the doors | |
| `car_windows_close` | closes all windows | |
| `car_climate` | climate on or off, with a cabin temperature 16 to 28 °C | |
| `car_charging` | starts or stops charging, sets the limit 50 to 100 % | not plugged in |
| `car_unlock` | unlocks (only with `unlock = on` in the profile) | |

All are refused unless the car is parked: gear in Park, speed 0 and the
park brake on, as `carside-act` reads them from the bus itself, not as
another program tells it. Each act is also limited (10 an hour, one at a
time). An act is a command frame on the bus; whether the car did it is
seen in the body's next frames, and the tool answers with that (done,
or not done within 2 s).

## Programs on QNX

| Program | QNX security type | May | May not |
|---|---|---|---|
| `carbus` | `carbus_t` | publish `/dev/can0/rx0` and `/dev/can0/tx0` (two channels), play the scenario's recorded drive | |
| `carsim` | `carsim_t` | read rx, write tx | open `/dev/carside` |
| `carsided` | `carsided_t` | read rx; publish `/dev/carside/*` | write tx |
| `carside-act` | `carside_act_t` | read rx, write tx; publish the channel `carside-act` | |
| `carside-mcp` | `carside_mcp_t` | read `/dev/carside/*`, write `/dev/carside/orders`, send to `carside-act` | open `/dev/can0/*` |

- `carbus` stands in for a CAN driver. It answers the same requests as
  QNX's `dev-can-*` drivers (`CAN_DEVCTL_RX_FRAME_RAW_BLOCK`,
  `CAN_DEVCTL_TX_FRAME_RAW`), so on a board with a CAN controller
  (`can-mcp2515` on a Raspberry Pi 4) the other programs are unchanged.
  It sends every frame written to tx to every reader of rx, as a bus
  does. rx and tx are on two channels. (Written before the run on QNX:
  the plan was a policy type per channel, so a program could read the
  bus and not write it. QNX 8.0's policy fences processes, not
  channels, so the "may not write tx" of `carsided` in the table above
  is kept by its code, not by the policy; what the policy does enforce
  is `carside-mcp`'s row. See docs/qnx.md.)
- `carsided` is a resource manager. Its files can be read from a shell:
  `cat /dev/carside/status`, `cat /dev/carside/signals`,
  `cat /dev/carside/events`, `cat /dev/carside/logbook`; orders are
  written to `/dev/carside/orders` (`add NAME when ... say ...`,
  `rm NAME`) and read from it. `/dev/carside/events` supports
  `ionotify()`, so `carside-mcp` waits for an event with `poll()` instead
  of asking again and again.
- `carside-act` gets each request by QNX message passing (`MsgSend`),
  checks the gate, writes the command frame, and replies with what the
  body did.
- `carside-mcp` is started for each ssh session, speaks MCP on stdin and
  stdout, and holds nothing of its own.
- The security policy (`qnx/secpol.txt`) gives each program its type and
  only the connections in the table; an image built with
  `mkqnximage --secpol=secure` enforces it. The demo shows
  `carside-mcp` refused `/dev/can0/tx0`.
- QNX's System Launch and Monitor (SLM) starts them in order and starts
  `carsided` again if it ends; orders and the logbook are in files, so
  nothing is lost.
- Priorities: `carbus` 15, `carsided` and `carside-act` 14, `carsim` 12,
  `carside-mcp` 10; all below `io-sock` (21) and work per frame is
  bounded, so the network and ssh stay reachable.

## The same code off QNX

The decoding, the store, the orders, the logbook, the gate, the model
and the MCP server are plain C (C11, POSIX where needed, nothing beyond
libc), in modules the QNX programs share. Off QNX they are linked into
one program, `carside`, which runs the scenario in-process:

```
carside check profiles/model3.ini            # the profile against its DBC files and VSS
carside decode profiles/model3.ini drive.log # a recording through the profile, without a bus
carside serve profiles/model3.ini scenarios/morning.ini   # MCP on stdio
```

It builds with any C compiler on Linux, macOS and Windows (tested with
`zig cc` and gcc), so the whole thing can be tried, and harness can use
it, without QNX.

## MCP

Tools (all answers short, plain text first, then the values as JSON):

| Tool | Answers |
|---|---|
| `car_status` | parked or driving; locks, windows, doors, lights; charge, range, charging; climate; tyres; anything a standing order flagged |
| `car_signals` | signals whose VSS name holds a word (`tire`, `door`), with value, unit and age |
| `car_order_add` | adds a standing order (`name`, `when`, `say`, `quiet`, `once`) |
| `car_orders` | the standing orders and when each last fired |
| `car_order_remove` | removes one |
| `car_events` | events after a number (default: the last 20) |
| `car_wait` | waits until a condition holds, at most `timeout_s` (default 60, at most 600) |
| `car_logbook` | trips, charging, events and commands, newest first, with `kind` and `since` |
| `car_lock` … `car_unlock` | as under Acting |

Resources: `car://status` and `car://events`, both with `subscribe`;
`notifications/resources/updated` is sent for `car://events` when an
order fires. harness's triggers watch an MCP resource and read it again
as soon as it changes, so a standing order reaches the butler at once.

## With harness

```ini
; mcp.ini
[car]
command = ssh -p 2222 -o BatchMode=yes carside@127.0.0.1 carside-mcp
reads = hints        ; the six tools carside marks read-only run unasked

; triggers.ini
[car-watch]
mcp = car resource car://events
do = Tell me what the car reported, and offer what you can do about it.
```

No change to harness is needed. With `reads = hints` the six reads
(status, signals, orders, events, wait, logbook) run unasked in a run
the person watches; adding or removing an order asks as any tool does;
the four acts are asked every time, because carside marks them
(`anthropic/requiresUserInteraction`) and harness puts such tools with
money tools. Checked with harness on 2026-12-03 (`harness mcp list`,
`/reach`). Its log and receipts record the acts, and its errands,
calendar and phone do what the car cannot (ring the garage, put the
appointment in the calendar).

## The demo (under three minutes)

A replayed morning: parked overnight, a rear tyre losing pressure and
the car left unlocked. At 7:00 the butler reads the calendar (a
meeting across town at 9:00), asks "charge to 80 % and warm the car for
8:15?", gets yes, and the car does it. The standing order "unlocked for
10 minutes while parked" fires; the butler asks, locks. The drive plays
from the recording (the butler is quiet while the car moves). Parked at
work, the tyre order fires; the butler offers to ring the garage; the
logbook shows the trip. Then the security: `carside-mcp` refused the bus
by the policy, `carsided` killed and back within a second with its orders.

## Testing

- Unit tests in C (`tests/`): DBC lines, bits in both byte orders,
  signed values, multiplexing, encoding back to frames, candump lines,
  the profile, the condition language, orders firing once and after the
  quiet time, `for`, the logbook's trips, the gate, the model, the JSON
  reader, the MCP messages.
- The recording: `carside decode` of the Model 3 minute gives the same
  speeds and gears canmcp gives (canmcp decodes it already).
- A smoke script: one MCP session against `carside serve` with a short
  scenario: status, an order that fires, waiting for it, an act refused
  while driving and done while parked.
- On QNX in QEMU: the same unit tests built with `qcc` and run on the
  target; a script that runs the programs under the policy and checks
  each refusal in the table.

## Calls

- **C, not Zig.** Zig has no QNX target. The core is plain C so the
  same files build for QNX and everywhere else.
- **VSS names, not the DBC's.** The butler should not learn each
  maker's signal names.
- **The model sends frames, not values.** Everything the butler sees
  comes through the same decoding from a bus, so a real body ECU could
  take the model's place.
- **The car checks the orders.** The model is slow and not always
  reachable; the car is. The model is told after.
- **The actuator reads the bus itself.** The gate does not trust
  `carsided` or the agent for "parked".
- **rx and tx on separate channels.** QNX's policy grants connections
  per channel type; that is what lets "may read the bus, may not write
  it" be the system's rule and not carside's.
- **Our own `carbus`, not QNX's experimental SocketCAN module.** It
  answers the requests a real QNX CAN driver answers, so the programs
  move to hardware unchanged. (qnx/socketcan ships prebuilt binaries
  and is marked experimental.)
- **No QNX binaries or images in the repository.** QNX's licence does
  not allow it; the repository has the sources and the scripts that
  build the image with your own SDP.
- **No performance numbers about QNX are published.** QNX's licence
  asks for approval first; carside's own counts (frames decoded, orders
  checked) are fine.

## Inputs and their licences

- opendbc's `tesla_model3_party.dbc`: MIT, copied with its notice.
- commaCarSegments (the recording): fetched by `scripts/fetch.sh`, not
  in the repository.
- VSS: names only, from COVESA VSS (MPL-2.0); no VSS file is copied.
- carside's own code: MIT.
