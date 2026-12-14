# The video: a script

**For the owner, who records and publishes it.** The rules: under three
minutes, public on YouTube, footage of carside running on the device it
was built for (here QNX 8.0 in QEMU), no third-party trademarks or
music without permission. So: no car makers' logos or names on screen (the profile names the car "the test car"; say "a
recorded drive", not a brand, in the picture; keep file names such as
`tesla_model3_party.dbc` out of the shot), no music, or music you
made or that is licensed for it.

Everything in the QNX column below has run on QNX 8.0 (2026-12-14,
docs/qnx.md). The chat column needs harness with a model, which was not
part of that run: try it once before recording, and if a step does not
work, leave it out rather than fake it.

The image to record on is the one built with `--secpol=secure`, with
`(sh /data/carside/start.sh >/data/carside/start.log 2>&1 </dev/null &)` run first. The scenario's night runs fast:
after the start the car is parked for one minute of real time (the
night), drives for two, and is then parked for eight more (the working
day). Start carside again (`slay carbus carsim carside-act carsided`,
then `start.sh`) just before recording, so the script's timing fits.

A first cut was recorded on 2026-12-14 without the chat: one terminal,
every command run live against the secure image, the agent's side shown
as the MCP calls themselves (1:52, with a title and an end card). The
table below is the fuller version with harness's chat beside it.

Layout: the QNX terminal (QEMU, ssh) on the left, the agent's chat
(harness) on the right. About 2:40 in all.

| Time | On screen | Said |
|---|---|---|
| 0:00–0:15 | Title: "carside: the car's side of a household butler". | An agent can run your calendar and your errands. Your car is where those errands meet the world. carside gives the agent the car, the way a butler has it: ready, watched over, and touched only when you say so. |
| 0:15–0:35 | QNX shell: `uname -a` (QNX 8.0), `pidin -f an \| grep -E 'carbus\|carsided\|carside-act\|carsim'`, `ls /dev/carside`. | This is QNX 8.0 in QEMU. carside is four programs here: a CAN bus, the car's side, the actuator and a model of the car body. The drive is real CAN traffic from a recorded car. |
| 0:35–0:50 | `cat /dev/carside/status`. | The car's side is a resource manager: its state is a file. Parked, not locked, 46 % charged, minus three outside. |
| 0:50–1:15 | Chat: "Keep an eye on the car: tell me if it's parked unlocked for ten minutes, and if a tyre gets low." The agent adds two standing orders (harness asks before adding them, as it does for any change; show that approval). `cat /dev/carside/orders` on QNX. | The agent turns that into standing orders. The car checks them itself, on every change; the agent does not poll. |
| 1:15–1:40 | Scenario runs on (fast night). The report arrives in the chat on its own: "The car has been parked unlocked for ten minutes." The agent offers to lock it. | Ten minutes later, car time, the car reports. The agent tells me and offers to lock it. |
| 1:40–1:55 | The approval prompt; "yes". The car answers "Locked". `cat /dev/carside/logbook \| head` shows the command and who asked. | Every act is asked every time, and every command lands in the car's own logbook. |
| 1:55–2:20 | The drive starts. Chat: "Close the windows." The car refuses: not parked. | And the car decides when it can be touched. While it moves, the actuator refuses, whatever the agent says: it reads "parked" from the bus itself. |
| 2:20–2:35 | QNX: `sh /data/carside/check-policy.sh` (7 lines of ok), then `on -T carside_mcp_t cat /dev/can0/rx0`: "Operation not permitted". | The agent's own program cannot reach the bus at all. That is not our code being careful: it is QNX's security policy, and the kernel enforces it. |
| 2:35–2:45 | Title: repository URL, "MIT". | carside. The car's side of the butler. |

Lines to keep accurate: "four programs" (plus carside-mcp, started per
ssh session: five in all); the numbers on screen are the model's, so
say them as read, not as a claim about a car.
