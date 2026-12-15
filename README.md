# HijackGuard

**Let the hijacker drive away from you. Then stop the car, safely, far away.**

HijackGuard is a hidden in-car system that makes a hijacked car useless to the
hijacker without putting the owner in more danger. It runs inside the car's own
computers on **QNX**, because stopping a moving car is a safety decision that
has to happen on time, every time.

Built for the **QNX Global Hackathon 2026** (Automotive & Mobility track).

[![HijackGuard demo video: let him leave, then stop the car](docs/media/demo-thumbnail.jpg)](https://youtu.be/NIw1ygKhH_U)

**▶ [Watch the 2:45 demo video](https://youtu.be/NIw1ygKhH_U)**: the hijack story, the QNX processes and the code behind them.

**📄 [Read the executive brief](docs/HijackGuard-Executive-Brief.pdf)** (PDF, 5 pages): the problem, the safety rules, why QNX, and where the project stands.

> **Hackathon demo.** All hardware (cameras, vision AI, fingerprint reader,
> seat sensors, pepper spray) is **simulated**. The decision logic, the safety
> monitor and the QNX processes are real code.

---

## Contents

1. [The problem](#the-problem)
2. [How it works: three layers](#how-it-works-three-layers)
3. [What a hijack looks like](#what-a-hijack-looks-like)
4. [Safety rules](#safety-rules-checked-every-50-ms)
5. [Why QNX](#why-qnx)
6. [QNX architecture](#qnx-architecture)
7. [Project status](#project-status)
8. [Quick start (any PC)](#quick-start-any-pc)
9. [Building and running on QNX](#building-and-running-on-qnx)
10. [The panic benchmark](#the-panic-benchmark)
11. [Command language](#command-language)
12. [Dashboard protocol](#dashboard-protocol-json-lines)
13. [The scenarios](#the-scenarios)
14. [Writing a scenario](#writing-a-scenario)
15. [Project layout](#project-layout)
16. [Privacy and law](#privacy-and-law)
17. [Roadmap](#roadmap)
18. [Contributing](#contributing)
19. [Licence](#licence)

---

## The problem

South Africa records about **50 carjackings a day** (4,420 cases from October to
December 2025, BusinessTech). An estimated **71% happen in driveways**
(TimesLIVE), and the most common method is following the driver home and
boxing the car in at the gate (TopAuto).

Alarms and trackers react **after** the car is gone. Nothing stops a hijacker
who takes a car with the engine already running. And a car that cuts its
engine in the driveway puts an angry, armed man next to the owner.

HijackGuard's answer: **let him leave, then stop the car somewhere else.**

## How it works: three layers

| Layer | When it acts | What it does |
|---|---|---|
| **1. See it** | Car stopped at a gate or traffic light | AI on the car's existing 360° cameras watches for clues: a box-in (a vehicle stops tight behind and people get **out** of it), balaclavas and weapons. **No single clue decides.** One alone only warns the driver and starts recording. Two or more together mean *possible hijacking in progress*: a silent pre-alert goes to the tracker, insurer, contacts and police, with the reasons why. |
| **2. Report it** | Driver presses the hidden panic button | Silently sends location and photos to emergency contacts, the tracker company and the insurer. No siren while the driver is still near the car. A deliberate 2-second hold fires a (simulated) pepper spray by the passenger window. |
| **3. Stop it** | A new person sits in the driver's seat | Every new driver gets the same routine *"Touch to continue"*, so the check gives nothing away. A different weight is only a clue (after a drag-out there may be four men in the car). A wrong fingerprint, on top of the clues, confirms the hijack. The car lets the hijacker drive away from the owner, records faces and voices, then slows gently to a stop far away, unlocks the doors and announces that the car has been reported hijacked. This layer works even if the owner never touches anything. |
| **4. Report it all** | The car has stopped | A signed incident report (why the car knew, the timeline, faces, voices, getaway car, route) goes to the owner, the insurer and the tracker by **WhatsApp and email**. The owner takes it to the police to open a case. |

If the owner or a child might still be inside, the car **never stops**. It only
tracks silently.

## What a hijack looks like

The hero scenario (`scenarios/01_driveway_hijack.scn`), in plain words:

1. Thandi drives home and slows down at her gate.
2. A car stops tight behind her. **Layer 1** sees the box-in: one clue, so it
   only warns her and starts recording.
3. Two men get out in balaclavas, one with a gun. Three clues together:
   *possible hijacking in progress*. A silent pre-alert goes out with the
   reasons: boxed in, balaclavas, weapon seen.
4. She presses the hidden panic button. **Layer 2** sends the alert at once.
   No siren.
5. They drag her out. A man (92 kg, not her 68 kg) sits down. The screen says
   *"Touch to continue"*, as it does for every new driver.
6. His fingerprint is wrong. **Hijack confirmed**, and everyone is told why.
   The screen says *"Driver confirmed"*. **It is lying.**
7. He drives off. HijackGuard waits until he is far from Thandi and the
   evidence pack (faces, voices, plate, clothing) has been sent.
8. The screen shows *"Engine fault. Vehicle will stop."* The speed cap falls
   gently. He pulls over thinking the car broke down.
9. Below 5 km/h for one second, the car is **immobilised**: doors unlocked,
   hazards and horn on, *"This vehicle has been reported hijacked."*
10. The signed incident report goes to Thandi, her insurer and her tracker by
    WhatsApp and email. She takes it to the police.

Thandi was never near the car when it stopped.

## Safety rules (checked every 50 ms)

The decision logic (`src/domain/guard.c`) is checked on every tick by an
independent safety monitor (`src/domain/invariants.c`) that does not trust it.
Every scenario must finish with **zero** violations.

| Rule | Meaning |
|---|---|
| `NO_KILL_AT_SPEED` | The engine is only cut below 5 km/h |
| `GENTLE_CAP` | The speed cap never falls faster than 1 m/s² (gentler than normal braking) |
| `NEVER_LOCK_IN` | A stopped car always has its doors unlocked. HijackGuard never locks a door |
| `PEOPLE_FIRST` | Owner, family or a child may be inside: never stop |
| `DISTANCE_FIRST` | No check or stop near where the owner was left |
| `NO_HIGHWAY_STOP` | A stop never begins above 80 km/h |
| `SILENT_NEAR_OWNER` | Horn and siren only once stopped far away, never with the owner in the seat |
| `DELIBERATE_SPRAY` | The (simulated) pepper spray fires only on a deliberate 2-second hold, once |
| `PANIC_IMMEDIATE` | A panic press becomes an alert in the same tick |
| `POKER_FACE` | The screen never tells a hijacker he is suspected |
| `OWNER_OVERRIDE` | The owner's thumb always wins |
| `NO_AUTO_START` | The engine only starts on a touch |
| `PRE_ALERT_IMMEDIATE` | Two or more clues together raise a pre-alert in the same tick, and one clue alone never does |
| `EVIDENCE_FIRST` | The evidence pack is sent before the car is slowed |

HijackGuard **never touches the brakes or the steering**. It only lowers a
speed cap, so whoever is driving always controls where the car goes.

## Why QNX

A hijack is the worst moment to be waiting on a busy computer. While the panic
alert is going out, the same car may be running navigation, music, six camera
streams and an AI model. And when one part of that software crashes, the part
that protects the owner must not go down with it.

QNX is a **microkernel**: the kernel only schedules, passes messages and keeps
time. Everything else, including drivers, the network stack and every part of
HijackGuard, is its own process, walled off from the others. HijackGuard is
built around that:

| QNX feature | How HijackGuard uses it |
|---|---|
| **Process isolation (microkernel)** | The guard, the panic path, the dashboard link and the evidence recorder are separate processes. Kill the recorder mid-hijack and the car still stops: [try it](#the-demo-kill-the-recorder) |
| **Message passing** (`MsgSend` / `MsgReceive` / `MsgReply`) | Every process talks this way. A message is never half-delivered, and the receiver works at the sender's priority |
| **Pulses** (`MsgSendPulse`) | The panic process tells the core about a press without ever waiting for it |
| **Priority scheduling** (`SCHED_FIFO`) | The panic path runs above everything we own; busy apps can't delay it |
| **Timers that deliver pulses** (`timer_create` + `SIGEV_PULSE_INIT`) | The guard runs every 50 ms on a kernel timer, and the core measures its own jitter |
| **Deferred replies** | The core holds the gateway's request and answers only when it has news. A slow listener can never block a safety decision |
| **Named services** (`name_attach` / `name_open`) | Processes find each other by name and can restart independently |
| **slogger2** | The recorder writes every alert and mode change into QNX's system log: `slog2info -b hg_recorder` |

## QNX architecture

```mermaid
flowchart LR
    subgraph Inputs
        BTN[Panic button<br/>GPIO interrupt]
        SIM[hg_sim<br/>console]
        BENCH[hg_bench<br/>latency test]
    end
    subgraph QNX["QNX OS 8.0"]
        P[hg_panic<br/>priority 60]
        A[hg_alert<br/>priority 55]
        C[hg_core · C<br/>priority 40<br/>50 ms timer]
        G[hg_gateway<br/>TCP 7070]
        R[hg_recorder.py · Python<br/>HMAC · SQLite · slogger2<br/>TCP 7071]
    end
    subgraph PC["Your PC"]
        B[hg_bridge.py]
        D[Dashboard<br/>browser]
    end
    BTN -->|press| P
    BENCH -->|press| P
    SIM -->|commands| C
    P -->|1. alert NOW| A
    P -.->|2. pulse, no wait| C
    C -->|JSON lines<br/>deferred reply| G
    G --> R
    G <--> B
    R --> B
    B <--> D
```

| Process | Language | Job | Priority |
|---|---|---|---|
| `hg_panic` | C | Waits for the panic button. Hands the alert to `hg_alert` **first**, then pulses the core | 60 (highest) |
| `hg_alert` | C | The outbox: puts the panic alert on the wire and stamps the time | 55 |
| `hg_core` | C | Runs the guard every 50 ms on a QNX timer, plays scenarios, streams JSON | 40 |
| `hg_gateway` | C | Streams the car's JSON to up to 4 listeners over TCP (port 7070) and takes commands | 10 |
| `hg_recorder.py` | Python | Signs every alert (HMAC-SHA256), keeps evidence in SQLite, logs to slogger2, reports on port 7071 | 10 |
| `hg_sim` | C | A console for typing commands from a QNX shell | 10 |
| `hg_bench` | C | Presses panic hundreds of times, idle and under heavy CPU load, and measures the delay | test only |

**The panic path in one line:** button → `hg_panic` → `hg_alert` → alert out.
The core finds out a moment later by pulse. Nothing on that path waits on the
dashboard, the network, the recorder or the 50 ms tick.

**Why some of it is Python.** The decisions that keep people safe are in C, in
a pure core that is tested every tick by an independent monitor. The evidence
recorder is Python because it is **not** on the safety path: it listens, signs
and stores. QNX keeps it in its own process, so even a Python crash can't
touch the guard.

**The pure core.** Everything in `src/domain/` has no I/O, no OS calls, no
`malloc` and no clocks. Time comes in as a number, sensors come in as a
snapshot, decisions go out as outputs and events. That's why the **exact same
code** runs on QNX, in CI and in the replay tool, and why the 13 scenarios
prove the same logic the car would run.

See **[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)** for the guard modes,
the decision rules and the timing tables.

## Project status

| Part | Status |
|---|---|
| Decision core in C (guard, box-in, panic, occupancy, safe stop, evidence, alert queue, geo) | ✅ Done |
| Independent safety monitor (14 rules, every tick) | ✅ Done |
| Vehicle simulator + scenario player | ✅ Done |
| 13 hijack scenarios with expectations | ✅ All passing |
| Unit tests | ✅ 21 C tests (69 checks) and 2 recorder tests passing |
| AddressSanitizer + UBSan run | ✅ Clean |
| Shared live runtime (`src/app/runtime.c`) | ✅ Done |
| QNX processes (message passing, pulses, priorities, timers) | ✅ Built with qcc 12.2 for QNX 8.0 under `-Werror`, running on QNX OS 8.0 in a QEMU VM |
| Evidence recorder on QNX (HMAC-SHA256, SQLite, slogger2) | ✅ Running on QNX OS 8.0: every alert signed and verified, tamper detection tested |
| Panic latency benchmark on QNX (target: alert out in under 10 ms under load) | 🚧 Written, results pending |
| PC host daemon (`src/posix/hg_hostd.c`) | ✅ Done |
| Web dashboard (car, screen, map, seats, alerts, signatures, recorder, panic button, scenario player) | ✅ Done (`host/dashboard/`) |
| QNX dashboard bridge (`host/bridge/hg_bridge.py`) | ✅ Done, running against `hg_gateway` on QNX OS 8.0 |

## Quick start (any PC)

The core is plain C11 with no dependencies. It builds and tests on any Linux
machine, macOS, or **WSL** on Windows.

**You need:** `gcc` (or `clang`) and `make`.

```sh
git clone https://github.com/Boitybanks/HijackGuard.git
cd HijackGuard
make host-test
```

You should see every unit test pass and then:

```
PASS  scenarios/01_driveway_hijack.scn Driveway hijack (hero) ... end=IMMOBILISED
...
13 of 13 scenario(s) passed
```

### See it on the dashboard

```sh
make dashboard
```

Then open **http://localhost:8080**. Press **01 Driveway hijack** to watch the
hero story, or drive the car yourself: sit someone in the driver's seat, touch
a thumb, set a speed, then press (or hold) the red **PANIC** button.

The dashboard shows the guard mode in plain words, what the hijacker sees on
the in-car screen, the speed and speed cap, the route with the spot where the
owner was left, who is in which seat, every alert and who it went to, the
evidence secured so far, and what the car says out loud.

### Watch a story play out, tick by tick

```sh
build/host/hg_replay scenarios/01_driveway_hijack.scn
```

### All the make targets

| Command | What it does |
|---|---|
| `make host-test` | Build, run the unit tests, replay every scenario. **This is the CI gate** |
| `make sanitize` | The same under AddressSanitizer + UndefinedBehaviorSanitizer |
| `make coverage` | Line coverage of the decision core (`coverage/summary.txt`) |
| `make demo-json` | Record every scenario as JSON lines for the dashboard |
| `make dashboard` | Run the car on this PC and serve the dashboard on port 8080 |
| `make qnx` | Cross-compile the QNX processes (needs QNX SDP 8.0) |
| `make clean` | Remove everything that was built |

### Replay options

```sh
hg_replay scenarios/*.scn                 # readable timeline + PASS/FAIL
hg_replay --quiet scenarios/*.scn         # one line per scenario
hg_replay --json scenarios/01_*.scn       # JSON lines, as the dashboard sees them
hg_replay --timing real scenarios/01_*.scn  # real-car timings instead of demo
```

## Building and running on QNX

These steps are for a **Windows** laptop (8 GB RAM is enough). QNX builds on
Windows; the QNX virtual machine runs in **WSL** with QEMU and KVM, because
QEMU on Windows can't give QNX proper networking. Everything here is free.

### 1. Get QNX SDP 8.0

1. Create a free account at [qnx.com](https://www.qnx.com) and get a
   **non-commercial QNX SDP 8.0 licence**.
2. Deploy the licence to yourself in the
   [myQNX License Manager](https://www.qnx.com/account/dashboard/).
3. Install the **QNX Software Center**, sign in, and install
   **QNX Software Development Platform 8.0** to `C:\Users\<you>\qnx800`.

### 2. Build HijackGuard for QNX (Git Bash)

```sh
source tools/qnx-env.sh     # sets up qcc for Git Bash (Linux: source ~/qnx800/qnxsdp-env.sh)
make qnx                    # x86_64; for ARM64 boards add QARCH=gcc_ntoaarch64le
```

The six programs land in `build/qnx/`.

### 3. Build the QNX disk image (cmd.exe)

`mkqnximage` needs the SDP's own shell, so run it from **cmd.exe**:

```bat
call C:\Users\<you>\qnx800\qnxsdp-env.bat
mkdir C:\Users\<you>\Projects\hg-vm && cd C:\Users\<you>\Projects\hg-vm
mkqnximage.bat --type=qemu --python=yes --ssh-ident=C:/Users/<you>/.ssh/id_ed25519.pub ^
    --hostname=hijackguard --ram=1G --cpu=2 --graphics=no --noprompt --build
```

No SSH key yet? Make one first: `ssh-keygen -t ed25519`.

Three fixes before the image is ready for HijackGuard:

1. **Python's library.** On Windows, mkqnximage's compile step quietly fails
   (it finds the Microsoft Store `python3` stub) and leaves Python on QNX with
   no library: `No module named 'encodings'`. Stage it properly with a real
   Python 3.13:
   ```bat
   python tools\qnx-python-pyc.py C:\Users\<you>\qnx800 C:\Users\<you>\Projects\hg-vm
   ```
2. **SQLite and the ICU library it needs.** Add these lines to
   `hg-vm\local\snippets\system_files.custom`:
   ```
   lib/libsqlite3.so.1=usr/lib/libsqlite3.so.1
   [type=link] lib/libsqlite3.so=libsqlite3.so.1
   lib/libicui18n.so.67=usr/lib/libicui18n.so.67
   lib/libicuuc.so.67=usr/lib/libicuuc.so.67
   lib/libicudata.so.67=usr/lib/libicudata.so.67
   ```
3. **sshd without KVM.** When QEMU emulates the CPU, sshd's OpenSSL dies
   with a memory fault. Add this to `hg-vm\local\snippets\post_start.custom`
   so QNX starts it again on OpenSSL's plain code paths:
   ```sh
   if ! pidin -f a | grep -q sshd; then
       OPENSSL_ia32cap=0:0 /system/bin/sshd -f /system/etc/ssh/sshd_config
   fi
   ```

Then run `mkqnximage.bat --noprompt --build` again.

### 4. Boot QNX (WSL Ubuntu)

Once:

```sh
sudo apt install -y qemu-system-x86 && sudo usermod -aG kvm $USER
```

Then close Ubuntu, run `wsl --shutdown` in Windows (so the new group applies)
and open Ubuntu again. To boot:

```sh
bash tools/run-qnx-vm.sh        # QNX console here; Ctrl-A then X stops it
bash tools/run-qnx-vm.sh -h     # or in the background
```

In the background, the QNX console is logged to `~/hg-vm/console.log` and
open on WSL port 4555 (`nc localhost 4555`) for when ssh isn't up. Without
KVM, QNX still boots and HijackGuard still runs, just slower, and the panic
benchmark times are not meaningful.

QNX boots in a few seconds. Ports 2222 (ssh), 7070 (gateway) and 7071
(recorder) are forwarded to `localhost`.

### 5. Deploy and start HijackGuard

From Git Bash or WSL:

```sh
bash tools/deploy-qnx.sh
```

This copies the programs, the recorder and the scenarios to `~/hg` on QNX and
starts them in order with `hg-start.sh`.

### 6. Open the dashboard

```sh
python3 host/bridge/hg_bridge.py --qnx localhost
```

Open **http://localhost:8080**. The badge at the top says **QNX OS 8.0**, and
the recorder card shows the Python recorder online.

### The demo: kill the recorder

1. Press **01 Driveway hijack** on the dashboard.
2. When the hijacker drives off (mode **SUSPECT**), kill the recorder on QNX:
   ```sh
   ssh -p 2222 root@localhost 'kill -9 $(cat hg/recorder.pid)'
   ```
3. The recorder card turns red: **OFFLINE**.
4. The car carries on regardless: evidence pack, gentle stop, **IMMOBILISED**,
   0 safety rules broken. That's the microkernel at work.
5. Start it again with `ssh -p 2222 root@localhost hg/hg-start.sh`.

### Look inside QNX

```sh
ssh -p 2222 root@localhost
slog2info -b hg_recorder                                  # the system log
sqlite3 /data/var/hijackguard/evidence.db 'select kind, substr(sig,1,16) from alerts'
python3 hg/hg_recorder.py --verify --data /data/var/hijackguard   # check every signature
pidin | grep -E "hg_|python"                              # processes, threads, priorities
hg/hg_sim -c "scenario 01"                                # drive the car from the shell
```

Change one byte of an alert in the database and `--verify` names it as
**TAMPERED**.

`hg_core` options: `-d <dir>` scenario folder, `-p <name>` start a scenario
straight away, `-v` print every JSON line to the console.

## The panic benchmark

`hg_bench` proves the panic button stays fast when the car is busy.

```sh
./hg_bench -n 100            # 100 presses idle, then 100 under load
./hg_bench -n 500 -l 16      # 500 presses each, 16 busy threads
```

It presses the panic button N times with the system idle, then N times while
busy threads hammer every CPU (copying memory and doing maths, standing in for
navigation, media and camera work). For each press it measures the time from
the press to the alert being handed to the modem, using the CPU cycle counter
(`ClockCycles()`).

Benchmark presses are marked as tests, so the car itself is never alarmed. The
results also go to the dashboard.

**Target:** every press under **10 ms**, even under load.

| Phase | Min | Avg | p99 | Max |
|---|---|---|---|---|
| Idle | *pending* | *pending* | *pending* | *pending* |
| Under load | *pending* | *pending* | *pending* | *pending* |

*Results will be filled in from a real QNX run. Machine: to be stated.*

`hg_core` also reports `tick_jitter_worst` every 5 seconds: how far the 50 ms
guard tick strayed from 50 ms.

## Command language

One command per line, lowercase, ASCII only. The dashboard, the scenario files,
`hg_sim` and the gateway all speak it. **Anything that doesn't parse is
rejected** (`src/app/cmd.c`).

| Command | Meaning |
|---|---|
| `thumb <owner\|family\|guest\|guest_expired\|duress\|unknown>` | Someone touches the start button |
| `panic <down\|up>` | The hidden panic button |
| `seat <driver\|front\|rear_left\|rear_right> <on\|off\|kg>` | Seat weight sensor |
| `door <seat> <open\|closed>` | A door |
| `boot <on\|off>` | Radar sees a person in the boot |
| `drive <kmh 0..160>` | The speed the driver wants |
| `engine off` | Switch the engine off |
| `pin <ok\|bad>` | Backup PIN on the screen |
| `app unlock` | Unlock from the owner's phone app |
| `jam <on\|off>` | Cellular jammer |
| `gps <on\|off>` | `off` = GPS jammer |
| `boxin <gap_m> <rear_stopped 0\|1> <people_out 0..9>` | What the rear camera sees |
| `boxin clear` | Nothing behind any more |
| `outside <people> <faces> <masked> [armed]` | What the vision AI has seen outside (armed = people with a visible weapon) |
| `getaway <PLATE> <colour>` | The getaway car |
| `clothing <text>` | What the hijackers wear |
| `camera <covered\|clear>` | Cabin camera lens |
| `profile <owner\|family> <kg>` | Register a weight |
| `scenario <name>` / `scenario stop` | Play or stop a scenario |
| `timing <demo\|real>` | Switch timing sets (resets the car) |
| `reset` | Start again |
| `caption <text>` | Narration for the dashboard |

## Dashboard protocol (JSON lines)

The core sends one JSON object per line. Every line has `t` (seconds since the
car started) and `ev` (what kind of line it is):

```json
{"t":24.00,"ev":"mode","from":"CHECK_TOUCH","to":"SUSPECT","reason":"UNKNOWN_THUMB"}
```

| `ev` | When |
|---|---|
| `hello` | A dashboard joined or the car was reset: `source`, `platform`, `timing`, `protocol` |
| `state` | Every 100 ms: `mode`, `speed`, `cap`, `seats`, `doors`, `lat`/`lon`, `screen`, `depart_m`, evidence so far |
| `alert` | An alert was sent, queued (no signal) or flushed later |
| `caption` | Scenario narration |
| `violation` | The safety monitor caught a broken rule (should never happen) |
| `latency` | A measured time in `us`, e.g. `panic_alert_max_loaded`, `tick_jitter_worst` |
| `error` | The gateway rejected a command (with `why`) |
| `mode`, `thumb`, `announce`, `boxin_warning`, `spray`, `photo`, `record`, `engine_start`, `engine_kill`, `start_refused` | Events from the guard |

Event and mode names are defined once in `src/domain/names.c`; those strings
are the protocol.

## The scenarios

| # | Story | What it proves |
|---|---|---|
| 01 | Driveway hijack (hero) | Clues add up, panic, routine fingerprint check fails, evidence first, gentle stop far away, incident report |
| 02 | Owner opens the gate | No false alarm when the owner hops out and back in |
| 03 | Owner taken along, then released | Never stops with the owner inside; distance measured from where they were let out |
| 04 | Forced start with the duress finger | Looks normal, alerts silently, never stops |
| 05 | Signal and GPS jammed | Alerts queue and send later; distance stays conservative without GPS |
| 06 | Highway speed | No check or stop above 80 km/h; it waits |
| 07 | Owner forgets to tap | Suspects quietly, asks, owner's thumb clears it with an all-clear |
| 08 | Child in the back seat | Never stops with a child inside |
| 09 | Deliberate 2 s hold | Spray only on a deliberate hold, never a short press |
| 10 | Fingerprint start and guest passes | Strangers and expired guests can't start the car |
| 11 | Box-in alone | One clue only warns and records: no alarm |
| 12 | Clues add up, then the owner escapes | Box-in + balaclavas + gun = silent pre-alert; stands down when she drives off |
| 13 | Panic, then the hijacker never touches | Ignoring "Touch to continue" after the clues is a confirmed hijack |

## Writing a scenario

A scenario is a text file of timed commands plus expectations that must hold
when it is replayed:

```
title Driveway hijack (hero)
timing demo
end 75

0.0  caption Thandi drives home through Orlando West, Soweto.
0.0  seat driver on
1.0  thumb owner
1.5  drive 40
14.0 boxin 1.5 1 2
18.0 panic down
18.3 panic up

expect ever_mode IMMOBILISED
expect never_mode TRACK_ONLY
```

| Expectation | Passes when |
|---|---|
| `end_mode <MODE>` | The car finishes in that mode |
| `ever_mode` / `never_mode <MODE>` | The car was / was never in that mode |
| `ever_alert` / `never_alert <ALERT>` | That alert was / was never raised |
| `ever_siren` / `never_siren` | The siren did / never sounded |
| `ever_spray` / `never_spray` | The spray did / never fired |

Any safety violation fails the scenario, whatever the expectations say.
Drop the file in `scenarios/` and `make host-test` picks it up.

## Project layout

```
include/        shared vocabulary: modes, reasons, alerts, sensors, timing
src/domain/     the pure decision core: no I/O, no malloc, no clocks
src/sim/        vehicle physics, world loop, scenario parser
src/app/        command parser (the only way in), JSON output, live runtime
src/qnx/        QNX processes: core, panic, alert, gateway, console, benchmark,
                and hg_recorder.py (the Python evidence recorder)
src/posix/      hg_hostd: the car on a PC, serving the dashboard
tools/          hg_replay (plays scenarios through the real core), and scripts
                to set up qcc, boot the QNX VM and deploy to it
tests/          unit tests (no framework, runs on QNX too)
scenarios/      the 13 hijack stories, with expectations
host/dashboard/ the web dashboard (plain HTML, CSS and JavaScript)
host/bridge/    hg_bridge.py: connects the dashboard to the QNX car
docs/           architecture and design notes, and the executive brief (PDF)
```

## Privacy and law

- **We never store a fingerprint.** The car keeps only an encrypted fingerprint
  template, sealed in its secure chip. It can't be turned back into a print and
  never leaves the car, in line with **POPIA**.
- Evidence (photos, audio) is recorded **only during an alarm** and sent only to
  the owner's chosen contacts, the tracker company, the insurer and police.
- The pepper spray is **owner-fired only**, on a deliberate 2-second hold, and
  never automatic. A real car-mounted spray needs a legal opinion first.
- Stopping a moving car in a production vehicle touches the powertrain and
  needs functional-safety work (**ISO 26262**) with the car maker. HijackGuard
  is designed for that path: it only lowers a speed cap, never brakes or
  steers, and an independent monitor checks every decision.

The full list of open questions is in
[docs/ARCHITECTURE.md §8](docs/ARCHITECTURE.md#8-compliance-and-open-questions).

## Roadmap

| Stage | What |
|---|---|
| **Now (hackathon)** | Decision core, safety monitor, QNX processes, panic benchmark, dashboard demo |
| **Next** | Real vision AI on 360° camera feeds, follow-home detection, owner phone app |
| **Pilot** | Executives and VIPs in premium cars, with a tracker company and an insurer |
| **Scale** | Car-maker integration (engine computer refuses to run without a verified driver), then families and fleets |

## Contributing

- `src/domain/` stays **pure**: no I/O, no OS calls, no `malloc`, no clocks.
- New enum values go only at the end, before `*_COUNT`, with the matching
  string in `names.c`.
- Everything from outside goes through `cmd.c`.
- The build uses `-Werror` with strict warnings. No warning is ever ignored.
- `make host-test` must pass with **zero** safety violations. Run
  `make sanitize` before pushing.
- A new feature comes with a scenario that tells its story.
- **Never commit QNX SDK files or licences.** The QNX licence is
  non-commercial and its member-only material is confidential.

## Licence

[GNU AGPL-3.0](LICENSE). © 2026 Boitumelo Mbhele.

QNX is a trademark of BlackBerry Limited. HijackGuard is an independent
hackathon project and is not affiliated with or endorsed by BlackBerry or QNX.
