# carside

The car's side of a household butler. A few small C programs that run on
the car's computer (QNX 8.0), keep watch on its signals under standard
names, keep its logbook, and do the few things a butler may do to a car
(lock it, close the windows, warm it, charge it), only when it is parked
and only after the person said yes. The butler reaches it as an MCP
server.

**State (2026-12-03): the portable core is built and tested on Windows
and Linux. The five QNX programs are written and type-check, but have
not run on QNX yet ([docs/qnx.md](docs/qnx.md)).** There is no car: the
drive is one minute of a real Tesla Model 3's CAN traffic, and the rest
(locks, windows, battery, climate, tyres) is a model. See
[docs/spec.md](docs/spec.md) and [docs/plan.md](docs/plan.md).

## What a butler does with a car

| The butler | carside |
|---|---|
| Has it ready: charged and warm before you leave | `car_charging`, `car_climate` |
| Keeps watch: left unlocked, a window open, a tyre losing air | standing orders, which the car checks itself on every change |
| Keeps the book: trips, charging, what it was told to do | the logbook, kept on the car |
| Knows its place: nothing while the car moves; each act asked first | the actuator's gate, and the acts marked as needing a person |

The calendar, the phone call to the garage and the conversation are the
butler's ([harness](https://github.com/Legatia/zigworks) here); carside
only gives it the car.

## On QNX 8.0

QNX 8.0 (QNX Everywhere), target QEMU x86_64, toolchain `qcc
-Vgcc_ntox86_64` (12.2.0) from SDP 8.0, image by the SDP's
`mkqnximage`. Built and run there on 2026-12-14: the 14 unit tests pass
on the target, the agent's MCP session works over ssh, and on an image
with the security policy in force the agent's program is refused on the
CAN bus. The steps, with what the first run changed, are in
[docs/qnx.md](docs/qnx.md):

```
source ~/qnx800/qnxsdp-env.sh
make                      # build/qnx-gcc_ntox86_64/
# copy to the image (docs/qnx.md), then on the target:
(sh /data/carside/start.sh >/data/carside/start.log 2>&1 </dev/null &)
cat /dev/carside/status
sh /data/carside/check-policy.sh     # 7 checks
on -T carside_mcp_t cat /dev/can0/rx0
cat: /dev/can0/rx0: Operation not permitted
```

Where QNX is used, for reviewers:

| File | QNX in it |
|---|---|
| `qnx/carbus.c` | a resource manager (`resmgr_attach`, `iofunc_*`) answering the CAN driver `devctl`s `CAN_DEVCTL_RX_FRAME_RAW_BLOCK`/`_NOBLOCK` and `CAN_DEVCTL_TX_FRAME_RAW`; rx and tx served by two threads on two channels (`dispatch_create_channel`); a blocked reader answered later (`_RESMGR_NOREPLY`, `MsgReply`) |
| `qnx/carsided.c` | a resource manager publishing `/dev/carside/*`: read and write handlers, a query per open file |
| `qnx/carside_act.c` | a message-passing server (`name_attach`, `MsgReceive`, `MsgReply`), the only program that writes to the bus |
| `qnx/carside_mcp.c` | the MCP server; `name_open` and `MsgSend` to the actuator |
| `qnx/qnxbus.c` | CAN frames through `devctl()` |
| `qnx/secpol-carside.txt`, `qnx/check-policy.sh` | the security policy's carside types (`allow_attach`, the `channel_connect` ability per server type), made from what `secpolgenerate` recorded, and a check of each refusal |
| `qnx/start.sh` | each program under its security type and priority (`on -T`, `on -p`) |
| `Makefile` | the `qcc` build |

## Try it without QNX

Any C11 compiler (tested with `zig cc` on Windows and Linux):

```
CC="zig cc" sh scripts/build.sh
./build/carside-tests                                  # 14 tests
./build/carside check profiles/model3.ini              # the profile against its DBC files and VSS names
./build/carside decode profiles/model3.ini data/model3-drive.log 20
python3 scripts/smoke.py build/carside                 # one MCP session, 21 checks
./build/carside serve profiles/model3.ini scenarios/morning.ini   # MCP on stdin and stdout
```

`carside decode` of the recorded minute:

```
t=20.0 Vehicle.Speed=15.68 km/h, Vehicle.IsMoving=true, Powertrain.Transmission.SelectedGear=127, ...
t=40.0 Vehicle.Speed=37.12 km/h, ...
end: Vehicle.Speed=-3.12 km/h, Powertrain.Transmission.SelectedGear=-1, ...
```

`car_status` early in the winter morning:

```
The test car (a recorded drive and a body model), at 2026-12-04T05:35:52Z.
Parked (in Park, parking brake on).
Not locked: driver's door, front passenger door, rear left door, rear right door, trunk.
Doors: closed.
Windows: closed.
Charge 46 % (about 230 km), plugged in, limit 80 %.
Climate off; cabin 1.5 °C, outside -3.0 °C.
Tyres: 290, 290, 262, 290 kPa (front left, front right, rear left, rear right).
Odometer 23456 km; service in 380 km.
12 V battery 12.6 V.
Standing orders: 0.
```

## With harness

```ini
; mcp.ini
[car]
command = "/path/to/carside" serve "/path/to/profiles/model3.ini" "/path/to/scenarios/morning.ini"
reads = hints

; triggers.ini: a standing order's report reaches the butler at once
[car-watch]
mcp = car resource car://events
do = Tell me what the car reported, and offer what you can do about it.
```

harness then runs the six reads unasked and asks the person before each
of the four acts.

## Tools

| Tool | Does |
|---|---|
| `car_status` | the car summed up for a person, then every value as JSON under its VSS name |
| `car_signals` | signals whose name holds a word, with value, unit and age |
| `car_order_add`, `car_orders`, `car_order_remove` | standing orders |
| `car_events` | the orders' reports; also the resource `car://events`, with subscriptions |
| `car_wait` | waits until a condition holds |
| `car_logbook` | trips, charging, reports, commands |
| `car_lock`, `car_windows_close`, `car_climate`, `car_charging` | the acts: parked only, asked every time |

A standing order:

```
when Vehicle.Cabin.Door.Row1.DriverSide.IsLocked == false
     and Vehicle.Powertrain.Transmission.SelectedGear == Park for 10m
say  The car has been parked unlocked for ten minutes.
```

## Where things are

| | |
|---|---|
| `src/dbc.c`, `src/decode.c` | DBC files and frames to values |
| `src/profile.c`, `src/vss.c` | which signals a car has, under which VSS names (checked against VSS 6.1) |
| `src/cond.c`, `src/orders.c` | the condition language and standing orders |
| `src/logbook.c` | the logbook |
| `src/act.c` | the acts and their gate |
| `src/carsim.c`, `dbc/carside_body.dbc` | the body model and its frames |
| `src/scenario.c` | scenarios: parked phases, recorded drives, body changes |
| `src/car.c` | all of it together, and the status for people |
| `src/mcp.c`, `src/json.c` | the MCP server |
| `tools/` | the one program off QNX |
| `qnx/` | the QNX programs (carbus, carsided, carside-act, carsim, carside-mcp), the security policy, the start script |

## Licences

carside: MIT. `dbc/tesla_model3_party.dbc`: opendbc, MIT
([notice](dbc/OPENDBC-LICENSE)). `data/model3-drive.log`: comma.ai's
commaCarSegments, MIT ([notice](data/README.md)). Signal names: COVESA
VSS (names only, no file copied).
