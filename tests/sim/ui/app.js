"use strict";
/* Shows what the firmware reports and sends commands to it. It decides nothing: limits, faults, run
   states and refusals all come from the C code behind bridge.py. */

const $ = id => document.getElementById(id);
const chart = new ThermalChart($("chart"));

const NEXT_SYSTEMS = [["run_logger", "P4"], ["profile_store", "P6"],
  ["access_control", "P6"], ["gui", "P6"], ["storage", "P6"]];
const IDLE_WINDOW_S = { sim: 120, board: 1200, link: 1200 }; /* how much of an idle oven the chart keeps */
const MAX_POINTS = 7200;
const MAX_LOG = 300;
const MAX_TICKS = 60;

/* What to do about a refusal, in plain words. */
const REFUSED = {
  NOT_PERMITTED: "Only an ADMIN may do this.",
  RUN_STATE_CONFLICT: "Not possible in the current run state.",
  SETTINGS_LOCKED: "Settings are locked during a run.",
  HEAT_NOT_ALLOWED: "The heater is held OFF. Clear or reset the faults first.",
  SENSOR_NOT_READY: "There is no valid temperature.",
  PROFILE_INVALID: "The profile is empty or has a value that is not allowed.",
  PROFILE_OUT_OF_RANGE: "The profile does not fit the safety limits in force.",
  VALUE_OUT_OF_RANGE: "The value is outside the allowed range.",
  CAL_OUT_OF_RANGE: "The offset is outside the allowed range.",
  BUSY: "The oven is busy. Try again.",
  STALE_COMMAND: "It was held up on the way. Try again.",
  LIMIT_OUT_OF_RANGE: "Limits can only be made stricter than the build, down to a floor.",
};

let boot = null;
let frame = null;
let pacing = { mode: "sim", speed: 10, paused: false };
let ram = null; /* the custom profile saved in the firmware */
let points = []; /* one frame per second */
let origin = 0; /* the chart's time zero, in ms since power-up */
let runSeen = false; /* the chart shows a run, not an idle oven */
let log = [];
let ticks = []; /* the 1 Hz messages, kept apart so that they never push out the others */
let logCount = 0;
let picked = 1;
let ran = 0; /* the profile of the last run */
let shownSettings = {};
let linkUp = true; /* false: the board does not answer, and what is shown is old */
let live = false; /* past the backlog: from here on, events may pop up */

/* --- Helpers ---------------------------------------------------------------------------------- */

const num = (v, digits) => (v === null || v === undefined ? "--" : v.toFixed(digits));
const signed = (v, digits) => (v >= 0 ? "+" : "") + v.toFixed(digits);
const hex = mask => "0x" + mask.toString(16).toUpperCase().padStart(4, "0");
const clock = ms => {
  const s = Math.floor(ms / 1000);
  return `${String(Math.floor(s / 60)).padStart(2, "0")}:${String(s % 60).padStart(2, "0")}`;
};

function el(tag, className, ...children) {
  const node = document.createElement(tag);
  if (className) node.className = className;
  node.append(...children);
  return node;
}

/* The numbers change ten times a second; touch the page only where something is different. */
function text(id, value) {
  const node = $(id);
  if (node.textContent !== value) node.textContent = value;
}

/* Rebuild a list only when its content changed, so a click never lands on a replaced button. */
const built = {};
function rebuild(id, key, build) {
  const k = JSON.stringify(key);
  if (built[id] === k) return;
  built[id] = k;
  $(id).replaceChildren(...build());
}

function toast(message, level = "info") {
  const node = el("p", level, message);
  $("toasts").append(node);
  while ($("toasts").children.length > 3) $("toasts").firstChild.remove();
  setTimeout(() => node.remove(), 4500);
}

async function send(line) {
  if (pacing.mode === "board") return; /* view only; the bridge refuses commands too */
  if (pacing.mode === "link" && line.startsWith("start") &&
      !confirm("This starts a run on the REAL board and switches its heater output on.\n\nOnly continue if it is safe to heat, and stay with it.")) return;
  try {
    const reply = await fetch("/cmd", { method: "POST", headers: { "X-Reflow-Sim": "1" }, body: line });
    if (reply.status === 400) toast(`Not a command: ${line}`, "warn");
  } catch {
    toast("The simulator does not answer. Is scripts/test.sh --sim-ui still running?", "err");
  }
}

function profileById(id) {
  if (!boot) return null;
  return id === boot.ram_id ? ram : boot.profiles.find(p => p.id === id) || null;
}

/* --- Messages --------------------------------------------------------------------------------- */

function onReset() {
  frame = null;
  ram = null;
  points = [];
  origin = 0;
  runSeen = false;
  shownSettings = {};
  ran = 0;
  if (boot && picked === boot.ram_id) picked = boot.profiles[0].id; /* its slot is empty again */
}

function onFrame(f) {
  if (f.run) ran = f.profile || 0;
  if (f.run && !(frame && frame.run)) {
    /* A run starts: it becomes time zero. */
    const start = f.t - (f.run_ms || 0);
    points = [];
    origin = start;
    runSeen = true;
  }
  if (f.pt) {
    points.push(f);
    if (!runSeen && points.length > IDLE_WINDOW_S[pacing.mode]) points.shift();
    if (points.length > MAX_POINTS) points.shift();
  }
  frame = f;
}

function onLog(m) {
  m.n = logCount++;
  const list = m.kind === "tick" ? ticks : log;
  list.push(m);
  if (list.length > (list === ticks ? MAX_TICKS : MAX_LOG)) list.shift();
  if (!live) return;
  if (m.name === "CommandRejected") {
    const [command, why] = m.text.split(/: |, /);
    toast(`${command} refused. ${REFUSED[why] || why}`, "warn");
    /* Locked: show the values that still apply. Out of range: leave them, so they can be corrected. */
    if (["RUN_STATE_CONFLICT", "SETTINGS_LOCKED"].includes(why)) shownSettings = {};
  } else if (m.level === "err" || ["Faults", "Input"].includes(m.name) || (m.name === "Board" && m.level === "warn")) {
    toast(`${m.name}: ${m.text}`, m.level);
  } else if (m.level === "ok" && m.name !== "HealthChanged") {
    toast(`${m.name}: ${m.text}`, "ok");
  }
}

function receive(messages) {
  let logs = false;
  for (const m of messages) {
    if (m.type === "reset") onReset();
    else if (m.type === "boot") { boot = m; showBoot(); }
    else if (m.type === "pacing") { pacing = m; showPacing(); }
    else if (m.type === "profile") ram = m.profile;
    else if (m.type === "link") linkUp = m.up;
    else if (m.type === "frame") onFrame(m);
    else if (m.type === "log") { onLog(m); logs = logs || m.kind !== "tick" || !$("hide-ticks").checked; }
  }
  if (logs || !live) showLog();
  if (frame && boot) show();
  else if (!frame) {
    text("state-pill", "WAITING FOR DATA");
    $("state-pill").className = "pill mono";
  }
  document.body.classList.toggle("stale", !linkUp);
  if (!linkUp) {
    text("state-pill", "BOARD DOES NOT ANSWER");
    $("state-pill").className = "pill mono err";
  }
}

function connect() {
  const source = new EventSource("/events");
  let first = true;
  source.onmessage = e => {
    if (first) { /* the backlog; the bridge sends all of it again after a reconnect */
      live = false;
      linkUp = true; /* unless the backlog says otherwise */
      log = [];
      ticks = [];
      Object.keys(built).forEach(k => delete built[k]);
    }
    receive(JSON.parse(e.data));
    first = false;
    live = true;
  };
  source.onerror = () => {
    first = true;
    document.body.classList.add("stale");
    text("state-pill", "NO CONNECTION");
    $("state-pill").className = "pill mono err";
  };
}

/* --- Things that change rarely ---------------------------------------------------------------- */

function range(input, min, max) {
  input.min = min;
  input.max = max;
}

function showBoot() {
  const [f4, f3, f2] = [$("f4"), $("f3"), $("f2")];
  [f4, f3, f2].forEach((input, i) => {
    range(input, boot.limit_min[i], boot.limit_max[i]);
    input.closest("label").querySelector(".hint").textContent = `${boot.limit_min[i]}–${boot.limit_max[i]}`;
  });
  range($("window"), boot.window_min, boot.window_max);
  text("window-range", `${boot.window_min}–${boot.window_max}`);
  range($("cal"), -boot.cal_max, boot.cal_max);
  text("cal-range", `±${boot.cal_max} °C`);
  text("ram-id", String(boot.ram_id));
  text("k-power", `${boot.power_w} W`);
  text("ram-hint", `Up to ${boot.max_segments} segments. The firmware adds the cool-down to ${boot.cool_c} °C.`);
  const x = boot.fixed;
  const lines = [
    ["F5", `heater not refreshed for ${x.f5_ms / 1000} s`],
    ["F15", `less than ${x.f15_c} °C rise in ${x.f15_ms / 1000} s at ${x.f15_duty} % duty or more`],
    ["F16", `${x.f16_c} °C rise within ${x.f16_ms / 1000} s while OFF, after ${x.f16_grace_ms / 1000} s of leftover heat`],
  ];
  $("fixed-limits").replaceChildren(
    ...lines.map(([label, what]) => el("div", "", el("dt", "", label), " ", el("dd", "", what))),
    el("div", "", "F5, F15 and F16 are fixed in the build."));
}

function showPacing() {
  document.body.dataset.source = pacing.mode;
  text("mode-tag", { sim: "SIM", board: "REAL BOARD", link: "REAL BOARD · CONTROL" }[pacing.mode]);
  document.querySelectorAll("fieldset").forEach(f => { f.disabled = pacing.mode === "board"; });
  document.querySelectorAll("[data-speed]").forEach(b =>
    b.classList.toggle("active", Number(b.dataset.speed) === pacing.speed));
  $("btn-pause").querySelector("span").textContent = pacing.paused ? "Resume" : "Pause";
  $("btn-pause").querySelector("use").setAttribute("href", pacing.paused ? "#i-play" : "#i-pause");
  $("cli-input").placeholder = `start sac305 | override 190 | ${pacing.mode === "sim" ? "inject open" : "abort"} | reset_fault`;
  chart.show.element = pacing.mode === "sim" && $("show-element").checked;
}

/* --- The live screen -------------------------------------------------------------------------- */

function show() {
  if (frame.selected) picked = frame.selected;
  if (frame.run) picked = frame.profile || picked;
  showHeader();
  showKpis();
  showProfiles();
  showFaults();
  showSettings();
  showHealth();
  showChart();
}

function activeFaults() {
  return boot.faults.filter(f => frame.mask & (1 << f.code));
}

function ssrShare() {
  /* From the pin's own ON time, over the last 4 seconds. */
  const old = points[Math.max(0, points.length - 5)];
  if (!old || frame.ssr_on_ms === undefined || frame.t <= old.t) return frame.ssr ? 1 : 0;
  return (frame.ssr_on_ms - old.ssr_on_ms) / (frame.t - old.t);
}

function showHeader() {
  const faults = activeFaults();
  const pill = $("state-pill");
  text("state-pill", faults.length ? `FAULT · ${frame.state}` : frame.state + (frame.tuning ? " · TUNING" : ""));
  const tone = faults.length || frame.state === "ABORTED" ? "err"
    : frame.state === "COMPLETED" ? "ok" : frame.heating || frame.duty > 0 ? "warn" : "";
  pill.className = `pill mono ${tone}`;
  text("ssr-text", frame.ssr ? "ON" : "OFF");
  $("ssr-dot").classList.toggle("on", frame.ssr);
  $("ssr-share").style.width = `${Math.round(100 * Math.min(1, ssrShare()))}%`;
  $("banner").hidden = faults.length === 0;
  if (faults.length) {
    const names = faults.map(f => `${f.label} ${f.name}`).join(", ");
    text("banner-text", `Heater held OFF by safety_monitor: ${names}`);
  }
}

function showKpis() {
  const f = frame, valid = f.validity === "VALID";
  text("k-temp", valid ? num(f.temp, 2) : "--");
  text("k-temp-sub", !valid ? "No valid reading" : f.raw !== undefined ? `Raw ${num(f.raw, 2)} · Cal ${signed(f.cal, 2)}` : `Cold end ${num(f.cjc, 2)}`);
  text("k-validity", f.validity);
  $("k-validity").className = `mono ${valid ? "ok-text" : "err-text"}`;
  text("k-set", num(f.set, 1));
  const p = profileById(f.run ? f.profile : picked);
  text("k-set-sub", !f.run ? "No run" : f.profile ? `${p ? p.name : "Custom"} · ${f.heating ? `segment ${f.segment + 1}` : "cooling"}` : f.state);
  $("k-ovr").hidden = !f.overridden;
  text("k-element", num(f.element, 1));
  text("k-element-sub", f.element === undefined ? "Not measured" : `${signed(f.element - f.chamber, 1)} vs chamber`);
  text("k-duty", num(f.duty, 1));
  text("k-window", f.window ? `${f.window} ms` : "");
  text("k-duty-sub", `SSR ON ${Math.round(100 * ssrShare())} %`);
  text("k-slope", valid && f.slope !== undefined ? signed(f.slope, 2) : "--");
  text("k-slope-sub", !valid || f.slope === undefined ? "" : `${signed(f.slope * 60, 0)} °C/min`);
  text("k-f3", f.limits ? `F3 ≤${(f.limits[1] / 60).toFixed(1)}` : "");
  text("k-state", f.state);
  text("k-time", clock(f.run_ms === undefined ? (f.run ? f.t - origin : 0) : f.run_ms));
  text("k-time-sub", `Up ${clock(f.t)}` + (f.peak ? ` · Peak ${f.peak.toFixed(1)}°` : ""));
}

function showProfiles() {
  const usable = id => !frame.usable || frame.usable[id - 1];
  const ids = [...boot.profiles.map(p => p.id), boot.ram_id];
  const label = id => {
    const p = profileById(id);
    if (!p) return `${id}: Custom (empty)`;
    const peak = Math.max(...p.segments.map(s => s.target));
    return `${id}: ${p.name} (${peak} °C)${usable(id) ? "" : " - outside limits"}`;
  };
  rebuild("profile", ids.map(label), () => ids.map(id => {
    const option = el("option", "", label(id));
    option.value = id;
    return option;
  }));
  if ($("profile").value !== String(picked) && document.activeElement !== $("profile")) $("profile").value = picked;

  rebuild("profile-list", ids.map(label), () => ids.map(id => {
    const p = profileById(id);
    const state = !p ? ["EMPTY", ""] : usable(id) ? ["READY", "ok"] : ["OUTSIDE LIMITS", "err"];
    const what = p ? p.segments.map(s => s.target).join(" → ") + ` °C → cool` : "Save one above";
    return el("div", "", el("span", "", `${id}: ${p ? p.name : "Custom"} `, el("span", "mono hint", what)),
      el("span", `badge mono ${state[1]}`, state[0]));
  }));
  if (frame.max_target) {
    text("profile-limits", `up to ${frame.max_target} °C, ${frame.max_ramp.toFixed(1)} °C/s`);
    text("override-max", `up to ${frame.max_target} °C`);
    $("override").max = frame.max_target;
  }

  const p = profileById(frame.run && frame.profile ? frame.profile : picked);
  if (!p || pacing.mode === "board") {
    text("plan-summary", pacing.mode === "board" ? "Not reported over serial" : "The custom profile is empty");
    rebuild("plan", null, () => []);
    return;
  }
  text("plan-summary", `${p.name} · ${p.segments.length} heating segment${p.segments.length > 1 ? "s" : ""} + cool`);
  const at = frame.run ? frame.segment : frame.state === "COMPLETED" && p.id === ran ? p.segments.length + 1 : -1;
  const target = frame.overridden ? frame.target : null;
  rebuild("plan", [p, at, target], () => {
    const cards = [...p.segments, { phase: "COOL", target: boot.cool_c }];
    return cards.map((s, i) => {
      const cool = i === p.segments.length;
      const overridden = i === at && target !== null;
      return el("div", `seg mono ${i === at ? "active" : i < at ? "done" : ""}`,
        el("div", "", el("span", "", s.phase), el("span", "muted", cool ? "AUTO" : `#${i + 1}`)),
        el("strong", overridden ? "warn-text" : "", `${cool ? "≤ " : ""}${overridden ? target : s.target} °C`),
        el("small", "", cool ? "heater OFF" : `${s.ramp} °C/s · hold ${s.hold} s`));
    });
  });
}

function showFaults() {
  text("mask", hex(frame.mask));
  $("mask").className = `badge mono ${frame.mask ? "err" : ""}`;
  rebuild("fault-list", [frame.mask, frame.latched], () => {
    const faults = activeFaults();
    if (!faults.length) return [el("div", "fault none", "No faults")];
    return faults.map(f => el("div", "fault",
      el("div", "", el("b", "mono err-text", f.label), " ", el("span", "mono", `${f.name} (${f.code})`), el("p", "", f.text)),
      frame.latched & (1 << f.code) ? el("span", "badge mono err", "NEEDS ResetFault") : el("span", "badge mono", "ACTIVE")));
  });
  document.querySelectorAll("[data-inject]").forEach(b =>
    b.classList.toggle("active", (frame.inject || []).includes(b.dataset.inject)));
}

/* Follow the firmware's value, but never overwrite what someone is about to send. */
function follow(id, value) {
  if (value === undefined || shownSettings[id] === value) return;
  shownSettings[id] = value;
  $(id).value = value;
}

function showSettings() {
  if (!frame.gains) return;
  ["kp", "ki", "kd"].forEach((id, i) => follow(id, frame.gains[i]));
  follow("window", frame.window);
  ["f4", "f3", "f2"].forEach((id, i) => follow(id, frame.limits[i]));
  follow("cal", frame.cal);
  text("cal-now", `now ${signed(frame.cal, 2)} °C`);
  const tuning = frame.run && frame.tuning && frame.role === "ADMIN";
  text("pid-lock", !frame.run ? "EDITABLE" : tuning ? "GAINS EDITABLE" : "LOCKED IN RUN");
  $("pid-lock").className = `badge mono ${!frame.run || tuning ? "ok" : ""}`;
  document.querySelectorAll(".run-lock").forEach(b => { b.textContent = frame.run ? "LOCKED IN RUN" : ""; });
  const blocked = boot.profiles.filter(p => !frame.usable[p.id - 1]).map(p => p.name);
  text("limits-hint", blocked.length ? `A default profile is set outside the allowed range: ${blocked.join(", ")}`
    : `Profiles may reach ${frame.max_target} °C and ${frame.max_ramp.toFixed(1)} °C/s.`);
  $("limits-hint").className = blocked.length ? "small-text warn-text" : "hint";
  if ($("role").value !== frame.role.toLowerCase() && document.activeElement !== $("role")) $("role").value = frame.role.toLowerCase();
}

function showHealth() {
  const now = Object.entries(frame.health || {});
  rebuild("systems", now, () => [
    ...now.map(([name, state]) => el("div", "mono", el("b", "", name), el("span", state === "HEALTHY" ? "ok-text" : "warn-text", state))),
    ...NEXT_SYSTEMS.map(([name, phase]) => el("div", "mono planned", el("b", "", name), `planned · ${phase}`)),
  ]);
}

/* What these segments would do from here. A drawing aid only; the firmware computes its own. */
function preview(segments, startX, startC) {
  const line = [{ x: startX, set: startC }];
  let x = startX, c = startC;
  for (const s of segments) {
    x += Math.max(0, s.target - c) / s.ramp;
    c = Math.max(c, s.target);
    line.push({ x, set: c });
    x += s.hold;
    line.push({ x, set: c });
  }
  return line;
}

function showChart() {
  const at = t => (t - origin) / 1000;
  const xy = points.map(p => ({ x: at(p.t), temp: p.validity === "VALID" ? p.temp : null, set: p.set, element: p.element, duty: p.duty }));
  const now = at(frame.t);
  const p = profileById(picked);
  let ahead = [];
  if (p && pacing.mode !== "board") {
    if (!runSeen && frame.validity === "VALID") ahead = preview(p.segments, now, frame.temp);
    else if (frame.heating) {
      const [current, ...rest] = p.segments.slice(frame.segment);
      ahead = preview([{ ...current, target: frame.target }, ...rest], now, frame.set);
    }
  }
  const xMin = xy.length ? xy[0].x : now;
  const end = ahead.length ? ahead[ahead.length - 1].x : 0;
  chart.update({ points: xy, preview: ahead, xMin, xMax: Math.max(now, end, xMin + 60) });
  chart.xy = xy;
  if (hoverPx !== null) showHud();
}

/* --- Crosshair readout ------------------------------------------------------------------------ */

let hoverPx = null, hoverPy = 0;

function hideHud() {
  hoverPx = null;
  chart.hoverX = null;
  $("hud").hidden = true;
  chart.draw();
}

function showHud() {
  const x = chart.timeAt(hoverPx);
  if (x === null || !$("show-hud").checked) return hideHud();
  const xy = chart.xy || [], ahead = chart.data.preview;
  const last = xy[xy.length - 1];
  const past = last && x <= last.x + 1;
  let p = {};
  if (past) p = xy.reduce((a, b) => (Math.abs(b.x - x) < Math.abs(a.x - x) ? b : a));
  let set = p.set;
  if (!past) {
    const i = ahead.findIndex(q => q.x >= x);
    if (i > 0) {
      const a = ahead[i - 1], b = ahead[i];
      set = b.x === a.x ? b.set : a.set + (b.set - a.set) * (x - a.x) / (b.x - a.x);
    }
  }
  const unit = (v, d, u) => (v === null || v === undefined ? "--" : `${v.toFixed(d)} ${u}`);
  text("hud-time", `${x.toFixed(0)} s${past ? "" : " (plan)"}`);
  text("hud-temp", unit(p.temp, 2, "°C"));
  text("hud-set", unit(set, 1, "°C"));
  text("hud-element", unit(p.element, 1, "°C"));
  text("hud-duty", unit(p.duty, 1, "%"));
  const hud = $("hud"), wrap = $("chart-wrap");
  hud.hidden = false;
  const flip = hoverPx + 14 + hud.offsetWidth > wrap.clientWidth - 8;
  hud.style.left = `${Math.max(8, flip ? hoverPx - hud.offsetWidth - 14 : hoverPx + 14)}px`;
  hud.style.top = `${Math.max(4, Math.min(hoverPy - hud.offsetHeight / 2, wrap.clientHeight - hud.offsetHeight - 4))}px`;
  chart.hoverX = hoverPx;
  chart.draw();
}

$("chart-wrap").addEventListener("pointermove", e => {
  const box = $("chart").getBoundingClientRect();
  hoverPx = e.clientX - box.left;
  hoverPy = e.clientY - box.top;
  showHud();
});
$("chart-wrap").addEventListener("pointerleave", hideHud);

/* --- Event log -------------------------------------------------------------------------------- */

function showLog() {
  const box = $("log");
  const all = $("hide-ticks").checked ? log : [...log, ...ticks].sort((a, b) => a.n - b.n);
  const rows = all.slice(-150).reverse();
  const tone = m => (m.kind === "tick" ? "muted" : m.kind === "cmd" ? "" : `${m.level}-text`);
  box.replaceChildren(...rows.map(m => el("p", "",
    el("time", "", `${(m.t / 1000).toFixed(1).padStart(7)} s `),
    el("b", tone(m), `${m.kind === "cmd" ? "→ " : ""}${m.name}`), ` ${m.text}`)));
}

/* --- Custom profile editor -------------------------------------------------------------------- */

let draft = [
  { phase: "PREHEAT", target: 145, ramp: 1.4, hold: 0 },
  { phase: "SOAK", target: 175, ramp: 0.3, hold: 15 },
  { phase: "REFLOW", target: 230, ramp: 1.1, hold: 10 },
];

function showDraft() {
  const field = (s, key, step, name) => {
    const input = el("input", "mono");
    Object.assign(input, { type: "number", step, value: s[key], ariaLabel: name });
    input.addEventListener("input", () => { s[key] = input.value; });
    return input;
  };
  $("segments-edit").replaceChildren(...draft.map((s, i) => {
    const phase = el("select", "mono", ...["PREHEAT", "SOAK", "REFLOW"].map(p => el("option", "", p)));
    phase.value = s.phase;
    phase.ariaLabel = "Phase";
    phase.addEventListener("change", () => { s.phase = phase.value; });
    const remove = el("button", "", "×");
    remove.type = "button";
    remove.title = "Remove this segment";
    remove.addEventListener("click", () => {
      if (draft.length === 1) return toast("A profile needs at least one segment.", "warn");
      draft.splice(i, 1);
      showDraft();
    });
    return el("div", "seg-row", phase, field(s, "target", 5, "Target in °C"), field(s, "ramp", 0.1, "Ramp in °C/s"), field(s, "hold", 5, "Hold in s"), remove);
  }));
}

/* --- Controls --------------------------------------------------------------------------------- */

document.querySelectorAll('.tab input[type="number"]').forEach(input => {
  const box = el("div", input.classList.contains("w-num") ? "stepper fixed" : "stepper");
  const press = direction => {
    if (direction > 0) input.stepUp();
    else input.stepDown();
  };
  const button = (sign, direction, title) => {
    const b = el("button", "", sign);
    Object.assign(b, { type: "button", title, tabIndex: -1 });
    b.addEventListener("click", e => { e.preventDefault(); press(direction); });
    return b;
  };
  const label = input.closest("label");
  if (label) label.htmlFor = input.id; /* else clicking the label would press the first button */
  input.replaceWith(box);
  box.append(button("−", -1, "Less"), input, button("+", 1, "More"));
});

document.querySelectorAll("[data-tab]").forEach(tab => tab.addEventListener("click", () => {
  document.querySelectorAll("[data-tab]").forEach(t => {
    t.setAttribute("aria-selected", String(t === tab));
    $(`tab-${t.dataset.tab}`).hidden = t !== tab;
  });
}));

const on = (id, action) => $(id).addEventListener("click", action);
const value = id => $(id).value.trim();
document.querySelectorAll("[data-cmd]").forEach(b => b.addEventListener("click", () => send(b.dataset.cmd)));
document.querySelectorAll("[data-inject]").forEach(b => b.addEventListener("click", () => send(`inject ${b.dataset.inject}`)));
document.querySelectorAll("[data-speed]").forEach(b => b.addEventListener("click", () => send(`speed ${b.dataset.speed}`)));
on("btn-pause", () => send(pacing.paused ? "resume" : "pause"));
on("btn-tick", () => send("tick"));
on("btn-reset", () => send("reset"));
on("btn-b1", () => send("button"));
on("btn-start", () => send(`start ${picked}${$("tuning").checked ? " tuning" : ""}`));
on("btn-override", () => send(`override ${value("override")}`));
on("btn-pid", () => send(`pid ${value("kp")} ${value("ki")} ${value("kd")} ${value("window")}`));
on("btn-cal", () => send(`cal ${value("cal")}`));
on("btn-limits", () => send(`limits ${value("f4")} ${value("f3")} ${value("f2")}`));
on("btn-save", () => send(`save ${draft.map(s => [s.phase.toLowerCase(), s.target, s.ramp, s.hold].join(":")).join(" ")}`));
on("btn-add", () => {
  if (boot && draft.length >= boot.max_segments) return toast(`A profile has at most ${boot.max_segments} segments.`, "warn");
  draft.push({ ...draft[draft.length - 1] });
  showDraft();
});
on("btn-clear-log", () => { log = []; ticks = []; showLog(); });
$("hide-ticks").addEventListener("change", showLog);
$("role").addEventListener("change", e => { send(`role ${e.target.value}`); e.target.blur(); });
$("profile").addEventListener("change", e => {
  picked = Number(e.target.value);
  if (frame && !frame.run) {
    runSeen = false; /* back to the preview */
    points = points.slice(-IDLE_WINDOW_S[pacing.mode]);
  }
  send(`select ${picked}`);
  e.target.blur();
});
$("cli").addEventListener("submit", e => {
  e.preventDefault();
  const line = value("cli-input").toLowerCase();
  $("cli-input").value = "";
  if (line) send(line);
});

on("btn-theme", () => {
  const mode = document.body.dataset.mode === "dark" ? "light" : "dark";
  document.body.dataset.mode = mode;
  localStorage.setItem("reflow-sim-mode", mode);
  chart.draw();
});
if (localStorage.getItem("reflow-sim-mode") === "light") document.body.dataset.mode = "light";

$("show-hud").addEventListener("change", hideHud);
for (const [id, key] of [["show-element", "element"], ["show-duty", "duty"]]) {
  $(id).addEventListener("change", e => { chart.show[key] = e.target.checked; chart.draw(); });
}

on("btn-csv", () => {
  if (!points.length) return toast("There is nothing to export yet.");
  const cell = v => (v === null || v === undefined ? "" : v);
  const rows = points.map(p => [((p.t - origin) / 1000).toFixed(0), p.validity === "VALID" ? p.temp : null, p.set, p.element, p.duty, p.ssr ? 1 : 0, p.state, hex(p.mask)].map(cell).join(","));
  const link = el("a");
  link.href = URL.createObjectURL(new Blob([["time_s,chamber_c,setpoint_c,element_c,duty_pct,ssr,state,faults", ...rows].join("\n") + "\n"], { type: "text/csv" }));
  link.download = "reflow_run.csv";
  link.click();
  URL.revokeObjectURL(link.href);
});

showDraft();
connect();
