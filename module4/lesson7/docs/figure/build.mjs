// Ізометрична фігура уроку 4.7: метеостанція на одній шині I2C.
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

const WIDTH = 680;
const HEIGHT = 420;

// ---- Модель (ті самі числа, що в прошивці) ----------------------------------
// Біт I2C — 9 тактів SCL на байт (8 даних + ACK); адресний байт рахується як байт.
const FRAME_MS = 50;           // FRAME_US: екран перемальовується 20 разів на секунду
const RTC_MS = 250;            // RTC_POLL_US: годинник читається 4 рази на секунду
const SENSOR_MS = 1000;        // SENSOR_POLL_US
const wire = (bytes, hz) => (bytes * 9 * 1000) / hz; // мс на шині
const DEVICES = [
  // адреса, байти на шині, швидкість: так їх налаштовують драйвери компонентів
  { key: "bme", name: "BME280", addr: "0x76", what: "T, RH, P", bytes: 2 + 1 + 8, hz: 400000 }, // reg 0xF7, 8 байтів
  { key: "rtc", name: "DS1307", addr: "0x68", what: "час", bytes: 2 + 1 + 7, hz: 100000 },      // reg 0x00, 7 байтів, 100 кГц
  { key: "oled", name: "SSD1306", addr: "0x3C", what: "кадр", bytes: 1 + 7 + 1 + 1025, hz: 400000 }, // вікно + буфер 1+1024
];
for (const d of DEVICES) d.ms = wire(d.bytes, d.hz);
const [BME_DEV, RTC_DEV, OLED_DEV] = DEVICES;
const BUSY = OLED_DEV.ms / FRAME_MS + RTC_DEV.ms / RTC_MS + BME_DEV.ms / SENSOR_MS;
const SLOW = 0.1;              // фігура показує шину в 10 разів повільніше
const DETENT_DEG = 18;         // KY-040: 20 клацань на оберт
const MENU = ["MAIN", "HISTORY", "INTERVAL", "SET TIME", "CLEAR LOG"];
const LOG_S = 10;              // DEFAULT_INTERVAL_IDX: запис кожні 10 с
const LOG_CAP = 1000;          // HISTORY_DEFAULT_CAPACITY

// ---- План ------------------------------------------------------------------
const PLATE = { x: -136, y: -76, w: 246, d: 132, r: 8 };
const PLATE_H = 12;
const FOOT_H = 5;

// Плата ESP32-S3 DevKitC-1. Передня гребінка — J1 у справжньому порядку виводів.
const PCB = { x: -30, y: -68, w: 86, d: 34, r: 2 };
const PCB_Z = 3;
const PCB_TOP = PCB_Z + 1.6;
const PIN_X0 = PCB.x + 6;
const PIN_GAP = 3.4;
const PIN_Y = [PCB.y + 1.8, PCB.y + PCB.d - 1.8];
const J1 = ["3V3", "3V3", "RST", 4, 5, 6, 7, 15, 16, 17, 18, 8, 3, 46, 9, 10, 11, 12, 13, 14, "5V", "G"];
const gpio = (n) => [PIN_X0 + PIN_GAP * J1.indexOf(n), PIN_Y[1]];

// Шина: дві рейки на ізоляторах між упорами
const RAIL = { sda: -22, scl: -14 };
const RAIL_X0 = -126;
const RAIL_X1 = 98;
const RAIL_Z = 5;
const RAIL_TOP = RAIL_Z + 2.2;
const POSTS = [-104, -36, 40, 84];
const STOP = { y: -27, d: 18, h: 9 };

// Модулі
const MOD_Z = 3;
const MOD_TOP = MOD_Z + 1.6;
const HDR_TOP = MOD_TOP + 2.4;
const BME = { x: -120, y: 2, w: 20, d: 15, r: 1.2 };
const RTC = { x: -88, y: 0, w: 36, d: 36, r: 1.6 };
const OLED = { x: -36, y: 0, w: 40, d: 40, r: 1.6 };
const ENC = { x: -104, y: -66, w: 24, d: 24, r: 1.4 };
const BZM = { x: -130, y: -63, w: 23, d: 21, r: 1.4 };

// Виводи модулів: [x, y] на верху гребінки
const BME_PINS = [0, 1, 2, 3].map((i) => [BME.x + 4 + 4 * i, BME.y + 1.8]);       // VIN GND SCL SDA
const RTC_PINS = [0, 1, 2, 3, 4].map((i) => [RTC.x + 6 + 4 * i, RTC.y + 1.8]);    // SQ SCL SDA VCC GND
const OLED_PINS = [0, 1, 2, 3].map((i) => [OLED.x + 11 + 5 * i, OLED.y + 1.8]);   // GND VCC SCL SDA
const ENC_PINS = [0, 1, 2, 3, 4].map((i) => [ENC.x + 4 + 3.6 * i, ENC.y + ENC.d - 1.8]); // GND + SW DT CLK
const BZ_PINS = [0, 1, 2].map((i) => [BZM.x + 7 + 4 * i, BZM.y + BZM.d - 1.8]);   // − + S
const BUS_PINS = {
  bme: { scl: BME_PINS[2], sda: BME_PINS[3] },
  rtc: { scl: RTC_PINS[1], sda: RTC_PINS[2] },
  oled: { scl: OLED_PINS[2], sda: OLED_PINS[3] },
};

const BZ = [BZM.x + BZM.w / 2, BZM.y + 9.5];
const BZ_R = 8;
const BZ_H = 8;
const BZ_TOP = MOD_TOP + BZ_H;
const KNOB = [ENC.x + 12, ENC.y + 10];
const KNOB_R = 5.6;
const ENC_BODY_TOP = MOD_TOP + 6;
const KNOB_Z = ENC_BODY_TOP + 2;
const KNOB_TOP = KNOB_Z + 8;

const DIAL = [70, 15];
const DIAL_R = 21;
const DIAL_Z = 7.5;
const DIAL_H = 6;
const DIAL_TOP = DIAL_Z + DIAL_H;

const GLASS = { x: OLED.x + 2, y: OLED.y + 7, w: 36, d: 24, r: 0.8 };
const GLASS_TOP = MOD_TOP + 1.4;
const SCREEN = { x: GLASS.x + 2, y: GLASS.y + 4, w: 32, d: 16 }; // 128 × 64 пікселі

const P = k.fitProjection(
  [...k.boxCorners(PLATE, -PLATE_H - FOOT_H, 0), [DIAL[0] + DIAL_R, DIAL[1], DIAL_TOP + 2], [KNOB[0], KNOB[1], KNOB_TOP], [PCB.x, PCB.y, PCB_TOP + 4]],
  WIDTH,
  HEIGHT,
  { pad: 24, azimuth: 40, elevation: 32 },
);

const at = (point) => k.iso(point, P);
const S = (paths, style) => k.solidSvg(paths, style);
const L = (d, style) => k.lineSvg(d, style);
const D = (points, style) => k.dotsSvg(points, style);
const depth2 = ([x, y]) => k.depthOf([x, y, 0], P);
const byDepth = (points) => [...points].sort((a, b) => depth2(a) - depth2(b));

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
  // Лінійка вздовж переднього краю
  const strip = { x: -116, y: PLATE.y + PLATE.d - 14, w: 208, d: 7, r: 1 };
  out.push(S(k.slabOf(strip, 0, 0.6, P, 3), { tone: "lo", crease: "none" }));
  const ticks = k.topTicks(strip.x + 4, strip.x + strip.w - 4, 4, 5, strip.y, 0.6, [2, strip.d + 0.25], P);
  out.push(L(ticks.minor, { tone: "lo" }), L(ticks.major, { tone: "mid" }));
  out.push(D([at([strip.x + 2, strip.y + 3.5, 0.6]), at([strip.x + strip.w - 2, strip.y + 3.5, 0.6])], { size: 0.45 }));
  // Табличка
  const label = { x: 62, y: -64, w: 40, d: 14, r: 1 };
  out.push(S(k.slabOf(label, 0, 0.8, P, 4), { tone: "lo", crease: "none" }));
  out.push(L(k.planOutline(k.insetPlan(label, 1.6), 0.8, P), { tone: "faint" }));
  [[28, -59.6], [20, -56.6], [24, -53.6]].forEach(([len, y]) => out.push(L(k.lineOnTop([label.x + 6, y], [label.x + 6 + len, y], 0.8, P), { tone: "lo", free: true })));
  out.push(D([at([label.x + 2.4, label.y + 7, 0.8]), at([label.x + label.w - 2.4, label.y + 7, 0.8])], { size: 0.45 }));
  return out.join("");
}

// ---- Друкована плата на стійках з гребінкою ---------------------------------
function moduleBase(plan, pins, { holes = true, tone = "mid" } = {}) {
  const out = [];
  for (const [x, y] of byDepth(k.corners(plan, 2.4))) out.push(S(k.cylinder(x, y, 1.5, 0, MOD_Z, P, 14), { tone: "lo", crease: "none" }));
  out.push(S(k.slabOf(plan, MOD_Z, 1.6, P, 3, 0.4), { tone }));
  if (holes) out.push(L(k.corners(plan, 2.4).map(([x, y]) => k.ring(x, y, 1.1, MOD_TOP, P, 12)).join(""), { tone: "lo" }));
  // Гребінка: чорний пластиковий брусок, на ньому кінці штирів
  const [x0] = pins[0];
  const [x1, py] = pins[pins.length - 1];
  const hdr = { x: x0 - 1.8, y: py - 1.3, w: x1 - x0 + 3.6, d: 2.6, r: 0.4 };
  out.push(S(k.slabOf(hdr, MOD_TOP, HDR_TOP - MOD_TOP, P, 2), { tone: "lo", crease: "none" }));
  out.push(D(pins.map(([x, y]) => at([x, y, HDR_TOP])), { size: 0.42, tone: "mid" }));
  return out.join("");
}
const chip = (plan, h, legs = 4) => {
  const out = [S(k.slabOf(plan, MOD_TOP, h, P, 2, 0.3), { tone: "hi", crease: "lo" })];
  const step = plan.w / (legs + 1);
  const pts = [];
  for (let i = 1; i <= legs; i++) pts.push(at([plan.x + step * i, plan.y - 0.6, MOD_TOP]), at([plan.x + step * i, plan.y + plan.d + 0.6, MOD_TOP]));
  out.push(D(pts, { size: 0.32, tone: "mid" }));
  out.push(D([at([plan.x + 1, plan.y + 1, MOD_TOP + h])], { size: 0.35, tone: "lo" }));
  return out.join("");
};
const smd = (x, y, w = 2.4, d = 1.3) => S(k.slabOf({ x, y, w, d, r: 0.3 }, MOD_TOP, 0.8, P, 2), { tone: "mid", crease: "none" });

// ---- Плата ESP32-S3 DevKitC-1 ------------------------------------------------
function board() {
  const out = [];
  for (const [x, y] of byDepth(k.corners(PCB, 4))) out.push(S(k.cylinder(x, y, 2.2, 0, PCB_Z, P, 16), { tone: "mid", crease: "none" }));
  out.push(S(k.slabOf(PCB, PCB_Z, 1.6, P, 3, 0.4), { tone: "mid" }));
  out.push(L(k.planOutline(k.insetPlan(PCB, 1), PCB_TOP, P, 3), { tone: "faint" }));
  for (const y of PIN_Y) out.push(D(k.dotGrid(PIN_X0, y, 22, 1, PIN_GAP, PCB_TOP, P), { size: 0.42, tone: "mid" }));
  const can = { x: PCB.x + 2, y: PCB.y + 6, w: 16, d: 22, r: 1 };
  out.push(S(k.slabOf(can, PCB_TOP, 3.2, P, 3, 0.5), { tone: "mid", inner: L(k.sideSeam(can, PCB_TOP + 1.2, P, 3), { tone: "faint" }) }));
  out.push(L(k.planOutline(k.insetPlan(can, 2.5), PCB_TOP + 3.2, P, 3), { tone: "faint" }));
  out.push(L(k.planOutline({ x: PCB.x + 1, y: PCB.y + 5, w: 1.2, d: 24, r: 0.4 }, PCB_TOP, P, 2), { tone: "faint" }));
  out.push(S(k.slabOf({ x: PCB.x + 24, y: PCB.y + 13, w: 9, d: 9, r: 0.6 }, PCB_TOP, 1.2, P, 2, 0.3), { tone: "hi", crease: "lo" }));
  out.push(D([at([PCB.x + 25.2, PCB.y + 14.2, PCB_TOP + 1.2])], { size: 0.4, tone: "lo" }));
  out.push(S(k.slabOf({ x: PCB.x + 38, y: PCB.y + 20, w: 4, d: 3, r: 0.5 }, PCB_TOP, 1, P, 2), { tone: "mid", crease: "none" }));
  out.push(S(k.slabOf({ x: PCB.x + 44, y: PCB.y + 20, w: 4, d: 3, r: 0.5 }, PCB_TOP, 1, P, 2), { tone: "mid", crease: "none" }));
  out.push(L(k.ring(PCB.x + 40, PCB.y + 10, 1.4, PCB_TOP, P, 12), { tone: "lo" }));
  out.push(D([at([PCB.x + 40, PCB.y + 10, PCB_TOP])], { size: 0.45, tone: "mid" }));
  for (const y of [PCB.y + 9, PCB.y + 25]) {
    out.push(S(k.slabOf({ x: PCB.x + PCB.w - 18, y: y - 2.4, w: 4.8, d: 4.8, r: 0.6 }, PCB_TOP, 1.4, P, 2), { tone: "mid", crease: "none" }));
    out.push(S(k.cylinder(PCB.x + PCB.w - 15.6, y, 1.3, PCB_TOP + 1.4, 1, P, 14), { tone: "hi", crease: "none" }));
  }
  // Два USB-C: «UART» (консоль команд HELP / GET / DUMP …) і «USB»
  for (const y of [PCB.y + 6, PCB.y + 22]) {
    const usb = { x: PCB.x + PCB.w - 7, y, w: 10, d: 7, r: 1.6 };
    out.push(S(k.slabOf(usb, PCB_TOP, 3.2, P, 4, 0.5), { tone: "mid", inner: L(k.sideSeam(usb, PCB_TOP + 0.8, P, 4), { tone: "faint" }) }));
    out.push(L(k.sideRing([usb.x + usb.w, y + 3.5, PCB_TOP + 1.6], 1.1, "x", P, 12), { tone: "lo" }));
  }
  return out.join("");
}

// ---- Шина: дві рейки на ізоляторах --------------------------------------------
function stop(x) {
  const plan = { x, y: STOP.y, w: 5, d: STOP.d, r: 1.2 };
  return S(k.slabOf(plan, 0, STOP.h, P, 3, 0.5), { tone: "mid" })
    + D([at([x + 2.5, STOP.y + 2.5, STOP.h]), at([x + 2.5, STOP.y + STOP.d - 2.5, STOP.h])], { size: 0.45, tone: "lo" });
}
function rail(y) {
  const out = [];
  for (const x of POSTS) {
    out.push(S(k.cylinder(x, y, 2.8, 0, 0.8, P, 20), { tone: "lo", crease: "none" }));
    out.push(S(k.cylinder(x, y, 1.8, 0.8, RAIL_Z - 0.8, P, 18), { tone: "hi", crease: "none", inner: L(k.sideArc(x, y, 1.8, 2.8, P, 14), { tone: "faint" }) }));
  }
  const plan = { x: RAIL_X0, y: y - 1.2, w: RAIL_X1 - RAIL_X0, d: 2.4, r: 0.6 };
  out.push(S(k.slabOf(plan, RAIL_Z, RAIL_TOP - RAIL_Z, P, 2, 0.4), { tone: "mid" }));
  out.push(D(POSTS.map((x) => at([x, y, RAIL_TOP])), { size: 0.45, tone: "lo" }));
  return out.join("");
}
const railLine = (y, xa, xb) => k.lineOnTop([Math.min(xa, xb), y], [Math.max(xa, xb), y], RAIL_TOP, P);

// ---- Проводи ------------------------------------------------------------------
// Від плати до рейок: SCL переходить над рейкою SDA
const boardDrop = (line) => {
  const [px, py] = gpio(line === "sda" ? 8 : 9);
  const via = line === "sda" ? [at([px, py + 5, PCB_TOP + 4])] : [at([px, py + 5, PCB_TOP + 4]), at([px, RAIL.sda, RAIL_TOP + 3])];
  return { from: at([px, py, PCB_TOP]), to: at([px, RAIL[line], RAIL_TOP]), via };
};
// Від рейки до гребінки модуля: SDA переходить над рейкою SCL
const moduleDrop = (key, line) => {
  const [px, py] = BUS_PINS[key][line];
  const via = line === "sda" ? [at([px, RAIL.scl, RAIL_TOP + 3]), at([px, py - 5, HDR_TOP + 3])] : [at([px, py - 5, HDR_TOP + 3])];
  return { from: at([px, RAIL[line], RAIL_TOP]), to: at([px, py, HDR_TOP]), via };
};
const wireOf = (w, tone = "lo") => k.wireSvg(w.from, w.to, { via: w.via, tone });

// Енкодер і зумер: доріжками по пластині вліво, без перетинів.
// Правіший вивід плати йде у дальшу доріжку й повертає назад раніше (лівіше).
const LANES = [
  { gpio: 7, lane: -26.6, end: BZ_PINS[2], top: HDR_TOP },
  { gpio: 6, lane: -28.2, end: ENC_PINS[2], top: HDR_TOP },
  { gpio: 5, lane: -29.8, end: ENC_PINS[3], top: HDR_TOP },
  { gpio: 4, lane: -31.4, end: ENC_PINS[4], top: HDR_TOP },
];
function lanes() {
  return LANES.map(({ gpio: n, lane, end: [ex, ey], top }) => {
    const [px, py] = gpio(n);
    return k.wireSvg(at([px, py, PCB_TOP]), at([ex, ey, top]), {
      via: [at([px, py + 2.5, 0]), at([px, lane, 0]), at([ex, lane, 0]), at([ex, ey + 2.5, 0])],
      tone: "lo",
    });
  }).join("");
}

// ---- Модулі ----------------------------------------------------------------------
function bme() {
  const out = [moduleBase(BME, BME_PINS, { holes: false })];
  out.push(L(k.ring(BME.x + 3.4, BME.y + BME.d - 3.4, 1.2, MOD_TOP, P, 12), { tone: "lo" }));
  // Датчик: металевий корпус 2.5 × 2.5 мм з отвором
  const can = { x: BME.x + 10, y: BME.y + 7.5, w: 3.6, d: 3.6, r: 0.4 };
  out.push(S(k.slabOf(can, MOD_TOP, 1.2, P, 2, 0.3), { tone: "hi", crease: "lo", className: "sensor" }));
  out.push(D([at([can.x + 2.6, can.y + 2.6, MOD_TOP + 1.2])], { size: 0.35, tone: "lo" }));
  out.push(smd(BME.x + 3, BME.y + 6), smd(BME.x + 15.5, BME.y + 6, 1.3, 2.4), smd(BME.x + 15.5, BME.y + 10, 1.3, 2.4));
  out.push(S(k.slabOf({ x: BME.x + 5.5, y: BME.y + 10, w: 3.2, d: 2.4, r: 0.3 }, MOD_TOP, 1, P, 2), { tone: "mid", crease: "none" }));
  return out.join("");
}

function rtc() {
  const out = [moduleBase(RTC, RTC_PINS)];
  out.push(chip({ x: RTC.x + 6, y: RTC.y + 9, w: 7, d: 5 }, 1.5));
  // Кварц 32 768 Гц лежить на платі
  const xt = { x: RTC.x + 5, y: RTC.y + 20, w: 9, d: 3.2, r: 1.6 };
  out.push(S(k.slabOf(xt, MOD_TOP, 3, P, 4, 0.4), { tone: "hi", crease: "lo", inner: L(k.sideSeam(xt, MOD_TOP + 1.5, P, 4), { tone: "faint" }) }));
  out.push(smd(RTC.x + 17, RTC.y + 9), smd(RTC.x + 17, RTC.y + 12.4), smd(RTC.x + 5, RTC.y + 28));
  // Тримач і батарейка CR2032
  const [cx, cy] = [RTC.x + 25, RTC.y + 20];
  out.push(S(k.cylinder(cx, cy, 11, MOD_TOP, 1.4, P, 48), { tone: "lo" }));
  out.push(S(k.cylinder(cx, cy, 9.6, MOD_TOP + 1.4, 2.2, P, 48, 0.5), { tone: "hi", crease: "lo", inner: L(k.sideArc(cx, cy, 9.6, MOD_TOP + 2.3, P, 36), { tone: "faint" }) }));
  out.push(L(k.ring(cx, cy, 7.4, MOD_TOP + 3.6, P, 40), { tone: "faint" }));
  const clip = { x: cx - 2.4, y: cy - 10.8, w: 4.8, d: 9, r: 0.6 };
  out.push(S(k.slabOf(clip, MOD_TOP + 3.6, 0.6, P, 2), { tone: "mid" }));
  out.push(D([at([cx, cy - 9.2, MOD_TOP + 4.2])], { size: 0.4, tone: "lo" }));
  return out.join("");
}

function oled() {
  const out = [moduleBase(OLED, OLED_PINS)];
  // Скло з активним полем 128 × 64 і шлейф
  const flex = { x: OLED.x + 12, y: GLASS.y + GLASS.d, w: 16, d: 3.6, r: 0.4 };
  out.push(S(k.slabOf(flex, MOD_TOP, 0.5, P, 2), { tone: "lo", crease: "none" }));
  out.push(S(k.slabOf(GLASS, MOD_TOP, GLASS_TOP - MOD_TOP, P, 2, 0.3), { tone: "hi", crease: "lo" }));
  out.push(`<path class="oled-field" d="${k.onTop(k.ringOf({ ...SCREEN, r: 0.4 }, 2), GLASS_TOP, P, true)}"/>`);
  out.push(L(k.planOutline({ ...SCREEN, r: 0.4 }, GLASS_TOP, P, 2), { tone: "lo" }));
  out.push(smd(OLED.x + 4, OLED.y + 33), smd(OLED.x + 33, OLED.y + 33));
  const m = k.topMatrix([SCREEN.x, SCREEN.y], GLASS_TOP, P, "x");
  out.push(`<g class="oled-text" transform="${m}"><text data-line="1" x="2" y="6.6" font-size="5.6"></text><text data-line="2" x="2" y="13.4" font-size="4.2"></text></g>`);
  return out.join("");
}

function encoder() {
  const out = [moduleBase(ENC, ENC_PINS)];
  const body = { x: KNOB[0] - 6, y: KNOB[1] - 6, w: 12, d: 12, r: 0.8 };
  out.push(S(k.slabOf(body, MOD_TOP, ENC_BODY_TOP - MOD_TOP, P, 2, 0.4), { tone: "mid" }));
  out.push(D(k.corners(body, 1.4).map(([x, y]) => at([x, y, ENC_BODY_TOP])), { size: 0.4, tone: "lo" }));
  out.push(S(k.cylinder(KNOB[0], KNOB[1], 3.6, ENC_BODY_TOP, 2, P, 24), { tone: "mid", crease: "none" }));
  out.push(smd(ENC.x + 3, ENC.y + 3), smd(ENC.x + 3, ENC.y + 6), smd(ENC.x + 3, ENC.y + 9));
  return out.join("");
}
function knob() {
  const out = [];
  out.push(S(k.cylinder(KNOB[0], KNOB[1], KNOB_R, KNOB_Z, KNOB_TOP - KNOB_Z, P, 40, 0.5), { tone: "hi", crease: "lo" }));
  out.push(L(k.knurl(KNOB[0], KNOB[1], KNOB_R, KNOB_Z + 1.2, KNOB_TOP - 1.4, 40, P, 0.3), { tone: "lo" }));
  out.push(L(k.sideArc(KNOB[0], KNOB[1], KNOB_R, KNOB_Z + 1.2, P, 30), { tone: "faint" }));
  out.push(L(k.sideArc(KNOB[0], KNOB[1], KNOB_R, KNOB_TOP - 1.4, P, 30), { tone: "faint" }));
  out.push(L(k.ring(KNOB[0], KNOB[1], KNOB_R - 1.4, KNOB_TOP, P, 32), { tone: "lo" }));
  return out.join("");
}
const pointerAt = (deg) => {
  const a = (deg * Math.PI) / 180;
  const [x, y] = KNOB;
  return k.lineOnTop([x, y], [x + Math.sin(a) * (KNOB_R - 1.4), y - Math.cos(a) * (KNOB_R - 1.4)], KNOB_TOP, P);
};

function buzzer() {
  const out = [moduleBase(BZM, BZ_PINS)];
  const [x, y] = BZ;
  out.push(S(k.cylinder(x, y, BZ_R, MOD_TOP, BZ_H, P, 48, 0.6), { tone: "hi", crease: "lo", inner: L(k.sideArc(x, y, BZ_R, MOD_TOP + 2, P, 32), { tone: "faint" }) }));
  out.push(L(k.ring(x, y, BZ_R - 2, BZ_TOP, P, 40), { tone: "lo" }));
  out.push(L(k.ring(x, y, 1.4, BZ_TOP, P, 16), { tone: "hi" }));
  out.push(D([at([x, y, BZ_TOP])], { size: 0.55, tone: "lo" }));
  return out.join("");
}

// ---- Шкала шини: один оберт = одна секунда роботи шини --------------------------
const arcOnTop = (cx, cy, r, a0, a1, z, steps = 12) => {
  const pts = [];
  for (let i = 0; i <= steps; i++) {
    const a = a0 + ((a1 - a0) * i) / steps;
    pts.push([cx + Math.sin(a) * r, cy - Math.cos(a) * r]);
  }
  return k.onTop(pts, z, P);
};
const sectorOnTop = (cx, cy, r0, r1, a0, a1, z, steps = 8) => {
  const pts = [];
  for (let i = 0; i <= steps; i++) { const a = a0 + ((a1 - a0) * i) / steps; pts.push([cx + Math.sin(a) * r1, cy - Math.cos(a) * r1]); }
  for (let i = steps; i >= 0; i--) { const a = a0 + ((a1 - a0) * i) / steps; pts.push([cx + Math.sin(a) * r0, cy - Math.cos(a) * r0]); }
  return k.onTop(pts, z, P, true);
};
function dial() {
  const out = [];
  const [x, y] = DIAL;
  out.push(S(k.cylinder(x, y, 7, 0, 1.5, P, 28), { tone: "lo" }));
  out.push(S(k.cylinder(x, y, 3, 1.5, DIAL_Z - 1.5, P, 20), { tone: "mid", crease: "none", inner: L(k.sideArc(x, y, 3, 4.5, P, 12), { tone: "faint" }) }));
  out.push(S(k.cylinder(x, y, DIAL_R, DIAL_Z, DIAL_H, P, 64, 0.6), { tone: "hi", crease: "lo", inner: L(k.sideArc(x, y, DIAL_R, DIAL_TOP - 2.6, P, 40), { tone: "faint" }) }));
  out.push(L(k.knurl(x, y, DIAL_R, DIAL_TOP - 2.6, DIAL_TOP, 72, P, 0.3), { tone: "lo" }));
  out.push(L(k.ring(x, y, DIAL_R - 2, DIAL_TOP, P, 64), { tone: "lo" }));
  // 20 поділок — 20 кадрів екрана; великі (кожна 5-та) — читання годинника
  const ticks = k.radialTicks(x, y, DIAL_R - 2, 1000 / FRAME_MS, RTC_MS / FRAME_MS, DIAL_TOP, [1.4, 3], P);
  out.push(L(ticks.minor, { tone: "lo" }), L(ticks.major, { tone: "mid" }));
  // Дуги зайнятості: передача кадру на SSD1306, 23 мс з кожних 50
  const frameArc = (2 * Math.PI * FRAME_MS) / 1000;
  const arcs = [];
  for (let f = 0; f < 1000 / FRAME_MS; f++) {
    const t0 = f * FRAME_MS + (f % (RTC_MS / FRAME_MS) === 0 ? RTC_DEV.ms : 0) + (f === 0 ? BME_DEV.ms : 0);
    const a0 = (2 * Math.PI * t0) / 1000;
    const a1 = a0 + (frameArc * OLED_DEV.ms) / FRAME_MS;
    arcs.push(sectorOnTop(x, y, DIAL_R - 7.8, DIAL_R - 6.2, a0, a1, DIAL_TOP, 8));
  }
  out.push(`<path class="busy-band" d="${arcs.join("")}"/>`);
  out.push(L(k.ring(x, y, DIAL_R - 9.4, DIAL_TOP, P, 48), { tone: "faint" }));
  // Позначка датчика: раз на оберт, на початку секунди
  out.push(D([at([x, y - (DIAL_R - 11.6), DIAL_TOP])], { size: 0.7, tone: "hi" }));
  // Головка й вушко
  out.push(S(k.slabOf({ x: x + DIAL_R - 1, y: y - 2.2, w: 4.6, d: 4.4, r: 1 }, DIAL_Z + 1.5, 3.4, P, 3), { tone: "mid" }));
  out.push(S(k.slabOf({ x: x + DIAL_R + 3.2, y: y - 3, w: 2.4, d: 6, r: 1 }, DIAL_Z + 1, 4.4, P, 3), { tone: "mid" }));
  out.push(L(k.ring(x, y, 3, DIAL_TOP, P, 24), { tone: "mid" }));
  return out.join("");
}
const needleAt = (turn) => {
  const a = turn * Math.PI * 2;
  const [x, y] = DIAL;
  return k.lineOnTop([x - Math.sin(a) * 3, y + Math.cos(a) * 3], [x + Math.sin(a) * (DIAL_R - 3.4), y - Math.cos(a) * (DIAL_R - 3.4)], DIAL_TOP + 0.2, P);
};

// ---- Підсвічування транзакції: шлях від плати до модуля по обох рейках ------------
function litPaths() {
  const sdaX = gpio(8)[0];
  const sclX = gpio(9)[0];
  const board = [boardDrop("sda"), boardDrop("scl")].map((w) => wireOf(w, "lit")).join("");
  const per = DEVICES.map(({ key }) => {
    const pins = BUS_PINS[key];
    const rails = L(railLine(RAIL.sda, sdaX, pins.sda[0]) + railLine(RAIL.scl, sclX, pins.scl[0]), { tone: "lit" });
    const drops = wireOf(moduleDrop(key, "sda"), "lit") + wireOf(moduleDrop(key, "scl"), "lit");
    return `<g data-bus="${key}" opacity="0">${rails}${drops}</g>`;
  }).join("");
  return `<g data-bus="board" opacity="0">${board}</g>${per}`;
}

// ---- Складання -----------------------------------------------------------------
const back = [
  { c: [BZM.x + BZM.w / 2, BZM.y + BZM.d / 2], svg: buzzer() },
  { c: [ENC.x + ENC.w / 2, ENC.y + ENC.d / 2], svg: encoder() + `<g data-part="knob">${knob()}<path data-part="pointer" class="iso-line" data-tone="hi" data-free="start" d="${pointerAt(0)}" style="stroke-width:1"/></g>` },
  { c: [PCB.x + PCB.w / 2, PCB.y + PCB.d / 2], svg: board() },
  { c: DIAL, svg: dial() },
].sort((a, b) => depth2(a.c) - depth2(b.c));
const front = [
  { c: [BME.x + BME.w / 2, BME.y + BME.d / 2], svg: bme() },
  { c: [RTC.x + RTC.w / 2, RTC.y + RTC.d / 2], svg: rtc() },
  { c: [OLED.x + OLED.w / 2, OLED.y + OLED.d / 2], svg: oled() },
].sort((a, b) => depth2(a.c) - depth2(b.c));

const style = `<style>
.oled-field{fill:var(--oled-bg)}
.oled-text text{fill:var(--oled-ink);font-family:ui-monospace,SFMono-Regular,Menlo,monospace;font-weight:600;letter-spacing:.1px}
.iso{--oled-bg:#0b0d10;--oled-ink:#cfe9ff}
.iso[data-theme="light"]{--oled-bg:#1a1d22;--oled-ink:#e8f4ff}
.busy-band{fill:var(--anatomy-mid);stroke:none}
[data-bus] .iso-line{stroke-width:1.3}
[data-part="knob"]{cursor:pointer}
</style>`;

const svg = k.figureSvg({
  width: WIDTH,
  height: HEIGHT,
  label:
    "Макет метеостанції на монтажній пластині: плата ESP32-S3 DevKitC-1, від виводів GPIO8 і GPIO9 ідуть дві рейки шини I2C — SDA і SCL. На рейках висять три модулі: датчик BME280 (адреса 0x76), годинник DS1307 з батарейкою (0x68) і екран SSD1306 128 на 64 (0x3C). Ззаду — енкодер на GPIO4, 5, 6 і зумер на GPIO7, праворуч — кругла шкала: один оберт стрілки — одна секунда роботи шини, у десять разів повільніше. Під час кожної передачі світиться шлях по рейках від плати до модуля, з яким вона говорить.",
  body: [
    style,
    plate(),
    ...back.map((item) => item.svg),
    lanes(),
    stop(RAIL_X0 - 5),
    rail(RAIL.sda),
    rail(RAIL.scl),
    stop(RAIL_X1),
    wireOf(boardDrop("sda")),
    wireOf(boardDrop("scl")),
    ...front.map((item) => item.svg),
    ...DEVICES.flatMap(({ key }) => [wireOf(moduleDrop(key, "sda")), wireOf(moduleDrop(key, "scl"))]),
    litPaths(),
    `<g data-part="waves"></g>`,
    `<path data-part="needle" class="iso-line" data-tone="lit" data-free="end" d="${needleAt(0)}" style="stroke-width:1.1"/>`,
  ],
});

const live = `
const P = ${JSON.stringify(P)};
const DEVICES = ${JSON.stringify(DEVICES.map(({ key, name, addr, what, bytes, hz, ms }) => ({ key, name, addr, what, bytes, hz, ms })))};
const FRAME_MS = ${FRAME_MS}, RTC_MS = ${RTC_MS}, SENSOR_MS = ${SENSOR_MS}, SLOW = ${SLOW}, BUSY = ${BUSY};
const MENU = ${JSON.stringify(MENU)}, DETENT_DEG = ${DETENT_DEG}, LOG_S = ${LOG_S}, LOG_CAP = ${LOG_CAP};
const DIAL = ${JSON.stringify(DIAL)}, DIAL_R = ${DIAL_R}, DIAL_TOP = ${DIAL_TOP};
const KNOB = ${JSON.stringify(KNOB)}, KNOB_R = ${KNOB_R}, KNOB_TOP = ${KNOB_TOP};
const BZ = ${JSON.stringify(BZ)}, BZ_R = ${BZ_R}, BZ_TOP = ${BZ_TOP};
const needleAt = ${needleAt.toString().replace("k.lineOnTop", "lineOnTop")};
const pointerAt = ${pointerAt.toString().replace("k.lineOnTop", "lineOnTop")};
const stage = document.querySelector(".iso-stage");
const svg = stage.querySelector("svg");
const lit = Object.fromEntries([...svg.querySelectorAll("[data-bus]")].map((g) => [g.dataset.bus, g]));
const needle = svg.querySelector('[data-part="needle"]');
const pointer = svg.querySelector('[data-part="pointer"]');
const knobEl = svg.querySelector('[data-part="knob"]');
const waves = svg.querySelector('[data-part="waves"]');
const line1 = svg.querySelector('.oled-text [data-line="1"]');
const line2 = svg.querySelector('.oled-text [data-line="2"]');
const readout = document.querySelector("[data-readout]");
const still = matchMedia("(prefers-reduced-motion: reduce)");
const fmt = (v, n = 1) => v.toFixed(n).replace(".", ",");

// Розклад однієї секунди шини, як у головному циклі main.c:
// на початку кадру спершу годинник (коли настав його час), потім датчик, потім кадр екрана.
const SCHEDULE = [];
for (let f = 0; f < 1000 / FRAME_MS; f++) {
  let t = f * FRAME_MS;
  if (f % (RTC_MS / FRAME_MS) === 0) { SCHEDULE.push({ dev: 1, t0: t, t1: t + DEVICES[1].ms }); t += DEVICES[1].ms; }
  if (f === 0) { SCHEDULE.push({ dev: 0, t0: t, t1: t + DEVICES[0].ms }); t += DEVICES[0].ms; }
  SCHEDULE.push({ dev: 2, t0: t, t1: t + DEVICES[2].ms });
}
// Усі передачі, що перетинають проміжок часу шини [a, b): кадр анімації довший за читання годинника
const hitsIn = (a, b) => {
  const out = [];
  for (let base = Math.floor(a / 1000) * 1000; base <= b; base += 1000)
    for (const s of SCHEDULE) if (base + s.t1 > a && base + s.t0 <= Math.max(a, b - 1e-9)) out.push(s.dev);
  return out;
};
let busMs = still.matches ? 30 : 0;   // час шини, мс
let prevMs = busMs;
let level = [0, 0, 0], hold = 0, holdDev = 2, last = 0, frame = 0, visible = false;
let menu = 0, detents = 0, angle = 0, lastDev = 2, chirp = 0, touring = !still.matches, tourClock = 0, idleTimer = 0;
const START_S = 12 * 3600 + 34 * 60 + 50;

function clock(s) {
  const t = Math.floor(START_S + s) % 86400;
  const p = (v) => String(v).padStart(2, "0");
  return p(Math.floor(t / 3600)) + ":" + p(Math.floor(t / 60) % 60) + ":" + p(t % 60);
}
function screen() {
  // Екран показує те, що було в буфері на початку останнього кадру; годинник — останнє читання DS1307
  const rtcS = Math.floor(busMs / RTC_MS) * RTC_MS / 1000;
  const records = Math.min(LOG_CAP, Math.floor(busMs / 1000 / LOG_S) + 1);
  const rows = {
    MAIN: [clock(rtcS), "23.4C  45%"],
    HISTORY: ["HISTORY", records + " REC"],
    INTERVAL: ["INTERVAL", LOG_S + " s"],
    "SET TIME": ["SET TIME", clock(rtcS)],
    "CLEAR LOG": ["CLEAR LOG", "ERASE?"],
  }[MENU[menu]];
  if (line1.textContent !== rows[0]) line1.textContent = rows[0];
  if (line2.textContent !== rows[1]) line2.textContent = rows[1];
}
function turn(dir) {
  detents += dir;
  menu = ((menu + dir) % MENU.length + MENU.length) % MENU.length;
  chirp = 1;
}
function draw(dt) {
  const hits = hitsIn(prevMs, busMs);
  prevMs = busMs;
  if (hits.length) lastDev = hits[hits.length - 1];
  const short = hits.includes(0) ? 0 : hits.includes(1) ? 1 : undefined; // рідше — важливіше
  if (short !== undefined) { holdDev = short; hold = 0.9; } else hold = Math.max(0, hold - dt);
  level = level.map((v, i) => {
    if (hits.includes(i)) return 1;
    const fade = still.matches ? 0 : v * Math.exp(-dt / 0.22);
    return i === holdDev && i !== 2 ? Math.max(fade, hold / 0.9) : fade; // коротке читання світиться, поки його видно в показнику
  });
  DEVICES.forEach((d, i) => lit[d.key].setAttribute("opacity", level[i].toFixed(2)));
  lit.board.setAttribute("opacity", Math.max(...level).toFixed(2));
  needle.setAttribute("d", needleAt((busMs % 1000) / 1000));
  const want = detents * DETENT_DEG;
  angle = still.matches ? want : angle + (want - angle) * (1 - Math.exp(-dt / 0.06));
  pointer.setAttribute("d", pointerAt(angle));
  if (chirp > 0) {
    chirp = Math.max(0, chirp - dt / 0.45);
    const rs = [];
    for (let n = 0; n < 3; n++) {
      const s = Math.min(1, (1 - chirp) * 1.6 - n * 0.25);
      if (s <= 0) continue;
      rs.push('<path class="iso-line" data-tone="lit" opacity="' + (0.9 * (1 - s)).toFixed(2) + '" d="' + ringPath(s) + '"/>');
    }
    waves.innerHTML = rs.join("");
  } else if (waves.firstChild) waves.innerHTML = "";
  screen();
  const d = DEVICES[hold > 0 ? holdDev : lastDev];
  const text = d.addr + " " + d.name + " · " + d.bytes + " Б · " + fmt(d.ms, d.ms < 1 ? 2 : 1) + " мс";
  if (readout.textContent !== text) readout.textContent = text;
}
const ringPath = (s) => ring_(BZ[0], BZ[1], 2.2 + s * (BZ_R - 2.6), BZ_TOP + 0.2);
const ring_ = (x, y, r, z) => { const pts = []; for (let i = 0; i <= 40; i++) { const a = i / 40 * Math.PI * 2; pts.push([x + Math.cos(a) * r, y + Math.sin(a) * r]); } return onTop(pts, z, P); };

function tick(now) {
  const raw = last ? (now - last) / 1000 : 1 / 60;
  const dt = Math.min(raw, 1 / 20);
  last = now;
  if (!still.matches) busMs += Math.min(raw, 0.5) * 1000 * SLOW; // час шини не відстає від годинника навіть при рідких кадрах
  if (touring) {
    tourClock += dt;
    if (tourClock > 2.6) { tourClock = 0; turn(1); }
  }
  draw(dt);
  frame = visible && !still.matches ? requestAnimationFrame(tick) : 0;
}
const run = () => { if (!frame && visible) { last = 0; frame = requestAnimationFrame(tick); } if (still.matches) draw(0); };
const takeOver = () => { touring = false; clearTimeout(idleTimer); idleTimer = setTimeout(() => { if (!still.matches) { touring = true; tourClock = 0; } }, 6000); run(); };
new IntersectionObserver((entries) => { visible = entries[entries.length - 1].isIntersecting; if (visible) run(); }, { rootMargin: "120px 0px" }).observe(stage);

knobEl.addEventListener("click", () => { turn(1); takeOver(); });
knobEl.addEventListener("wheel", (e) => { e.preventDefault(); turn(e.deltaY > 0 ? 1 : -1); takeOver(); }, { passive: false });
stage.addEventListener("keydown", (e) => {
  const dir = { ArrowRight: 1, ArrowDown: 1, ArrowLeft: -1, ArrowUp: -1 }[e.key];
  if (!dir) return;
  e.preventDefault();
  turn(dir);
  takeOver();
});
draw(1 / 60);
`;

const body = k.plateHtml({
  fig: "Рис. 1",
  title: "Одна шина I2C на трьох",
  hint: "Клік по ручці енкодера або ← →",
  readout: "0x3C SSD1306",
  keys: [
    { mark: "lit", label: "Шлях поточної передачі по рейках SDA і SCL та стрілка часу шини" },
    { mark: "raised", label: "Модулі зліва направо: BME280 0x76, DS1307 0x68, SSD1306 0x3C" },
  ],
  caption:
    `Плата ESP32-S3 веде одну шину I2C (SDA — GPIO8, SCL — GPIO9, 400 кГц), і на ній висять три модулі; кожен відповідає лише на свою адресу. Шкала праворуч — одна секунда шини, показана в 10 разів повільніше: 20 поділок — 20 кадрів екрана, дуги — передача кадру SSD1306 (${OLED_DEV.bytes} Б, ${OLED_DEV.ms.toFixed(1)} мс з кожних 50), великі поділки — читання годинника DS1307 4 рази на секунду (${RTC_DEV.bytes} Б на 100 кГц, ${RTC_DEV.ms.toFixed(1)} мс), точка — читання BME280 раз на секунду (${BME_DEV.bytes} Б, ${BME_DEV.ms.toFixed(2)} мс). Разом шина зайнята приблизно на ${Math.round(BUSY * 100)} %, майже все — екран. Енкодер (GPIO4/5/6) гортає меню з клацанням зумера (GPIO7). Усі часи — розрахунок із коду прошивки, а не вимір: плата ще не зібрана. Значення температури й вологості на екрані — приклад.`,
  body: `<div class="iso-stage" tabindex="0" role="group" aria-label="Метеостанція на одній шині I2C: стрілками вліво і вправо або кліком по ручці гортайте меню">${svg}</div>`,
});

const file = theme === "light" ? "i2c-figure-light.html" : "i2c-figure.html";
writeFileSync(join(HERE, file), k.pageHtml({ title: "Одна шина I2C на трьох", theme, body, script: kitScript() + live }));
console.log("wrote", file, "busy", (BUSY * 100).toFixed(1) + "%", DEVICES.map((d) => d.name + " " + d.ms.toFixed(2) + "ms").join(", "));
