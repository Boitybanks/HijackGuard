/* HijackGuard dashboard.
 *
 * Reads the live JSON lines from GET /events (Server-Sent Events) and sends
 * commands with POST /cmd. hg_hostd (PC) and host/bridge (QNX) both speak
 * this, so the same page shows either car. All text from the car is set
 * with textContent, never as HTML.
 */
"use strict";

const SCENARIOS = [
  ["01", "Driveway hijack"], ["02", "Owner opens gate"], ["03", "Owner taken"],
  ["04", "Duress finger"], ["05", "Signal jammed"], ["06", "Highway"],
  ["07", "Forgot to tap"], ["08", "Child in back"], ["09", "Spray hold"],
  ["10", "Start attempts"],
];

const MODES = {
  PARKED:      ["#8b98a8", "Engine off. Only a registered thumb starts it."],
  NORMAL:      ["#2fbf71", "A verified driver is in charge. Nothing unusual."],
  CHECK_TOUCH: ["#f2b33d", "Someone new sat in the driver's seat. Waiting for a thumb."],
  SUSPECT:     ["#ff8a3d", "No verified driver. Driving normally on purpose: silent alerts, recording, waiting for distance."],
  TRACK_ONLY:  ["#a682ff", "The owner or a child may be inside. Tracking silently. This car will never stop."],
  CHALLENGE:   ["#f2b33d", "Far from the owner and not sure: asking the driver for a thumb."],
  SAFE_STOP:   ["#ff4d4f", "Hijack confirmed, far away, evidence sent. Slowing down gently."],
  IMMOBILISED: ["#c3002f", "Stopped. Won't restart. Doors unlocked. Police are on the way."],
};

const REASONS = {
  VERIFIED_START: "registered thumb started the engine",
  SEAT_CHANGE: "driver seat emptied and refilled",
  DRIVER_VERIFIED: "registered thumb confirmed the driver",
  UNKNOWN_THUMB: "a stranger touched the start button",
  VERIFY_TIMEOUT: "nobody confirmed in time",
  PANIC: "the owner pressed the panic button",
  ARMED_TRAP: "a stranger sat down after a box-in",
  DURESS: "the secret duress finger was used",
  POSSIBLE_OWNER: "someone who may be the owner is inside",
  OCCUPANTS_LEFT: "the possible owner got out",
  DEPARTED: "far enough from the owner to act",
  CHALLENGE_FAILED: "the driver failed the check",
  STOPPED: "the safe stop finished",
  ENGINE_OFF: "engine switched off",
  BACKUP_UNLOCK: "backup PIN or app unlock",
  OWNER_CANCEL: "the owner's thumb ended the alarm",
  PARKED: "the owner switched off",
  EVIDENCE_READY: "faces, voices and report secured",
  EVIDENCE_TIMEOUT: "camera covered or jammed: stopping anyway",
};

const DEST = { owner_app: "Owner app", contacts: "Contacts", tracker: "Tracker",
               insurer: "Insurer", police: "Police" };

// Seen from above, nose to the left. Right-hand drive (South Africa), so
// the driver sits on the car's right side: the top of the drawing.
const SEATS = [
  { name: "Driver", x: 150, y: 40 }, { name: "Front", x: 150, y: 112 },
  { name: "Rear L", x: 236, y: 112 }, { name: "Rear R", x: 236, y: 40 },
];

const $ = (id) => document.getElementById(id);
const el = (tag, cls, text) => {
  const e = document.createElement(tag);
  if (cls) e.className = cls;
  if (text !== undefined) e.textContent = text;
  return e;
};

const st = {
  mode: "PARKED", trail: [], ownerSpot: null, timing: "demo",
  locations: 0, locRow: null, lastCaption: 0,
  alertRows: new Map(),   // "KIND@raised" -> its <li>, to stamp signatures on
  sigs: new Map(),        // signatures that arrived before their alert
  signed: 0,
};

/* ---- the evidence recorder (hg_recorder.py on QNX) ---------------------- */

function stampSignature(li, s) {
  if (li.querySelector(".sig")) return;
  li.appendChild(el("div", "sig", `✓ Signed ${s.alg} ${s.sig.slice(0, 16)}…`));
}

function onSigned(s) {
  st.signed++;
  const key = `${s.kind}@${Number(s.raised).toFixed(2)}`;
  const li = st.alertRows.get(key);
  if (li) stampSignature(li, s); else st.sigs.set(key, s);
  setRecorderFacts({ rows: s.rows, key_id: s.key_id });
}

let recFacts = {};
function setRecorderFacts(f) {
  Object.assign(recFacts, f);
  const dl = $("recFacts");
  const rows = [
    ["Alerts signed", String(st.signed)],
    ["Rows saved (SQLite)", recFacts.rows !== undefined ? String(recFacts.rows) : "—"],
    ["Signing key", recFacts.key_id ? `HMAC-SHA256 · ${recFacts.key_id}` : "—"],
    ["slogger2", recFacts.slog2 === undefined ? "—" : recFacts.slog2 ? "writing" : "not available"],
  ];
  dl.replaceChildren(...rows.flatMap(([k, v]) => [el("dt", "", k), el("dd", "", v)]));
}

function onRecorder(r) {
  $("recCard").hidden = false;
  const card = $("recCard"), status = $("recStatus");
  const online = r.status === "online";
  status.className = "rec-status " + (online ? "online" : "offline");
  status.textContent = online
    ? `● Online (pid ${r.pid})`
    : "● OFFLINE: the recorder is gone. The car carries on without it.";
  card.classList.toggle("offline", !online);
  if (online) setRecorderFacts({ rows: r.rows, key_id: r.key_id, slog2: r.slog2 });
  if (!online) toast("Evidence recorder stopped. The guard is unaffected.");
}

/* ---- sending commands --------------------------------------------------- */

async function send(cmd) {
  try {
    const r = await fetch("/cmd", { method: "POST", headers: { "X-HG": "1" }, body: cmd });
    if (!r.ok) {
      let why = r.statusText;
      try { why = (await r.json()).why || why; } catch (e) { /* plain text */ }
      toast(`"${cmd}" rejected: ${why}`);
    }
  } catch (e) {
    toast("Can't reach the car. Is hg_hostd running?");
  }
}

let toastTimer = 0;
function toast(msg) {
  const t = $("toast");
  t.textContent = msg;
  t.classList.add("show");
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => t.classList.remove("show"), 3500);
}

let sayTimer = 0;
function say(text) {
  const s = $("say");
  s.textContent = text;
  s.classList.add("show");
  clearTimeout(sayTimer);
  sayTimer = setTimeout(() => s.classList.remove("show"), Math.max(4000, text.length * 70));
}

/* ---- the car ------------------------------------------------------------ */

function setMode(mode, reason) {
  const [colour, desc] = MODES[mode] || ["#8b98a8", ""];
  document.documentElement.style.setProperty("--mode", colour);
  $("mode").textContent = mode.replace("_", " ");
  $("modeDesc").textContent = desc;
  $("reason").textContent = reason && REASONS[reason] ? `Because ${REASONS[reason]}.` : "";
  if (mode !== st.mode) {
    const card = $("modeCard");
    card.classList.remove("flash");
    void card.offsetWidth;
    card.classList.add("flash");
  }
  st.mode = mode;
}

function pill(text, cls) {
  return el("span", "pill " + (cls || ""), text);
}

function renderState(s) {
  setMode(s.mode, s.reason);
  $("clock").textContent = `${s.t.toFixed(1)} s`;

  // in-car screen
  const scr = $("screen");
  $("screenText").textContent = s.screen_text || "";
  $("screenCount").textContent = s.screen === "CHALLENGE" && s.countdown > 0 ? `${s.countdown.toFixed(0)} s` : "";
  scr.classList.toggle("warn", ["CHECK_TOUCH", "CHALLENGE", "THREAT_BEHIND", "START_REFUSED"].includes(s.screen));
  scr.classList.toggle("stop", ["STOPPING", "STOPPED"].includes(s.screen));

  // speed and cap
  const max = 140;
  $("speed").textContent = Math.round(s.speed);
  $("speedBar").style.width = `${Math.min(100, (s.speed / max) * 100)}%`;
  const cap = $("cap"), mark = $("capMark");
  if (s.cap === null || s.cap === undefined) {
    cap.textContent = "none";
    cap.classList.remove("active");
    mark.style.display = "none";
  } else {
    cap.textContent = `${Math.round(s.cap)} km/h`;
    cap.classList.add("active");
    mark.style.display = "block";
    mark.style.left = `${Math.min(100, (s.cap / max) * 100)}%`;
  }

  // pills
  const p = $("pills");
  p.replaceChildren(
    pill(s.engine ? "Engine on" : "Engine off", s.engine ? "on" : ""),
    pill(s.lockout ? "Engine locked out" : "Engine allowed", s.lockout ? "bad" : ""),
    pill(s.unlocked ? "Doors unlocked" : "Doors normal", s.unlocked ? "good" : ""),
    pill("Hazards", s.hazards ? "warn" : ""),
    pill("Horn", s.horn ? "warn" : ""),
    pill("Siren", s.siren ? "bad" : ""),
    pill("Rec 360°", s.rec_outside ? "bad" : ""),
    pill("Rec cabin", s.rec_cabin ? "bad" : ""),
    pill("Rec audio", s.rec_audio ? "bad" : ""),
    pill("Trap armed", s.armed ? "warn" : ""),
    pill(s.signal ? "Signal OK" : "Signal jammed", s.signal ? "good" : "bad"),
    pill(s.gps ? "GPS OK" : "GPS jammed", s.gps ? "good" : "bad"),
    pill(s.owner_inside ? "Owner may be inside" : "No owner inside", s.owner_inside ? "warn" : ""),
  );
  $("queued").textContent = s.queued > 0 ? `${s.queued} waiting for signal` : "";

  // distance
  const need = st.timing === "real" ? 1000 : 150;
  const d = s.depart_m || 0;
  $("depart").textContent = d >= 1000 ? `${(d / 1000).toFixed(2)} km` : `${Math.round(d)} m`;
  $("departNeed").textContent = `needs ${need >= 1000 ? "1 km" : need + " m"}`;
  const bar = $("departBar");
  bar.style.width = `${Math.min(100, (d / need) * 100)}%`;
  bar.classList.toggle("done", d >= need);

  renderSeats(s);
  renderEvidence(s.evidence, s.evidence_ok);
  if (s.violations > 0) setRules(s.violations);
  if (Number.isFinite(s.lat) && Number.isFinite(s.lon) && (s.lat !== 0 || s.lon !== 0)) {
    const last = st.trail[st.trail.length - 1];
    if (!last || last[0] !== s.lat || last[1] !== s.lon) st.trail.push([s.lat, s.lon, s.mode]);
    if (st.trail.length > 4000) st.trail.shift();
  }
  st.lastState = s;
  drawMap();
}

function setRules(n) {
  const r = $("rules");
  r.textContent = `14 safety rules · ${n} broken`;
  r.className = "badge " + (n > 0 ? "bad" : "ok");
}

function renderSeats(s) {
  const g = $("seatG");
  const ns = "http://www.w3.org/2000/svg";
  g.replaceChildren();
  SEATS.forEach((seat, i) => {
    const kg = s.seats ? s.seats[i] : 0;
    const taken = kg >= 10;
    const r = document.createElementNS(ns, "rect");
    r.setAttribute("x", seat.x); r.setAttribute("y", seat.y);
    r.setAttribute("width", 64); r.setAttribute("height", 40); r.setAttribute("rx", 9);
    let cls = "seat";
    if (taken) {
      cls += " taken";
      if (i === 0 && s.mode === "NORMAL") cls += " owner";
      if (i === 0 && ["SUSPECT", "CHALLENGE", "SAFE_STOP", "IMMOBILISED"].includes(s.mode)) cls += " stranger";
    }
    r.setAttribute("class", cls);
    g.appendChild(r);
    const t = document.createElementNS(ns, "text");
    t.setAttribute("x", seat.x + 32); t.setAttribute("y", seat.y + 19);
    t.setAttribute("class", "seat-kg");
    t.textContent = taken ? `${Math.round(kg)} kg` : "";
    g.appendChild(t);
    const n = document.createElementNS(ns, "text");
    n.setAttribute("x", seat.x + 32); n.setAttribute("y", seat.y + 33);
    n.setAttribute("class", "seat-name");
    n.textContent = seat.name;
    g.appendChild(n);
    // door on the outside edge
    const d = document.createElementNS(ns, "line");
    const top = seat.y < 80;
    const y = top ? 22 : 168;
    d.setAttribute("x1", seat.x + 4); d.setAttribute("x2", seat.x + 60);
    d.setAttribute("y1", y); d.setAttribute("y2", y);
    d.setAttribute("class", "door" + (s.doors && s.doors[i] ? " open" : ""));
    g.appendChild(d);
  });
  $("bootR").setAttribute("class", "boot" + (s.boot ? " person" : ""));
  $("bootT").textContent = s.boot ? "person!" : "boot";
}

function renderEvidence(e, ok) {
  if (!e) return;
  const dl = $("evidence");
  const rows = [
    ["Faces outside", `${e.outside_faces} of ${e.outside_people}`],
    ["Wearing masks", e.masked],
    ["Weapons seen", e.armed ?? 0],
    ["Faces in cabin", e.cabin_faces],
    ["Cabin audio", `${e.audio_s} s`],
    ["Getaway car", e.plate ? `${e.plate} ${e.car_colour || ""}`.trim() : "not read yet"],
    ["Clothing", e.clothing || "—"],
    ["Ready to send", ok ? "yes" : "not yet"],
  ];
  dl.replaceChildren(...rows.flatMap(([k, v]) => [el("dt", "", k), el("dd", "", String(v))]));
}

/* ---- map ---------------------------------------------------------------- */

function drawMap() {
  const c = $("map");
  const ctx = c.getContext("2d");
  const W = c.width, H = c.height, pad = 30;
  ctx.clearRect(0, 0, W, H);

  // faint grid like city blocks
  ctx.strokeStyle = "#16212c";
  ctx.lineWidth = 1;
  for (let x = 0; x < W; x += 40) { ctx.beginPath(); ctx.moveTo(x, 0); ctx.lineTo(x, H); ctx.stroke(); }
  for (let y = 0; y < H; y += 40) { ctx.beginPath(); ctx.moveTo(0, y); ctx.lineTo(W, y); ctx.stroke(); }

  const pts = st.trail;
  if (pts.length === 0) {
    ctx.fillStyle = "#5f6c7c";
    ctx.font = "14px system-ui";
    ctx.textAlign = "center";
    ctx.fillText("Waiting for GPS…", W / 2, H / 2);
    return;
  }
  let minLa = Infinity, maxLa = -Infinity, minLo = Infinity, maxLo = -Infinity;
  for (const [la, lo] of pts) {
    minLa = Math.min(minLa, la); maxLa = Math.max(maxLa, la);
    minLo = Math.min(minLo, lo); maxLo = Math.max(maxLo, lo);
  }
  const midLa = (minLa + maxLa) / 2;
  const kx = Math.cos(midLa * Math.PI / 180);
  const spanX = Math.max((maxLo - minLo) * kx, 0.002);
  const spanY = Math.max(maxLa - minLa, 0.002);
  const scale = Math.min((W - 2 * pad) / spanX, (H - 2 * pad) / spanY);
  const cx = (minLo + maxLo) / 2, cy = midLa;
  const P = (la, lo) => [W / 2 + (lo - cx) * kx * scale, H / 2 - (la - cy) * scale];

  // the trail, coloured by mode
  ctx.lineWidth = 4;
  ctx.lineCap = "round";
  for (let i = 1; i < pts.length; i++) {
    const [a, b] = [P(pts[i - 1][0], pts[i - 1][1]), P(pts[i][0], pts[i][1])];
    ctx.strokeStyle = (MODES[pts[i][2]] || MODES.PARKED)[0];
    ctx.beginPath(); ctx.moveTo(a[0], a[1]); ctx.lineTo(b[0], b[1]); ctx.stroke();
  }

  // where the owner was left
  if (st.ownerSpot) {
    const [x, y] = P(st.ownerSpot[0], st.ownerSpot[1]);
    ctx.fillStyle = "#2fbf71";
    ctx.beginPath(); ctx.arc(x, y, 7, 0, Math.PI * 2); ctx.fill();
    ctx.font = "12px system-ui"; ctx.textAlign = "left";
    ctx.fillText("Owner left here", x + 10, y + 4);
  }

  // the car now
  const [la, lo] = pts[pts.length - 1];
  const [x, y] = P(la, lo);
  const colour = (MODES[st.mode] || MODES.PARKED)[0];
  ctx.fillStyle = colour + "44";
  ctx.beginPath(); ctx.arc(x, y, 16, 0, Math.PI * 2); ctx.fill();
  ctx.fillStyle = colour;
  ctx.beginPath(); ctx.arc(x, y, 7, 0, Math.PI * 2); ctx.fill();
  ctx.strokeStyle = "#fff"; ctx.lineWidth = 2; ctx.stroke();
}

/* ---- feeds -------------------------------------------------------------- */

function logLine(t, html) {
  const li = el("li");
  li.appendChild(el("span", "t", `${t.toFixed(1)}s`));
  for (const part of html) li.appendChild(part);
  const log = $("log");
  log.prepend(li);
  while (log.children.length > 80) log.lastChild.remove();
}

function addAlert(a) {
  if (!a.kind) return;
  const feed = $("alerts");
  if (a.kind === "LOCATION") {
    st.locations++;
    if (!st.locRow || !st.locRow.isConnected) {
      st.locRow = el("li", "INFO");
      feed.prepend(st.locRow);
    }
    const k = el("div", "k");
    k.append(el("span", "", "LIVE LOCATION"), el("span", "st " + a.status, `${st.locations} updates`));
    st.locRow.replaceChildren(k, el("div", "tx", "Sent to the tracker every few seconds while the car is hijacked."));
    return;
  }
  const li = el("li", a.sev);
  const k = el("div", "k");
  k.append(el("span", "", a.kind.replaceAll("_", " ")), el("span", "st " + a.status, a.status));
  const dests = el("div", "dests");
  (a.to || []).forEach((d) => dests.appendChild(el("span", "", DEST[d] || d)));
  (a.channels || []).forEach((c) => dests.appendChild(el("span", "chan", c)));
  li.append(k, el("div", "tx", `${a.raised.toFixed(1)}s · ${a.text}`), dests);
  if (a.why && a.why.length) {
    const why = el("div", "why");
    why.appendChild(el("span", "lbl", "Why:"));
    a.why.forEach((w) => why.appendChild(el("span", "", w)));
    li.appendChild(why);
  }
  const key = `${a.kind}@${Number(a.raised).toFixed(2)}`;
  st.alertRows.set(key, li);
  if (st.sigs.has(key)) { stampSignature(li, st.sigs.get(key)); st.sigs.delete(key); }
  feed.prepend(li);
  while (feed.children.length > 40) feed.lastChild.remove();
}

function resetView(hello) {
  st.trail = [];
  st.ownerSpot = null;
  st.locations = 0;
  st.locRow = null;
  st.alertRows.clear();
  st.sigs.clear();
  st.signed = 0;
  st.timing = hello.timing || "demo";
  $("alerts").replaceChildren();
  $("log").replaceChildren();
  setRules(0);
  const plat = $("platform");
  plat.textContent = hello.platform || hello.source;
  plat.className = "badge" + (hello.source === "qnx" ? " qnx" : "");
  $("timing").textContent = `${st.timing} timing`;
}

/* ---- the stream --------------------------------------------------------- */

function handle(m) {
  switch (m.ev) {
    case "hello":
      resetView(m);
      break;
    case "state":
      renderState(m);
      break;
    case "caption":
      $("caption").textContent = m.text;
      st.lastCaption = Date.now();
      logLine(m.t, [el("b", "", m.text)]);
      break;
    case "mode": {
      logLine(m.t, [el("b", "", `${m.from} → ${m.to}`), document.createTextNode(` · ${REASONS[m.reason] || m.reason}`)]);
      const s = st.lastState;
      if (!st.ownerSpot && s && ["CHECK_TOUCH", "SUSPECT", "TRACK_ONLY"].includes(m.to)) {
        st.ownerSpot = [s.lat, s.lon];
      }
      setMode(m.to, m.reason);
      break;
    }
    case "alert":
      addAlert(m);
      break;
    case "announce":
      say(m.text);
      logLine(m.t, [el("b", "", "Car says: "), document.createTextNode(`"${m.text}"`)]);
      break;
    case "thumb":
      logLine(m.t, [el("b", "", "Thumb: "), document.createTextNode(m.thumb)]);
      break;
    case "boxin_warning":
      logLine(m.t, [el("b", "", "Box-in seen behind"), document.createTextNode(" · pre-alert, recording, trap armed")]);
      break;
    case "spray":
      logLine(m.t, [el("b", "", "Pepper spray fired"), document.createTextNode(" (simulated, owner's 2 s hold)")]);
      say("Pepper spray fired by the passenger window (simulated).");
      break;
    case "violation":
      setRules(1);
      logLine(m.t, [el("b", "", "SAFETY RULE BROKEN: "), document.createTextNode(m.why)]);
      break;
    case "latency": {
      $("latCard").hidden = false;
      const dl = $("latency");
      let dd = dl.querySelector(`[data-k="${CSS.escape(m.what)}"]`);
      if (!dd) {
        dd = el("dd");
        dd.dataset.k = m.what;
        dl.append(el("dt", "", m.what.replaceAll("_", " ")), dd);
      }
      dd.textContent = m.us >= 1000 ? `${(m.us / 1000).toFixed(2)} ms` : `${m.us.toFixed(1)} µs`;
      break;
    }
    case "error":
      toast(m.why);
      break;
    case "recorder":
      onRecorder(m);
      break;
    case "signed":
      onSigned(m);
      break;
    case "stored":
      setRecorderFacts({ rows: m.rows });
      break;
    case "report": {
      const to = (m.sent_to || []).map((d) => DEST[d] || d).join(", ");
      logLine(m.t || 0, [el("b", "", `Incident report ${m.case}`),
        document.createTextNode(` · signed, sent to ${to} by ${(m.channels || []).join(" and ")}`)]);
      break;
    }
    default:
      if (m.ev && m.t !== undefined) logLine(m.t, [el("b", "", m.ev.replaceAll("_", " "))]);
  }
}

function connect() {
  const es = new EventSource("/events");
  es.onopen = () => $("conn").classList.add("live");
  es.onerror = () => $("conn").classList.remove("live");
  es.onmessage = (e) => {
    let m;
    try { m = JSON.parse(e.data); } catch (err) { return; }
    handle(m);
  };
}

/* ---- controls ----------------------------------------------------------- */

function buildScenarios() {
  const box = $("scenarios");
  for (const [id, name] of SCENARIOS) {
    const b = el("button");
    b.append(el("b", "", id), document.createTextNode(name));
    b.addEventListener("click", () => {
      box.querySelectorAll("button").forEach((x) => x.classList.remove("playing"));
      b.classList.add("playing");
      $("caption").textContent = "";
      send(`scenario ${id}`);
    });
    box.appendChild(b);
  }
}

function wireControls() {
  document.querySelectorAll("[data-cmd]").forEach((b) =>
    b.addEventListener("click", () => send(b.dataset.cmd)));

  document.querySelectorAll(".toggle").forEach((b) =>
    b.addEventListener("click", () => {
      const on = !b.classList.contains("on");
      b.classList.toggle("on", on);
      send(on ? b.dataset.on : b.dataset.off);
    }));

  const drive = $("drive");
  let driveTimer = 0;
  drive.addEventListener("input", () => {
    $("driveOut").textContent = drive.value;
    clearTimeout(driveTimer);
    driveTimer = setTimeout(() => send(`drive ${drive.value}`), 120);
  });

  // Panic: press = silent alert, hold 2 s = spray. The car decides; the
  // ring only shows how long you have held.
  const panic = $("panic");
  let held = false, t0 = 0, raf = 0;
  const ring = () => {
    const pct = Math.min(100, ((performance.now() - t0) / 2000) * 100);
    $("panicRing").style.setProperty("--hold", `${pct}%`);
    if (held) raf = requestAnimationFrame(ring);
  };
  const down = (e) => {
    e.preventDefault();
    if (held) return;
    held = true; t0 = performance.now();
    panic.classList.add("down");
    send("panic down");
    raf = requestAnimationFrame(ring);
  };
  const up = () => {
    if (!held) return;
    held = false;
    cancelAnimationFrame(raf);
    panic.classList.remove("down");
    $("panicRing").style.setProperty("--hold", "0%");
    send("panic up");
  };
  panic.addEventListener("pointerdown", down);
  panic.addEventListener("pointerup", up);
  panic.addEventListener("pointerleave", up);
  panic.addEventListener("pointercancel", up);
  panic.addEventListener("keydown", (e) => { if (e.key === " " || e.key === "Enter") down(e); });
  panic.addEventListener("keyup", (e) => { if (e.key === " " || e.key === "Enter") up(); });
}

buildScenarios();
wireControls();
drawMap();
connect();
