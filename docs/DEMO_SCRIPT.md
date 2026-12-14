# HijackGuard demo video script

About 2 minutes 55 seconds, about 430 spoken words. Read it at a calm pace:
short sentences, small pauses. Free tools only: Xbox Game Bar (Win + Alt + R)
or OBS records the screen and your voice.

## Before you press record

1. Ubuntu window: `cd /mnt/c/Users/<you>/Projects/HijackGuard && bash tools/run-qnx-vm.sh`
   (leave it open).
2. Git Bash, wipe old evidence and start fresh:
   ```sh
   ssh -p 2222 root@localhost 'hg/hg-start.sh stop; rm -f /data/var/hijackguard/evidence.db'
   bash tools/deploy-qnx.sh
   ```
3. Git Bash: `python host/bridge/hg_bridge.py --qnx localhost`
4. Browser, full screen, zoom 90%: **http://localhost:8080**. Check the badge
   says **QNX OS 8.0** and the recorder card says **online**.
5. A second Git Bash window, big font (Ctrl + scroll), already logged in:
   `ssh -p 2222 root@localhost` then `cd hg`
6. Have the commands in the "Terminal commands" box at the bottom ready to paste.
7. Phone on silent. Do one full practice run, then `bash tools/deploy-qnx.sh`
   again so the real take starts clean.

---

## 1. Hook (0:00 to 0:15)

**Screen:** the dashboard, car PARKED. Don't touch anything.

> Fifty cars are hijacked in South Africa every day.
> Most of them in the owner's own driveway.
> Alarms and trackers only help after the car is gone.
> And a car that dies at the gate leaves an angry, armed man next to you.

## 2. The idea (0:15 to 0:30)

**Screen:** move the mouse to the **QNX OS 8.0** badge, then the
"14 safety rules · 0 broken" line.

> This is HijackGuard.
> Its rule is simple. Let the hijacker leave. Then stop the car somewhere else.
> Safely.
> Everything you see is running live on QNX OS 8.0, in a virtual machine on my laptop.

## 3. The hijack (0:30 to 1:25)

**Do:** press **01 Driveway hijack** under "Play a story". The on-screen
captions tell the story, so talk *over* them, a beat ahead.

| When the screen shows... | Say |
|---|---|
| Thandi driving | Meet Thandi. She drives home to Soweto. Her thumb started the car. |
| Box-in behind | At her gate, a car boxes her in. On its own, that's just a warning. |
| Balaclavas, a gun | Two men get out. Balaclavas. A gun. No single clue decides, but together they do. A silent alert goes out, with the reasons why. |
| Panic press | Thandi presses a hidden panic button. No siren. Nothing to make them angry. |
| "Touch to continue" | They pull her out. A stranger sits down. The car asks for a thumb, like it does for every new driver. |
| "Driver confirmed" | Wrong thumb. Hijack confirmed. The screen says "Driver confirmed". That's a lie, on purpose. The car lets him drive away from Thandi. |

**Do:** when the mode says **SUSPECT**, switch to the terminal and paste the
kill command (step 4). Then come straight back to the browser.

## 4. Kill the recorder (1:25 to 1:50)

**Screen:** terminal, then the recorder card turning red **OFFLINE**.

> Now I kill the evidence recorder. Mid-hijack.
> On most systems, a crash like that takes the safety code down with it.
> QNX is a microkernel. Every part of HijackGuard is its own walled-off process.

**Screen:** back to the dashboard. Wait for **SAFE STOP** then **IMMOBILISED**.

> So the car carries on. Far from Thandi, it fakes an engine fault.
> It slows down gently, hazards on. Stops. Unlocks. Tells him the car is reported hijacked.
> A full report goes to Thandi, her insurer and her tracker, on WhatsApp and email.
> She takes it to the police. Zero safety rules broken.

## 5. Evidence you can trust (1:50 to 2:15)

**Screen:** terminal. Paste the verify command.

> Every alert is signed and stored on QNX, in its system log and a database.
> All signatures check out.

**Paste** the tamper command, then verify again. Point at **TAMPERED**.

> I change one letter. PANIC becomes PANIK. And it's caught straight away.
> Evidence nobody can quietly edit.

## 6. Speed (2:15 to 2:35)

**Screen:** terminal. Paste the benchmark command. Let it finish.

> The panic path runs at real-time priority on QNX.
> Even with the CPU kept busy, an alert reaches the modem in about a tenth of a millisecond on average.
> Ninety-nine in a hundred presses take under two milliseconds.
> This is a virtual machine on a laptop. Real car hardware is the next test.

## 7. Close (2:35 to 2:50)

**Screen:** back to the dashboard, car IMMOBILISED, alerts and evidence cards full.

> No fingerprint is ever stored. Only an encrypted reference in the car's secure chip.
> HijackGuard. Let him leave. Stop the car somewhere else.
> Nobody gets hurt.

Stop recording.

---

## Terminal commands

```sh
# Step 4: kill the recorder
kill -9 $(cat recorder.pid)

# Step 5: check every signature
python3 hg_recorder.py --verify --data /data/var/hijackguard

# Step 5: tamper with one alert, then run the verify command again
sqlite3 /data/var/hijackguard/evidence.db "update alerts set payload=replace(payload,'PANIC','PANIK') where kind='PANIC'" 2>/dev/null

# Step 6: the panic benchmark
./hg_bench -n 100
```

## Tips

- If a take goes wrong, repeat step 2 of "Before you press record" (wipe and
  redeploy) and start again.
- The benchmark numbers change a little each run. Say "about", never a promise.
- Keep the whole video under 3 minutes. If it runs long, cut step 6 first,
  and put the numbers in the Devpost text instead.
