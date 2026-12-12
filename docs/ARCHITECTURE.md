# HijackGuard architecture

This document explains how HijackGuard is built, how it decides, and the rules
that keep it safe. For a quick overview and build steps, see the
[README](../README.md).

## 1. Design principles

1. **Protect the owner first.** A recovered car is worth nothing if the owner
   gets hurt. Every decision is weighed against the people near or inside it.
2. **Lock the car, never the person.** HijackGuard never locks a door. When the
   car stops, the doors unlock.
3. **Distance before action.** The hijacker is allowed to drive away, so his
   anger lands far from the owner's driveway.
4. **Silent first, poker face always.** No siren near the owner. The screen
   never tells a hijacker he is suspected until the car has stopped.
5. **Never fight the driver for control.** HijackGuard only lowers a speed cap.
   It never touches the brakes or the steering, so whoever is driving always
   controls where the car goes.
6. **Don't trust yourself.** An independent monitor re-checks every decision,
   every tick.

## 2. The big picture

The core is a **pure state machine**: no I/O, no OS calls, no `malloc`, no
clocks. Time comes in as `now_ms`, the car comes in as a sensor snapshot, and
decisions go out as outputs and events. That is why the exact same code runs on
QNX, in CI and in the replay tool.

```mermaid
flowchart LR
    subgraph Car["The car (simulated in the demo)"]
        S[Seat sensors<br/>doors, speed, GPS]
        V[360° cameras<br/>+ vision AI]
        T[Fingerprint<br/>start button]
        P[Hidden panic<br/>button]
    end
    subgraph Core["Pure decision core (src/domain)"]
        G[guard.c<br/>who is in charge?]
        M[invariants.c<br/>safety monitor]
    end
    subgraph Out["Actions"]
        A[Speed cap, hazards,<br/>doors, horn]
        Q[Alert queue<br/>contacts, tracker,<br/>insurer, police]
        E[Evidence pack<br/>faces, plate, audio]
    end
    S --> G
    V --> G
    T --> G
    P --> G
    G --> M
    G --> A
    G --> Q
    G --> E
```

### The tick loop

Every 50 ms (`src/sim/world.c`, and later the QNX core process):

1. Read the sensor snapshot (`hg_sensors_t`) and what a person did this tick
   (`hg_inputs_t`: a thumb touch, a panic press, a PIN).
2. `hg_guard_step()` decides and fills `hg_outputs_t`.
3. The safety monitor checks those outputs against the 14 rules.
4. The outputs are applied to the car (speed cap, hazards, doors, horn).
5. Physics moves the car on by one tick.

## 3. Modules

| File | Job |
|---|---|
| `src/domain/guard.c` | The judgement: every tick, decides who is in charge of the car and whether it is safe to act |
| `src/domain/invariants.c` | The safety monitor: re-derives each promise from the outputs and counts every breach |
| `src/domain/boxin.c` | Layer 1: a vehicle stopped tight behind and people got **out** of it. A vendor at a traffic light is not enough |
| `src/domain/panic.c` | Layer 2: a press becomes an alert in the same tick. The spray needs a deliberate 2 s hold and fires at most once per hold |
| `src/domain/occupancy.c` | Debounced seats. Notices when the owner or a child could still be inside. Weight is a soft clue, used only to be **more** careful |
| `src/domain/safestop.c` | Lowers a speed cap at 1 m/s², waits for a 1 s hold below 5 km/h, then immobilises |
| `src/domain/evidence.c` | Keeps the best faces, masks, clothing, plate and audio seen so far, so covering a camera later can't erase them |
| `src/domain/alertq.c` | Holds alerts while the signal is jammed; sends them oldest first when it returns. Drops location pings before safety alerts |
| `src/domain/geo.c` | Distance from where the owner was left. Without GPS it uses half the wheel odometer, so it can only under-estimate |
| `src/domain/config.c` | The two timing sets (`demo` and `real`) |
| `src/domain/names.c` | Enum ↔ text. These strings are the wire protocol to the dashboard |
| `src/app/cmd.c` | The only way in: accepts an exact command grammar and rejects everything else |
| `src/app/json_out.c` | JSON lines for the dashboard, no library, no `malloc` |
| `src/sim/*` | Vehicle physics, the world loop and the scenario parser |
| `tools/hg_replay.c` | Plays scenarios through the real core with the monitor watching |

## 4. Guard modes

| Mode | Meaning | What the car does |
|---|---|---|
| `PARKED` | Engine off | Only a registered thumb starts it |
| `NORMAL` | A verified driver is in charge | Nothing unusual |
| `CHECK_TOUCH` | Someone new sat in the driver's seat with the engine running | Screen: "Touch to continue" |
| `SUSPECT` | No verified driver | Drives normally. Silent alerts, recording, departure and evidence clocks running |
| `TRACK_ONLY` | The owner or a child may be inside, or the duress finger was used | Tracks silently. **Never stops** |
| `CHALLENGE` | Not sure, and now far from the owner | Screen: "Verify driver" with a countdown |
| `SAFE_STOP` | Hijack confirmed, far away, evidence sent | Screen: "Engine fault". Gentle ramp-down, hazards on |
| `IMMOBILISED` | Stopped | Won't restart. Doors unlocked. Horn. "This vehicle has been reported hijacked." |

```mermaid
stateDiagram-v2
    [*] --> PARKED
    PARKED --> NORMAL: registered thumb
    NORMAL --> CHECK_TOUCH: new body in driver seat
    CHECK_TOUCH --> NORMAL: registered thumb
    CHECK_TOUCH --> SUSPECT: stranger's thumb / timeout
    NORMAL --> SUSPECT: stranger after panic or box-in
    CHECK_TOUCH --> TRACK_ONLY: duress finger
    SUSPECT --> TRACK_ONLY: owner or child may be inside
    TRACK_ONLY --> SUSPECT: they got out
    SUSPECT --> CHALLENGE: not sure + far away
    SUSPECT --> SAFE_STOP: sure + far away + evidence sent
    CHALLENGE --> NORMAL: owner's thumb
    CHALLENGE --> SAFE_STOP: failed + below 80 km/h
    SAFE_STOP --> IMMOBILISED: held below 5 km/h for 1 s
    IMMOBILISED --> PARKED: owner's thumb / backup PIN
```

The owner's own thumb (or the backup PIN or app unlock) ends any alarm and sends
an all-clear to everyone who was alerted.

### Sure vs. not sure

This is the most important decision in the guard.

- **Sure** (a stranger touched the start button, or a stranger's weight sat
  down right after a panic press or a box-in): the car does **not** ask for a
  thumb. Asking would only warn him. Once far enough away and with the evidence
  sent, it shows "Engine fault" and slows down, so he pulls over calmly instead
  of panicking with a gun in his hand.
- **Not sure** (nobody touched the start button in time, like an owner who
  forgot to tap after opening the gate): the car asks, far from the owner. A
  registered thumb clears it and everyone who was alerted gets an all-clear. A
  failed check leads to the gentle stop.

### Who might be inside

`occupancy.c` treats someone as a possible owner or family member when they
were already seated when the driver was last verified and never got out, when
their weight matches a registered person (the owner pushed into the back seat),
or when the boot radar sees a person. Any of these puts the car in `TRACK_ONLY`.
When they get out, distance is measured from **that** spot.

## 5. Timing

Two sets live in `src/domain/config.c`. `demo` makes a 75-second video
possible; `real` is what a car would use.

| Setting | Demo | Real |
|---|---|---|
| Control tick | 50 ms | 50 ms |
| Time to confirm a new driver | 8 s | 20 s |
| Minimum time before acting | 10 s | 60 s |
| Minimum distance from the owner | 150 m | 1 km |
| On-screen check countdown | 10 s | 30 s |
| Highest speed a stop may begin at | 80 km/h | 80 km/h |
| Speed cap ramp-down | 1 m/s² | 1 m/s² |
| Box-in pattern must hold for | 1.5 s | 3 s |
| Box-in trap stays armed for | 60 s | 5 min |
| Evidence: audio needed | 10 s | 45 s |
| Evidence: stop anyway after | 30 s | 5 min |
| Spray hold | 2 s | 2 s |
| Horn after stopping | 10 s | 30 s |

## 6. Running on QNX

The plan splits the system into QNX processes that talk by **message passing**,
so a slow camera or network can never delay a safety decision.

| Process | Job | Priority |
|---|---|---|
| `hg_panic` | Waits on the panic button and sends the alert at once | Highest |
| `hg_core` | Runs the guard every 50 ms on a QNX timer | High |
| `hg_alert` | Drains the alert queue to the network when there is signal | Normal |
| `hg_gateway` | Bridges events to the dashboard over a socket | Normal |
| `hg_sim` | Feeds simulated sensors in the demo | Normal |
| `hg_bench` | Loads the CPU and measures panic press → alert sent | Test only |

QNX features used: message passing between processes, priority scheduling and
timers. Demo target: panic press to alert sent in **under 10 ms**, measured over
100 presses with the CPU under heavy load. *(Status: in progress. The number
will be published here once measured.)*

## 7. Guardrails for contributors

- `src/domain/` stays pure: no I/O, no OS calls, no `malloc`, no clocks.
- New enum values go only at the end, before `*_COUNT`, with the matching string
  in `names.c`. Those strings are the dashboard protocol.
- Everything from outside goes through `cmd.c`, which rejects anything it does
  not understand.
- The build uses `-Werror` with strict warnings. No warning is ever ignored.
- `make host-test` must pass: every scenario meets its expectations with **zero**
  safety violations. Run `make sanitize` before pushing.
- A new feature comes with a scenario that tells its story.
- **Never commit QNX SDK files or licences.** The QNX licence is non-commercial
  and its member-only material is confidential. `.gitignore` blocks `qnx800/`
  and `*.lic`.

## 8. Compliance and open questions

| Topic | Position | Open question |
|---|---|---|
| Biometrics (POPIA) | No fingerprint is stored. Only an encrypted template sealed in the car's secure chip, never sent to the cloud | Confirm the template scheme with the fingerprint-sensor supplier |
| Pepper spray | Owner-fired only, deliberate 2 s hold, never automatic. Simulated in the demo | A car-mounted spray needs a legal opinion before any real product |
| Stopping a moving car | Speed cap only, gentle, never above 80 km/h, never with people inside | A production version touches the powertrain and would need functional-safety work (ISO 26262) with the car maker |
| Hot-wiring | Depends on the car's own engine computer refusing to run without a verified driver | Needs car-maker integration, not an add-on box |
| Recording | Only during an alarm, sent only to the owner's chosen contacts, tracker, insurer and police | Retention period and consent wording |
| Towing | Not prevented | Covered by the tracker company |

## 9. What the demo does not include

Real cameras and vision AI, a real fingerprint sensor, real seat sensors, the
spray hardware, and follow-home detection (the next stage). All of these are
simulated through the scenario files.
