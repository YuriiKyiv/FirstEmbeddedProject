// Ізометрична фігура уроку: синтезатор C/D/E на зумері з тіком 50 мс.
// Збирання: node build.mjs [--light]  (потрібен набір anatomy: ANATOMY=/шлях/до/skills/anatomy)
import { writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { homedir } from "node:os";
import { fileURLToPath, pathToFileURL } from "node:url";

const HERE = dirname(fileURLToPath(import.meta.url));
const ANATOMY = process.env.ANATOMY ?? join(homedir(), ".claude/skills/anatomy");
const k = await import(pathToFileURL(join(ANATOMY, "kit/iso-kit.mjs")).href);
const { kitScript } = await import(pathToFileURL(join(ANATOMY, "scripts/inline-kit.mjs")).href);
const theme = process.argv.includes("--light") ? "light" : "dark";

const WIDTH = 640;
const HEIGHT = 400;

// ---- Модель (ті самі числа, що в прошивці) ----------------------------------
const TICK_MS = 50;
const NOTES = [
  { name: "C", hz: 262 },
  { name: "D", hz: 294 },
  { name: "E", hz: 330 },
];
const TAP_TICKS = 4;        // символ з клавіатури = 200 мс
const LED_TICKS = 10;       // світлодіод перемикається кожні 500 мс
const DIAL_TICKS = 20;      // оберт стрілки = 1 с = 20 тіків

// ---- План ------------------------------------------------------------------
const PLATE = { x: -120, y: -62, w: 240, d: 124, r: 8 };
const PLATE_H = 12;
const FOOT_H = 5;

const PCB = { x: -112, y: -54, w: 86, d: 34, r: 2 };
const PCB_Z = 3;
const PCB_TOP = PCB_Z + 1.6;
const PIN_X0 = PCB.x + 6;
const PIN_GAP = 3.4;
const PIN_Y = [PCB.y + 1.8, PCB.y + PCB.d - 1.8];

const KEY_X = [-46, 0, 46];
const KEY_Y = 30;
const KEY_BASE = 1.6;
const KEY_BODY_TOP = KEY_BASE + 4;
const CAP_R = 3.4;
const CAP_H = 3.4;
const CAP_TRAVEL = 1.6;

const BZ = [74, 4];
const BZ_R = 12;
const BZ_Z = 1.5;
const BZ_H = 13;
const BZ_TOP = BZ_Z + BZ_H;

const LED = [-96, -4];
const LED_R = 2.4;
const LED_H = 5;
const RES = { x: -112, y: -5.6, w: 8, d: 3.2, r: 1.4 };
const LED_PAD = { x: -114, y: -10, w: 22, d: 11, r: 1.2 };

const DIAL = [-84, 30];
const DIAL_R = 13;
const DIAL_Z = 7.5;
const DIAL_H = 6;
const DIAL_TOP = DIAL_Z + DIAL_H;

const P = k.fitProjection(
  [...k.boxCorners(PLATE, -PLATE_H - FOOT_H, 0), [BZ[0] + BZ_R, BZ[1], BZ_TOP + 2], [DIAL[0] - DIAL_R, DIAL[1], DIAL_TOP], [PCB.x, PCB.y, PCB_TOP + 4]],
  WIDTH,
  HEIGHT,
  { pad: 26, azimuth: 40, elevation: 32 },
);

const at = (point) => k.iso(point, P);
const S = (paths, style) => k.solidSvg(paths, style);
const L = (d, style) => k.lineSvg(d, style);
const D = (points, style) => k.dotsSvg(points, style);
const byDepth = (points) => [...points].sort((a, b) => k.depthOf([a[0], a[1], 0], P) - k.depthOf([b[0], b[1], 0], P));

// ---- Основа ------------------------------------------------------------------
function plate() {
  const out = [`<path class="iso-halo" d="${k.haloOf(PLATE, -PLATE_H - FOOT_H, PLATE_H, P)}"/>`];
  for (const [x, y] of byDepth(k.corners(PLATE, 22))) {
    out.push(S(k.cylinder(x, y, 7, -PLATE_H - FOOT_H, 1.6, P, 28), { tone: "lo" }));
    out.push(S(k.cylinder(x, y, 5.4, -PLATE_H - FOOT_H + 1.6, FOOT_H - 1.6, P, 28), { tone: "mid" }));
  }
  out.push(S(k.slabOf(PLATE, -PLATE_H, PLATE_H, P, 8, 1.6), { tone: "mid" }));
  out.push(L(k.planOutline(k.insetPlan(PLATE, 5), 0, P), { tone: "lo" }));
  const screws = k.corners(PLATE, 10);
  out.push(L(screws.map(([x, y]) => k.ring(x, y, 2.2, 0, P, 16)).join(""), { tone: "lo" }));
  out.push(D(screws.map(([x, y]) => at([x, y, 0])), { size: 0.5 }));
  // Лінійка вздовж переднього краю: поділка = 1 тік (50 мс), велика = 5 тіків
  const strip = { x: -108, y: PLATE.y + PLATE.d - 13, w: 216, d: 7, r: 1 };
  out.push(S(k.slabOf(strip, 0, 0.6, P, 3), { tone: "lo", crease: "none" }));
  const ticks = k.topTicks(strip.x + 4, strip.x + strip.w - 4, 4, 5, strip.y + 0.8, 0.6, [2, 3.6], P);
  out.push(L(ticks.minor, { tone: "lo" }), L(ticks.major, { tone: "mid" }));
  out.push(D([at([strip.x + 2, strip.y + 3.5, 0.6]), at([strip.x + strip.w - 2, strip.y + 3.5, 0.6])], { size: 0.45 }));
  // Табличка
  const label = { x: 60, y: -56, w: 44, d: 12, r: 1 };
  out.push(S(k.slabOf(label, 0, 0.8, P, 4), { tone: "lo", crease: "none" }));
  out.push(L(k.planOutline(k.insetPlan(label, 1.6), 0.8, P), { tone: "faint" }));
  [[34, -53], [26, -50.2], [30, -47.4]].forEach(([len, y]) => out.push(L(k.lineOnTop([label.x + 5, y], [label.x + 5 + len, y], 0.8, P), { tone: "lo", free: true })));
  out.push(D([at([label.x + 2.2, label.y + 6, 0.8]), at([label.x + label.w - 2.2, label.y + 6, 0.8])], { size: 0.45 }));
  return out.join("");
}

// ---- Плата ESP32-S3 DevKitC-1 ------------------------------------------------
function board() {
  const out = [];
  for (const [x, y] of byDepth(k.corners(PCB, 4))) out.push(S(k.cylinder(x, y, 2.2, 0, PCB_Z, P, 16), { tone: "mid", crease: "none" }));
  out.push(S(k.slabOf(PCB, PCB_Z, 1.6, P, 3, 0.4), { tone: "mid" }));
  out.push(L(k.planOutline(k.insetPlan(PCB, 1), PCB_TOP, P, 3), { tone: "faint" }));
  // Гребінки по 22 контакти вздовж довгих країв
  for (const y of PIN_Y) out.push(D(k.dotGrid(PIN_X0, y, 22, 1, PIN_GAP, PCB_TOP, P), { size: 0.42, tone: "mid" }));
  // Екран модуля з антеною
  const can = { x: PCB.x + 2, y: PCB.y + 6, w: 16, d: 22, r: 1 };
  out.push(S(k.slabOf(can, PCB_TOP, 3.2, P, 3, 0.5), { tone: "mid", inner: L(k.sideSeam(can, PCB_TOP + 1.2, P, 3), { tone: "faint" }) }));
  out.push(L(k.planOutline(k.insetPlan(can, 2.5), PCB_TOP + 3.2, P, 3), { tone: "faint" }));
  const ant = { x: PCB.x + 1, y: PCB.y + 5, w: 1.2, d: 24, r: 0.4 };
  out.push(L(k.planOutline(ant, PCB_TOP, P, 2), { tone: "faint" }));
  // Мікросхема живлення й LDO
  out.push(S(k.slabOf({ x: PCB.x + 24, y: PCB.y + 13, w: 9, d: 9, r: 0.6 }, PCB_TOP, 1.2, P, 2, 0.3), { tone: "hi", crease: "lo" }));
  out.push(D([at([PCB.x + 25.2, PCB.y + 14.2, PCB_TOP + 1.2])], { size: 0.4, tone: "lo" }));
  out.push(S(k.slabOf({ x: PCB.x + 38, y: PCB.y + 20, w: 4, d: 3, r: 0.5 }, PCB_TOP, 1, P, 2), { tone: "mid", crease: "none" }));
  out.push(S(k.slabOf({ x: PCB.x + 44, y: PCB.y + 20, w: 4, d: 3, r: 0.5 }, PCB_TOP, 1, P, 2), { tone: "mid", crease: "none" }));
  // RGB-світлодіод плати
  out.push(L(k.ring(PCB.x + 40, PCB.y + 10, 1.4, PCB_TOP, P, 12), { tone: "lo" }));
  out.push(D([at([PCB.x + 40, PCB.y + 10, PCB_TOP])], { size: 0.45, tone: "mid" }));
  // Кнопки BOOT і RESET
  for (const y of [PCB.y + 9, PCB.y + 25]) {
    out.push(S(k.slabOf({ x: PCB.x + PCB.w - 18, y: y - 2.4, w: 4.8, d: 4.8, r: 0.6 }, PCB_TOP, 1.4, P, 2), { tone: "mid", crease: "none" }));
    out.push(S(k.cylinder(PCB.x + PCB.w - 15.6, y, 1.3, PCB_TOP + 1.4, 1, P, 14), { tone: "hi", crease: "none" }));
  }
  // Два USB-C на торці: «UART» і «USB»
  for (const y of [PCB.y + 6, PCB.y + 22]) {
    const usb = { x: PCB.x + PCB.w - 7, y, w: 10, d: 7, r: 1.6 };
    out.push(S(k.slabOf(usb, PCB_TOP, 3.2, P, 4, 0.5), { tone: "mid", inner: L(k.sideSeam(usb, PCB_TOP + 0.8, P, 4), { tone: "faint" }) }));
    out.push(L(k.sideRing([usb.x + usb.w, y + 3.5, PCB_TOP + 1.6], 1.1, "x", P, 12), { tone: "lo" }));
  }
  return out.join("");
}

// ---- Клавіші ---------------------------------------------------------------
function keyStation(x) {
  const out = [];
  const base = { x: x - 9, y: KEY_Y - 9, w: 18, d: 18, r: 1.5 };
  out.push(S(k.slabOf(base, 0, KEY_BASE, P, 3, 0.4), { tone: "mid" }));
  out.push(D(k.corners(base, 2.6).map(([px, py]) => at([px, py, KEY_BASE])), { size: 0.45, tone: "lo" }));
  const body = { x: x - 5.5, y: KEY_Y - 5.5, w: 11, d: 11, r: 1 };
  out.push(S(k.slabOf(body, KEY_BASE, KEY_BODY_TOP - KEY_BASE, P, 3, 0.5), { tone: "mid" }));
  out.push(L(k.ring(x, KEY_Y, CAP_R + 0.8, KEY_BODY_TOP, P, 24), { tone: "lo" }));
  return out.join("");
}
function keyCap(index) {
  const x = KEY_X[index];
  return S(k.cylinder(x, KEY_Y, CAP_R, KEY_BODY_TOP, CAP_H, P, 24, 0.4), { tone: "hi", crease: "lo", className: "cap" })
    + L(k.ring(x, KEY_Y, 1.9, KEY_BODY_TOP + CAP_H, P, 16), { tone: "lo" });
}

// ---- Зумер -----------------------------------------------------------------
function buzzer() {
  const out = [];
  const [x, y] = BZ;
  out.push(S(k.cylinder(x, y, BZ_R + 1.5, 0, BZ_Z, P, 48), { tone: "lo" }));
  out.push(S(k.cylinder(x, y, BZ_R, BZ_Z, BZ_H, P, 56, 0.6), { tone: "hi", crease: "lo" }));
  out.push(L(k.sideArc(x, y, BZ_R, BZ_Z + 2.4, P, 36), { tone: "faint" }));
  out.push(L(k.sideArc(x, y, BZ_R, BZ_TOP - 2.4, P, 36), { tone: "faint" }));
  out.push(L(k.ring(x, y, BZ_R - 2.2, BZ_TOP, P, 48), { tone: "lo" }));
  out.push(L(k.ring(x, y, 1.6, BZ_TOP, P, 16), { tone: "hi" }));
  out.push(D([at([x, y, BZ_TOP])], { size: 0.6, tone: "lo" }));
  return out.join("");
}

// ---- Світлодіод і резистор ---------------------------------------------------
function ledStation() {
  const out = [];
  out.push(S(k.slabOf(LED_PAD, 0, 1, P, 3), { tone: "lo", crease: "none" }));
  out.push(D(k.corners(LED_PAD, 2).map(([px, py]) => at([px, py, 1])), { size: 0.42, tone: "lo" }));
  out.push(S(k.slabOf(RES, 1, 3.2, P, 3, 0.3), { tone: "mid", crease: "none" }));
  for (const bx of [RES.x + 2, RES.x + 3.6, RES.x + 5.2]) out.push(L(k.lineOnTop([bx, RES.y], [bx, RES.y + RES.d], 4.2, P), { tone: "lo" }));
  out.push(L(k.lineOnTop([RES.x + RES.w, RES.y + RES.d / 2], [LED[0] - LED_R, RES.y + RES.d / 2], 1, P), { tone: "lo" }));
  out.push(S(k.cylinder(LED[0], LED[1], LED_R + 0.6, 1, 0.8, P, 20), { tone: "mid", crease: "none" }));
  return out.join("");
}
const ledDome = (on) => S(k.cylinder(LED[0], LED[1], LED_R, 1.8, LED_H, P, 20, 0.3), { tone: "hi", crease: "lo", lit: on });

// ---- Шкала тіка ---------------------------------------------------------------
function dial() {
  const out = [];
  const [x, y] = DIAL;
  out.push(S(k.cylinder(x, y, 7, 0, 1.5, P, 28), { tone: "lo" }));
  out.push(S(k.cylinder(x, y, 3, 1.5, DIAL_Z - 1.5, P, 20), { tone: "mid", crease: "none" }));
  out.push(L(k.sideArc(x, y, 3, 4.5, P, 12), { tone: "faint" }));
  out.push(S(k.cylinder(x, y, DIAL_R, DIAL_Z, DIAL_H, P, 56, 0.6), { tone: "hi", crease: "lo" }));
  out.push(L(k.knurl(x, y, DIAL_R, DIAL_TOP - 2.6, DIAL_TOP, 64, P, 0.3), { tone: "lo" }));
  out.push(L(k.sideArc(x, y, DIAL_R, DIAL_TOP - 2.6, P, 36), { tone: "faint" }));
  out.push(L(k.ring(x, y, DIAL_R - 2, DIAL_TOP, P, 56), { tone: "lo" }));
  const ticks = k.radialTicks(x, y, DIAL_R - 2.6, DIAL_TICKS, 5, DIAL_TOP, [1.3, 2.8], P);
  out.push(L(ticks.minor, { tone: "lo" }), L(ticks.major, { tone: "mid" }));
  out.push(S(k.slabOf({ x: x + DIAL_R - 1, y: y - 2.2, w: 4.6, d: 4.4, r: 1 }, DIAL_Z + 1.5, 3.4, P, 3), { tone: "mid" }));
  out.push(S(k.slabOf({ x: x + DIAL_R + 3.2, y: y - 3, w: 2.4, d: 6, r: 1 }, DIAL_Z + 1, 4.4, P, 3), { tone: "mid" }));
  out.push(L(k.ring(x, y, 1.4, DIAL_TOP, P, 16), { tone: "mid" }));
  return out.join("");
}
const needleAt = (turn) => {
  const a = turn * Math.PI * 2;
  const [x, y] = DIAL;
  return k.lineOnTop([x - Math.sin(a) * 3, y + Math.cos(a) * 3], [x + Math.sin(a) * (DIAL_R - 3.6), y - Math.cos(a) * (DIAL_R - 3.6)], DIAL_TOP + 0.2, P);
};

// ---- Проводи -------------------------------------------------------------------
const pin = (i) => [PIN_X0 + PIN_GAP * i, PIN_Y[1]];

// Два виводи зумера йдуть під корпус із дальнього боку, тому малюються перед ним
function buzzerLeads() {
  const out = [];
  [[19, -17, 215], [20, -19, 235]].forEach(([i, lane, deg]) => {
    const [px, py] = pin(i);
    const a = (deg * Math.PI) / 180;
    const ex = BZ[0] + 12.8 * Math.cos(a), ey = BZ[1] + 12.8 * Math.sin(a);
    out.push(k.wireSvg(at([px, py, PCB_TOP]), at([ex, ey, BZ_Z]), { via: [at([px, lane, 0]), at([ex, lane, 0])], tone: "lo" }));
  });
  return out.join("");
}

function wires() {
  const out = [];
  // Клавіші: ліва клавіша з лівого контакту й найближчої до клавіш доріжки, тому проводи не перетинаються
  KEY_X.forEach((kx, i) => {
    const [px, py] = pin(14 + i);
    const lane = -8 - 3 * i;
    const ex = kx - 6 + 3 * i;
    out.push(k.wireSvg(at([px, py, PCB_TOP]), at([ex, KEY_Y - 9, KEY_BASE]), { via: [at([px, lane, 0]), at([ex, lane, 0])], tone: "lo" }));
  });
  // Світлодіод: один контакт просто вниз до майданчика
  const [lx, ly] = pin(2);
  out.push(k.wireSvg(at([lx, ly, PCB_TOP]), at([lx, LED_PAD.y + 2, 1]), { tone: "lo" }));
  return out.join("");
}

// ---- Складання -----------------------------------------------------------------
const items = [
  { c: [PCB.x + PCB.w / 2, PCB.y + PCB.d / 2], svg: board() },
  { c: BZ, svg: buzzerLeads() + buzzer() },
  { c: DIAL, svg: dial() },
  ...KEY_X.map((x, i) => ({ c: [x, KEY_Y], svg: keyStation(x) + `<g data-key="${i}" data-part="cap">${keyCap(i)}</g>` })),
  { c: LED, svg: ledStation() + `<g data-part="led">${ledDome(false)}</g>` },
].sort((a, b) => k.depthOf([a.c[0], a.c[1], 0], P) - k.depthOf([b.c[0], b.c[1], 0], P));

const svg = k.figureSvg({
  width: WIDTH,
  height: HEIGHT,
  label:
    "Макет синтезатора на зумері: плата ESP32-S3 DevKitC-1 на монтажній пластині, три тактові клавіші C, D і E, пасивний зумер, світлодіод з резистором і кругла шкала тіка на 20 поділок по 50 мс. Натиснута клавіша вдавлюється, із зумера розходяться кільця звуку, стрілка шкали робить крок кожні 50 мс, а світлодіод перемикається кожні 500 мс.",
  body: [
    plate(),
    ...items.map((item) => item.svg),
    wires(),
    `<g data-part="waves"></g>`,
    `<path data-part="needle" class="iso-line" data-tone="lit" data-free="start" d="${needleAt(0)}" style="stroke-width:1.1"/>`,
  ],
});

const live = `
const P = ${JSON.stringify(P)};
const NOTES = ${JSON.stringify(NOTES)};
const TICK_MS = ${TICK_MS}, TAP_TICKS = ${TAP_TICKS}, LED_TICKS = ${LED_TICKS}, DIAL_TICKS = ${DIAL_TICKS};
const BZ = ${JSON.stringify(BZ)}, BZ_TOP = ${BZ_TOP}, BZ_R = ${BZ_R}, CAP_TRAVEL = ${CAP_TRAVEL};
const DIAL = ${JSON.stringify(DIAL)}, DIAL_R = ${DIAL_R}, DIAL_TOP = ${DIAL_TOP};
const needleAt = ${needleAt.toString().replace("k.lineOnTop", "lineOnTop")};
const stage = document.querySelector(".iso-stage");
const svg = stage.querySelector("svg");
const caps = [...svg.querySelectorAll('[data-part="cap"]')].sort((a, b) => Number(a.dataset.key) - Number(b.dataset.key));
const led = svg.querySelector('[data-part="led"] .iso-solid, [data-part="led"] > g');
const waves = svg.querySelector('[data-part="waves"]');
const needle = svg.querySelector('[data-part="needle"]');
const readout = document.querySelector("[data-readout]");
const still = matchMedia("(prefers-reduced-motion: reduce)");

// Синтезатор: той самий автомат, що в main/synth.c
const synth = { timed: [0, 0, 0], current: -1, retrigger: false };
const press = (key, ticks) => { synth.timed[key] = ticks; if (key === synth.current) synth.retrigger = true; };
function synthTick(held) {
  if (synth.retrigger) { synth.retrigger = false; synth.current = -1; return -1; }
  let mask = held;
  synth.timed.forEach((t, i) => { if (t > 0) { mask |= 1 << i; synth.timed[i]--; } });
  let wanted = -1;
  for (let i = 0; i < 3; i++) if (mask & (1 << i)) { wanted = i; break; }
  synth.current = wanted;
  return wanted;
}
const hasInput = (held) => held !== 0 || synth.timed.some((t) => t > 0);

let held = 0, ticks = 0, acc = 0, current = -1, ledOn = false, seq = [], idle = 0;
let frame = 0, last = 0, visible = false, touring = !still.matches, clock = 0, idleTimer = 0, tourStep = 0;
const depth = [0, 0, 0];
let phase = 0;

// Тур: мелодії з умови, зіграні «з клавіатури»
const SONG = [
  ...[0, 1, 2, 0, 1, 2, 0, 1, 2].map((key, i) => ({ t: 1.0 + i * 0.4 + Math.floor(i / 3) * 0.4, key })),
  ...[0, 0, 1, 0, 0, 1, 0, 0, 1, 2].map((key, i) => ({ t: 7.0 + i * 0.36 + Math.floor(i / 3) * 0.3, key })),
];
const TOUR_LEN = 13.0;

function modelTick() {
  ticks++;
  current = synthTick(held);
  if (current >= 0 && (seq.length === 0 || idle > 0 || seq[seq.length - 1] !== NOTES[current].name || synth.timed[current] === TAP_TICKS - 1)) {}
  if (ticks % LED_TICKS === 0) ledOn = !ledOn;
}
let lastShown = -1;
function noteChanged(cur) {
  if (cur !== lastShown) {
    if (cur >= 0) { seq.push(NOTES[cur].name); if (seq.length > 12) seq.shift(); }
    lastShown = cur;
  }
}
function draw(dt) {
  caps.forEach((cap, i) => {
    const want = (held & (1 << i)) || synth.timed[i] > 0 || current === i ? CAP_TRAVEL : 0;
    depth[i] = still.matches ? want : depth[i] + (want - depth[i]) * (1 - Math.exp(-dt / 0.05));
    cap.setAttribute("transform", translateAlong(P, [0, 0, -depth[i]]));
    cap.querySelector(".cap")?.toggleAttribute("data-lit", current === i);
  });
  if (current >= 0) {
    const hz = NOTES[current].hz;
    phase = (phase + dt * hz / 30) % 1;           // кільця біжать швидше для вищої ноти
    const rings = [];
    for (let n = 0; n < 4; n++) {
      const s = ((n + phase) % 4) / 4;
      const r = 2.5 + s * (BZ_R - 3);
      rings.push('<path class="iso-line" data-tone="lit" opacity="' + (0.9 * (1 - s)).toFixed(2) + '" d="' + ring(BZ[0], BZ[1], r, BZ_TOP + 0.3, P, 40) + '"/>');
    }
    waves.innerHTML = rings.join("");
  } else if (waves.firstChild) waves.innerHTML = "";
  led.toggleAttribute("data-lit", ledOn);
  needle.setAttribute("d", needleAt((ticks % DIAL_TICKS) / DIAL_TICKS));
  const text = (current >= 0 ? NOTES[current].name + " · " + NOTES[current].hz + " Гц" : "тиша") + " · тік " + ticks + (seq.length ? " · " + seq.join(" ") : "");
  if (readout.textContent !== text) readout.textContent = text;
}
function tick(now) {
  const dt = last ? Math.min((now - last) / 1000, 1 / 30) : 1 / 60;
  last = now;
  if (touring) {
    clock += dt;
    while (tourStep < SONG.length && SONG[tourStep].t <= clock) press(SONG[tourStep++].key, TAP_TICKS);
    if (clock > TOUR_LEN) { clock = 0; tourStep = 0; seq = []; }
  }
  acc += dt * 1000;
  while (acc >= TICK_MS) { acc -= TICK_MS; modelTick(); noteChanged(current); }
  draw(dt);
  frame = visible ? requestAnimationFrame(tick) : 0;
}
const run = () => { if (!frame && visible) { last = 0; frame = requestAnimationFrame(tick); } };
const takeOver = () => { touring = false; clearTimeout(idleTimer); idleTimer = setTimeout(() => { if (!still.matches) { touring = true; clock = 0; tourStep = 0; seq = []; } }, 3600); run(); };
new IntersectionObserver((entries) => { visible = entries[entries.length - 1].isIntersecting; if (visible) run(); }, { rootMargin: "120px 0px" }).observe(stage);

caps.forEach((cap, i) => {
  cap.style.cursor = "pointer";
  cap.addEventListener("pointerdown", (e) => { e.preventDefault(); cap.setPointerCapture(e.pointerId); held |= 1 << i; takeOver(); });
  const release = () => { held &= ~(1 << i); takeOver(); };
  cap.addEventListener("pointerup", release);
  cap.addEventListener("pointercancel", release);
  cap.addEventListener("lostpointercapture", release);
});
stage.addEventListener("keydown", (e) => {
  const key = { c: 0, d: 1, e: 2, C: 0, D: 1, E: 2, "1": 0, "2": 1, "3": 2 }[e.key];
  if (key === undefined) return;
  e.preventDefault();
  if (!e.repeat) press(key, TAP_TICKS);
  takeOver();
});
stage.addEventListener("focus", () => { stage.setAttribute("aria-valuetext", "Клавіші c, d, e грають ноти 262, 294 і 330 Гц"); });
draw(1 / 60);
`;

const body = k.plateHtml({
  fig: "Рис. 1",
  title: "Синтезатор на зумері",
  hint: "Натисніть клавішу або c / d / e",
  readout: "тиша · тік 0",
  keys: [
    { mark: "lit", label: "Натиснута клавіша, кільця звуку із зумера і стрілка тіка" },
    { mark: "raised", label: "Три клавіші зліва направо: C 262, D 294, E 330 Гц" },
  ],
  caption:
    "Плата ESP32-S3 на монтажній пластині, три тактові клавіші, пасивний зумер і світлодіод. Усе живе одним тіком 50 мс: стрілка шкали робить крок на поділку щотіку (оберт за секунду), світлодіод перемикається кожні 10 тіків, а натиснута клавіша вмикає на зумері ШІМ своєї частоти. Два однакові натискання поспіль розділені тіком тиші. У спокої програється Baby Shark і We Will Rock You.",
  body: `<div class="iso-stage" tabindex="0" role="group" aria-label="Синтезатор на зумері: клавіші c, d, e грають ноти; мишею натискайте на ковпачки кнопок">${svg}</div>`,
});

const file = theme === "light" ? "synth-figure-light.html" : "synth-figure.html";
writeFileSync(join(HERE, file), k.pageHtml({ title: "Синтезатор на зумері", theme, body, script: kitScript() + live }));
console.log("wrote", file);
