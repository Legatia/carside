# carside: the build plan

Status, 2026-12-03 night: part 1 is done (steps 1 to 16; step 16 without a
real model). Steps 19 to 23 are written without the SDP and type-checked
against stand-ins (`qnx/`, `docs/qnx.md`); they have not been built with
qcc or run. Steps 17, 18 and the runs of 19 to 24 wait for the SDP.
2026-12-04: drafts for part 3, all marked as waiting for the QNX run:
the Devpost text (`docs/entry.md`), the video script (`docs/video.md`),
the tutorial (`docs/tutorial.md`, its program type-checked), and the
README's QNX build line and list of where QNX is used.

From 2026-12-03 to the deadline, 2026-12-15 14:00 Eastern (20:00 in
Poland). Each step ends with its tests passing; nothing is left half
written between steps. The spec is `docs/spec.md`.

## Part 1: the portable core (no QNX needed)

Built and tested with `zig cc` on Windows and gcc on Linux (WSL).

1. **Layout and build.** `src/` (shared modules), `tools/carside.c`
   (the one program off QNX), `tests/`, `scripts/build.sh` (`CC` set:
   `zig cc`, gcc, or `qcc` later), a `Makefile` for QNX. A test runner of
   our own (no framework): each test a function, a count at the end.
2. **DBC** (`src/dbc.c`): BO_, SG_ (both byte orders, signed,
   multiplexing), VAL_, opendbc's IMPORT; raw bits out of a frame and a
   value back into a frame (for `carsim` and `carside-act`). Tests from
   canmcp's cases, plus encoding round trips.
3. **candump lines** (`src/candump.c`) and **frames** (`src/frame.h`:
   id, extended, length up to 8, data, time).
4. **INI** and **profile** (`src/ini.c`, `src/profile.c`): `[car]`,
   `[bus NAME] dbc =`, `[signal VSS.NAME] from = BUS MSG.SIG`, `unit`,
   `values = DBC_LABEL:Name, …`, `overlay = yes`, `[act NAME]` (the
   frames an act writes), `unlock = on`. `carside check`.
5. **VSS names** (`src/vss.c`): the names carside uses, checked against
   the VSS 6.x catalogue by reading its `.vspec` files once; a name not
   among them must say `overlay = yes`.
6. **Store** (`src/store.c`): signal values with type, unit, time of
   change, and a change counter; a snapshot as text and as JSON.
7. **Conditions** (`src/cond.c`): the order language parsed to a small
   tree (at most 32 terms), evaluated against the store; `for`.
8. **Orders and events** (`src/orders.c`): add, remove, list, check on
   change and on a 100 ms tick, fire on becoming true, quiet time,
   `once`; events in a ring of 256; orders saved to a file and read back.
9. **Logbook** (`src/logbook.c`): trips, parked, charging, events,
   commands, as JSON lines; read back newest first with `kind`/`since`.
10. **The model** (`src/carsim.c`) and `dbc/carside_body.dbc`: state,
    a step every 100 ms (charge from speed, tyre leak, temperatures,
    charging), its frames out, command frames in.
11. **The gate and acts** (`src/act.c`): parked from the bus's own
    frames, the limits, a command frame, the answer from the body's
    next frames.
12. **Scenario and replay** (`src/scenario.c`, `src/replay.c`): phases
    (park, drive LOG ×N), body events at times, the time scale; frames
    to a bus at their recorded times.
13. **JSON** (`src/json.c`): a reader for requests (objects, arrays,
    strings with escapes, numbers, true/false/null) and a writer.
14. **MCP** (`src/mcp.c`): initialize, tools/list, tools/call,
    resources/list, resources/read, resources/subscribe, notifications;
    the tools of the spec, over an interface to "the car" that has two
    sides: in-process (off QNX) and the QNX files and channel.
15. **`carside serve`**: the in-process bus (replay and model on a
    thread), the core, MCP on stdio. `carside decode`, `carside check`.
16. **Tests through MCP**: `scripts/smoke.sh`, one session with a short
    scenario. **Under harness** (on Linux and Windows): a data folder
    with `[car]` in mcp.ini and a trigger on `car://events`; the
    morning scenario end to end with a real model if a key is stored,
    else harness's stand-in model.

## Part 2: QNX (needs the SDP on this machine)

The owner's steps first: a QNX account, the QNX Everywhere licence, the
SDP 8.0 and the QEMU quick-start image installed (QNX Software Center).

17. **Build for QNX**: the `Makefile` with `qcc -Vgcc_ntox86_64`; the
    unit tests run on the target.
18. **QEMU**: the image booted with user-mode networking and ssh
    forwarded to port 2222 (as other entrants do on Windows); a user
    `carside` with a key; `carside serve` run there first, unchanged,
    under harness over ssh.
19. **`carbus`**: the resource manager with rx and tx on two channels,
    `CAN_DEVCTL_RX_FRAME_RAW_BLOCK` and `CAN_DEVCTL_TX_FRAME_RAW`, the
    replay inside it.
20. **`carsided`**: the resource manager `/dev/carside/*`, with
    `ionotify` on `events`.
21. **`carside-act`**: `name_attach`, `MsgReceive`, the gate, tx.
22. **`carsim`** and **`carside-mcp`** as programs; the car interface's
    QNX side.
23. **The policy**: generate with `--secpol=open` and `secpolgenerate`,
    write the carside types by hand, build `--secpol=secure`, and a
    script on the target that checks each refusal.
24. **SLM** and the image snippets: start order, priorities, restart of
    `carsided`.

## Part 3: the entry

25. README: what it is, the tools, how to build (QNX 8.0, QEMU x86_64,
    `qcc`), how to run with harness, where QNX is used (a list of files
    and functions for the judges), what was not verified.
26. A tutorial for the codelab prize, if time allows: "Two channels for
    one device: letting a program read a bus and not write it".
27. The video (the owner records and publishes it), the Devpost entry
    (the owner), the repository (the owner creates it; MIT licence).

## Days

| Day | Steps |
|---|---|
| 3 Dec (Wed) | spec, plan, 1–4 |
| 4 Dec | 5–9 |
| 5 Dec | 10–13 |
| 6 Dec | 14–16 |
| 7 Dec | buffer; 17–18 if the SDP is there |
| 8–9 Dec | 19–22 |
| 10 Dec | 23–24 |
| 11 Dec | the demo end to end on QNX |
| 12 Dec | 25–26 |
| 13 Dec | the video (owner) |
| 14 Dec | buffer, the entry (owner) |
| 15 Dec | submit before 20:00 Polish time |

If the SDP is not installed by 7 December, part 2 shrinks to step 17,
18 and 23 (the portable `carside` on QNX, under a policy), and the
resource managers become the codelab's subject instead.
