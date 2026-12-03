"""One MCP session against `carside serve` with scenarios/smoke.ini.
Usage: python scripts/smoke.py BUILD/carside[.exe]"""
import json, subprocess, sys, threading, queue, time

import os
exe = os.path.abspath(sys.argv[1])
p = subprocess.Popen([exe, "serve", "profiles/model3.ini", "scenarios/smoke.ini"],
                     stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
lines = queue.Queue()
threading.Thread(target=lambda: [lines.put(l) for l in p.stdout], daemon=True).start()
n = 0
fails = 0
seq = 0

def check(name, ok):
    global n, fails
    n += 1
    print(("ok" if ok else "not ok"), n, "-", name)
    if not ok:
        fails += 1

notes = []

def send(method, params=None, notify=False):
    global seq
    msg = {"jsonrpc": "2.0", "method": method}
    if params is not None:
        msg["params"] = params
    if not notify:
        seq += 1
        msg["id"] = seq
    p.stdin.write((json.dumps(msg) + "\n").encode())
    p.stdin.flush()
    if notify:
        return None
    end = time.time() + 30
    while time.time() < end:
        try:
            m = json.loads(lines.get(timeout=end - time.time()))
        except queue.Empty:
            break
        if m.get("id") == seq:
            return m
        notes.append(m)
    raise SystemExit("no answer to " + method)

def call(name, args=None):
    r = send("tools/call", {"name": name, "arguments": args or {}})["result"]
    return r["content"][0]["text"], r.get("isError"), r["content"]

r = send("initialize", {"protocolVersion": "2025-06-18", "clientInfo": {"name": "smoke", "version": "1"}, "capabilities": {}})
check("initialize names the server and offers tools and subscribable resources",
      r["result"]["serverInfo"]["name"] == "carside" and r["result"]["capabilities"]["resources"]["subscribe"] is True
      and r["result"]["protocolVersion"] == "2025-06-18")
send("notifications/initialized", notify=True)
tools = {t["name"]: t for t in send("tools/list")["result"]["tools"]}
check("the tools are there, and no car_unlock (off in the profile)",
      {"car_status", "car_signals", "car_order_add", "car_orders", "car_order_remove", "car_events", "car_wait",
       "car_logbook", "car_lock", "car_windows_close", "car_climate", "car_charging"} == set(tools))
check("every act is marked as needing a person; no read is",
      all(tools[t].get("_meta", {}).get("anthropic/requiresUserInteraction") for t in
          ["car_lock", "car_windows_close", "car_climate", "car_charging"])
      and not any(tools[t].get("_meta") for t in ["car_status", "car_signals", "car_events", "car_logbook"]))
time.sleep(1.0)
text, err, content = call("car_status")
check("the status reads like a person's summary", "Parked (in Park, parking brake on)." in text
      and "Not locked: driver's door, front passenger door, rear left door, rear right door, trunk." in text
      and "Open: front passenger window 30 %." in text)
check("and the values come under VSS names", '"Vehicle.Powertrain.Transmission.SelectedGear":126' in content[1]["text"])
send("resources/subscribe", {"uri": "car://events"})
text, err, _ = call("car_order_add", {"name": "tyre", "when": "Vehicle.Chassis.Axle.Row2.Wheel.Left.Tire.IsPressureLow == true",
                                     "say": "The rear left tyre is losing pressure."})
check("a standing order is added", not err and "added" in text)
text, err, _ = call("car_order_add", {"name": "bad", "when": "Vehicle.Altitude > 3", "say": "x"})
check("a bad one says why", err and "no signal Vehicle.Altitude on this car" in text)
text, err, _ = call("car_lock")
check("lock while parked: done", not err and text.startswith("Done (lock)"))
text, err, _ = call("car_climate", {"on": True, "temperature": 21})
check("climate on while parked: done", not err and text.startswith("Done (climate on)"))
text, err, _ = call("car_charging", {"on": True, "limit": 90})
check("charging with a limit: two commands, both done", not err and text.count("Done") == 2)
text, err, _ = call("car_wait", {"when": "Vehicle.Chassis.Axle.Row2.Wheel.Left.Tire.IsPressureLow == true", "timeout_s": 20})
check("waiting for the tyre: it holds", not err and text.startswith("It holds now"))
time.sleep(0.5)
call("car_status")
check("the subscription was told", any(m.get("method") == "notifications/resources/updated" for m in notes))
text, err, _ = call("car_events")
check("the report is in car_events", "(tyre): The rear left tyre is losing pressure." in text)
r = send("resources/read", {"uri": "car://events"})
check("and in car://events", "losing pressure" in r["result"]["contents"][0]["text"])
text, err, _ = call("car_wait", {"when": "Vehicle.Powertrain.Transmission.SelectedGear == Drive", "timeout_s": 20})
check("the drive starts", not err and text.startswith("It holds now"))
text, err, _ = call("car_windows_close")
check("an act while driving is refused", err and "the car is not in Park" in text)
text, err, _ = call("car_wait", {"when": "Vehicle.Powertrain.Transmission.SelectedGear == Park for 70s", "timeout_s": 40})
check("parked again for a minute", not err)
time.sleep(0.5)
text, err, content = call("car_logbook", {"kind": "trip"})
check("the trip is in the logbook", "1 entry" in text and '"top_kmh":36' in content[1]["text"])
text, err, content = call("car_logbook", {"kind": "command"})
check("so are the commands, with who asked", '"by":"smoke"' in content[1]["text"] and "windows" in content[1]["text"])
text, err, _ = call("car_signals", {"match": "tire.pressure"})
check("signals by part of a name", text.count("Tire.Pressure") == 4)
p.stdin.close()
p.wait(timeout=10)
check("it ends when stdin ends", p.returncode == 0)
print("#", n, "checks")
sys.exit(1 if fails else 0)
