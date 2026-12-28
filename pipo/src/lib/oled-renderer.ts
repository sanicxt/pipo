import { ACTS, EYE_STYLES, LOOKS, type EyeStyle } from './face-looks';

export const OLED_W = 128;
export const OLED_H = 64;

export interface MirrorConfig {
  /** Index into EYE_STYLES. */
  style: number;
  expression: string;
  mouth: string;
  lookX: number;
  lookY: number;
  breathingEnabled: boolean;
  breathingIntensity: number;
  breathingSpeed: number;
  depth?: number;
  edgeMode?: number;
  transitionStyle?: number;
  power: boolean;
}

// A port of the firmware's face engine (mochi_eyes_engine.cpp, face_shapes.cpp,
// face_looks.cpp) onto a 128x64 1-bit framebuffer. The looks and acts come from
// face-looks.ts, which is generated from the firmware's tables.

const DEG = Math.PI / 180;
const BAYER = [
  [0, 8, 2, 10],
  [12, 4, 14, 6],
  [3, 11, 1, 9],
  [15, 7, 13, 5],
];

type FillMode = 'solid' | 'clear' | 'dither25' | 'dither50' | 'dither75';

interface Vec2 {
  x: number;
  y: number;
}

interface HeadPose {
  yaw: number;
  pitch: number;
  roll: number;
  z: number;
  tx: number;
  ty: number;
  sx: number;
  sy: number;
}

const UNIT_CIRCLE: Vec2[] = Array.from({ length: 24 }, (_, i) => {
  const a = (Math.PI * 2 * i) / 24;
  return { x: Math.cos(a), y: Math.sin(a) };
});

const HALF_CIRCLE: Vec2[] = Array.from({ length: 13 }, (_, i) => {
  const a = (Math.PI * i) / 12;
  return { x: Math.cos(a), y: Math.sin(a) };
});

const HEART_PTS: readonly [number, number][] = [
  [0, -5], [0.9, -7.71], [2.74, -9.99], [5.66, -11.61], [9.2, -11.8], [12.62, -10.36], [15.1, -7.56],
  [16, -4], [15.1, -0.26], [9.2, 6.56], [0, 17], [-9.2, 6.56], [-15.1, -0.26], [-16, -4], [-15.1, -7.56],
  [-12.62, -10.36], [-9.2, -11.8], [-5.66, -11.61], [-2.74, -9.99], [-0.9, -7.71],
];

function clamp(v: number, lo: number, hi: number): number {
  return v < lo ? lo : v > hi ? hi : v;
}

function easeOutBack(t: number): number {
  const c1 = 0.9;
  const c3 = c1 + 1;
  const u = t - 1;
  return 1 + c3 * u * u * u + c1 * u * u;
}

class Spring {
  x = 0;
  v = 0;
  snap(val: number) {
    this.x = val;
    this.v = 0;
  }
  step(target: number, omega: number, zeta: number, dt: number) {
    if (dt <= 0) return;
    const n = Math.min(8, Math.floor(dt * omega * 2) + 1);
    const h = dt / n;
    const k = omega * omega;
    const c = 2 * zeta * omega;
    for (let i = 0; i < n; i++) {
      this.v += (k * (target - this.x) - c * this.v) * h;
      this.x += this.v * h;
    }
  }
}

class Eased {
  cur = 0;
  tgt = 0;
  set(v: number) {
    this.cur = v;
    this.tgt = v;
  }
  step(speed: number, dt: number) {
    if (this.cur === this.tgt) return;
    this.cur += (this.tgt - this.cur) * (1 - Math.exp(-speed * dt));
  }
}

class Path2D1Bit {
  pts: Vec2[] = [];
  ends: number[] = [];

  clear() {
    this.pts.length = 0;
    this.ends.length = 0;
  }

  add(x: number, y: number) {
    this.pts.push({ x, y });
  }

  closeContour() {
    const start = this.ends.length > 0 ? this.ends[this.ends.length - 1] : 0;
    if (this.pts.length - start < 3) {
      this.pts.length = start;
      return;
    }
    this.ends.push(this.pts.length);
  }

  /** Turns every contour round, so it cuts instead of fills. */
  reverse() {
    let start = 0;
    for (const end of this.ends) {
      const part = this.pts.slice(start, end).reverse();
      this.pts.splice(start, part.length, ...part);
      start = end;
    }
  }

  clone(): Path2D1Bit {
    const copy = new Path2D1Bit();
    copy.pts = this.pts.map((p) => ({ x: p.x, y: p.y }));
    copy.ends = this.ends.slice();
    return copy;
  }

  ellipse(cx: number, cy: number, rx: number, ry: number, reverse = false) {
    for (let i = 0; i < 24; i++) {
      const p = UNIT_CIRCLE[reverse ? (24 - i) % 24 : i];
      this.add(cx + p.x * rx, cy + p.y * ry);
    }
    this.closeContour();
  }

  circle(cx: number, cy: number, r: number, reverse = false) {
    this.ellipse(cx, cy, r, r, reverse);
  }

  rrect(x: number, y: number, w: number, h: number, r: number, reverse = false) {
    if (w <= 0 || h <= 0) return;
    const rad = clamp(r, 0, Math.min(w, h) * 0.5);
    const cxs = [x + rad, x + w - rad, x + w - rad, x + rad];
    const cys = [y + rad, y + rad, y + h - rad, y + h - rad];
    const starts = [12, 18, 0, 6];
    const tmp: Vec2[] = [];
    for (let c = 0; c < 4; c++) {
      if (rad < 0.5) {
        tmp.push({ x: cxs[c], y: cys[c] });
        continue;
      }
      for (let k = 0; k <= 6; k++) {
        const p = UNIT_CIRCLE[(starts[c] + k) % 24];
        tmp.push({ x: cxs[c] + p.x * rad, y: cys[c] + p.y * rad });
      }
    }
    if (reverse) {
      for (let i = tmp.length - 1; i >= 0; i--) this.add(tmp[i].x, tmp[i].y);
    } else {
      for (let i = 0; i < tmp.length; i++) this.add(tmp[i].x, tmp[i].y);
    }
    this.closeContour();
  }

  stroke(line: Vec2[], width: number) {
    if (line.length < 2) return;
    const hw = width * 0.5;
    const normals: Vec2[] = [];
    for (let i = 0; i < line.length; i++) {
      const a = line[i > 0 ? i - 1 : 0];
      const b = line[i < line.length - 1 ? i + 1 : line.length - 1];
      const dx = b.x - a.x;
      const dy = b.y - a.y;
      const len = Math.hypot(dx, dy);
      normals.push(len < 1e-4 ? { x: 0, y: -1 } : { x: -dy / len, y: dx / len });
    }
    for (let i = 0; i < line.length; i++) {
      this.add(line[i].x + normals[i].x * hw, line[i].y + normals[i].y * hw);
    }
    for (let i = line.length - 1; i >= 0; i--) {
      this.add(line[i].x - normals[i].x * hw, line[i].y - normals[i].y * hw);
    }
    this.closeContour();
  }

  vstroke(line: Vec2[], thickness: number) {
    if (line.length < 2) return;
    for (let i = 0; i < line.length; i++) this.add(line[i].x, line[i].y);
    for (let i = line.length - 1; i >= 0; i--) this.add(line[i].x, line[i].y + thickness);
    this.closeContour();
  }

  bounds(): { x0: number; y0: number; x1: number; y1: number } {
    if (this.pts.length === 0) return { x0: 0, y0: 0, x1: 0, y1: 0 };
    let x0 = this.pts[0].x;
    let x1 = x0;
    let y0 = this.pts[0].y;
    let y1 = y0;
    for (let i = 1; i < this.pts.length; i++) {
      const p = this.pts[i];
      if (p.x < x0) x0 = p.x;
      if (p.x > x1) x1 = p.x;
      if (p.y < y0) y0 = p.y;
      if (p.y > y1) y1 = p.y;
    }
    return { x0, y0, x1, y1 };
  }
}

export class Framebuffer1Bit {
  data = new Uint8Array(OLED_W * OLED_H);

  clear() {
    this.data.fill(0);
  }

  span(y: number, x0: number, x1: number, mode: FillMode) {
    if (y < 0 || y >= OLED_H) return;
    const a = x0 < 0 ? 0 : x0;
    const b = x1 > OLED_W ? OLED_W : x1;
    if (a >= b) return;
    const rowOff = y * OLED_W;
    if (mode === 'solid') {
      for (let x = a; x < b; x++) this.data[rowOff + x] = 1;
    } else if (mode === 'clear') {
      for (let x = a; x < b; x++) this.data[rowOff + x] = 0;
    } else {
      const level = mode === 'dither25' ? 4 : mode === 'dither50' ? 8 : 12;
      const bayer = BAYER[y & 3];
      for (let x = a; x < b; x++) {
        if (bayer[x & 3] < level) this.data[rowOff + x] = 1;
      }
    }
  }

  fill(path: Path2D1Bit, mode: FillMode) {
    if (path.ends.length === 0) return;
    interface Edge { ya: number; yb: number; xa: number; slope: number; dir: number; }
    const edges: Edge[] = [];
    let ymin = Infinity;
    let ymax = -Infinity;
    let start = 0;
    for (let c = 0; c < path.ends.length; c++) {
      const end = path.ends[c];
      for (let i = start; i < end; i++) {
        const p0 = path.pts[i];
        const p1 = path.pts[i + 1 < end ? i + 1 : start];
        let x0 = p0.x;
        let y0 = p0.y;
        let x1 = p1.x;
        let y1 = p1.y;
        if (Math.abs(y1 - y0) < 1e-5) continue;
        let dir = 1;
        if (y0 > y1) {
          [x0, x1] = [x1, x0];
          [y0, y1] = [y1, y0];
          dir = -1;
        }
        edges.push({ ya: y0, yb: y1, xa: x0, slope: (x1 - x0) / (y1 - y0), dir });
        if (y0 < ymin) ymin = y0;
        if (y1 > ymax) ymax = y1;
      }
      start = end;
    }
    if (edges.length === 0) return;

    const r0 = Math.max(0, Math.ceil(ymin - 0.5));
    const r1 = Math.min(OLED_H, Math.ceil(ymax - 0.5));
    const xs: { x: number; dir: number }[] = [];

    for (let row = r0; row < r1; row++) {
      const yc = row + 0.5;
      xs.length = 0;
      for (let k = 0; k < edges.length; k++) {
        const e = edges[k];
        if (e.ya <= yc && e.yb > yc) {
          xs.push({ x: e.xa + (yc - e.ya) * e.slope, dir: e.dir });
        }
      }
      if (xs.length < 2) continue;
      xs.sort((a, b) => a.x - b.x);
      let winding = 0;
      let left = 0;
      for (let i = 0; i < xs.length; i++) {
        const prev = winding;
        winding += xs[i].dir;
        if (prev === 0 && winding !== 0) {
          left = xs[i].x;
        } else if (prev !== 0 && winding === 0) {
          this.span(row, Math.ceil(left - 0.5), Math.ceil(xs[i].x - 0.5), mode);
        }
      }
    }
  }

  fillRect(x: number, y: number, w: number, h: number, val: 0 | 1) {
    const mode: FillMode = val ? 'solid' : 'clear';
    const x0 = Math.floor(x);
    const x1 = Math.floor(x + w);
    for (let ry = Math.floor(y); ry < Math.floor(y + h); ry++) {
      this.span(ry, x0, x1, mode);
    }
  }

  fillCircle(cx: number, cy: number, r: number, val: 0 | 1) {
    const p = new Path2D1Bit();
    p.circle(cx, cy, r);
    this.fill(p, val ? 'solid' : 'clear');
  }
}

class Projector {
  private m = [1, 0, 0, 0, 1, 0, 0, 0, 1];
  private cx = 64;
  private cy = 32;
  private f = 110;
  private tz = 0;
  private sx = 1;
  private sy = 1;

  setup(p: HeadPose, cx: number, cy: number, focal = 110) {
    const cyw = Math.cos(p.yaw * DEG);
    const syw = Math.sin(p.yaw * DEG);
    const cp = Math.cos(p.pitch * DEG);
    const sp = Math.sin(p.pitch * DEG);
    const cr = Math.cos(p.roll * DEG);
    const sr = Math.sin(p.roll * DEG);

    const a00 = cyw;
    const a01 = syw * sp;
    const a02 = syw * cp;
    const a11 = cp;
    const a12 = -sp;

    this.m[0] = cr * a00;
    this.m[1] = cr * a01 - sr * a11;
    this.m[2] = cr * a02 - sr * a12;
    this.m[3] = sr * a00;
    this.m[4] = sr * a01 + cr * a11;
    this.m[5] = sr * a02 + cr * a12;
    this.m[6] = -syw;
    this.m[7] = cyw * sp;
    this.m[8] = cyw * cp;
    this.cx = cx + p.tx;
    this.cy = cy + p.ty;
    this.f = focal;
    this.tz = p.z;
    this.sx = p.sx;
    this.sy = p.sy;
  }

  project(x: number, y: number, z = 0): Vec2 {
    const sx = x * this.sx;
    const sy = y * this.sy;
    const rx = this.m[0] * sx + this.m[1] * sy + this.m[2] * z;
    const ry = this.m[3] * sx + this.m[4] * sy + this.m[5] * z;
    let rz = this.m[6] * sx + this.m[7] * sy + this.tz;
    if (rz > this.f * 0.8) rz = this.f * 0.8;
    const s = this.f / (this.f - rz);
    return { x: this.cx + rx * s, y: this.cy + ry * s };
  }

  projectPath(path: Path2D1Bit, z = 0) {
    for (let i = 0; i < path.pts.length; i++) {
      path.pts[i] = this.project(path.pts[i].x, path.pts[i].y, z);
    }
  }
}

// EyeParam indices: [ox, oy, h, w, slopeTop, slopeBottom, radiusTop, radiusBottom, bend, fold, star]
type EyeTuple = [number, number, number, number, number, number, number, number, number, number, number];
type TransStyle = 'morph' | 'slide' | 'turn' | 'wipe';

const lookOf = (key: string) => LOOKS[key] ?? LOOKS.neutral;
const lookEye = (v: readonly number[]): EyeTuple =>
  v.map((n, i) => (i === 4 || i === 5 ? n / 100 : n)) as EyeTuple;

// The layout the looks are drawn in, px; the eye style scales inside it.
const EW = 36;
const EH = 36;
const ES = 10;
const EYE_CX = [-(EW + ES) / 2, (EW + ES) / 2];

const styleOf = (i: number): EyeStyle => EYE_STYLES[i] ?? EYE_STYLES[0];

function styledAct(act: string, st: EyeStyle): string {
  return act === 'Idle' ? st.idle : act === 'Hop' ? st.happy : act === 'Dance' ? st.dance : act;
}

function styleEye(s: EyeTuple, st: EyeStyle): EyeTuple {
  const o = [...s] as EyeTuple;
  if (s[9] > 1) {
    o[3] *= st.line;
    o[2] *= 0.4 + 0.6 * st.h;
    o[9] *= 0.4 + 0.6 * st.h;
  } else if (s[2] > 12) {
    o[3] *= st.w;
    o[2] *= st.h;
  } else if (Math.abs(s[8]) > 1) {
    o[3] *= 0.35 + 0.65 * st.w;
    o[2] *= st.line;
    o[8] *= 0.35 + 0.65 * st.h;
  }
  o[6] *= st.corner;
  o[7] *= st.corner;
  o[0] -= st.apart;
  return o;
}

const styleBrow = (b: readonly number[], st: EyeStyle): number[] => [
  b[0] * (0.3 + 0.7 * st.h), b[1], b[2], b[3] * st.brow,
];

/** The mouth each expression brings with it, as a mouth command. */
export const mouthForExpression = (key: string): string => lookOf(key).mouth;

interface ActPose {
  x: number; y: number; roll: number; yaw: number; sx: number; sy: number; open: number; mouth: number;
}

function actPose(act: string, t: number, st: EyeStyle): ActPose {
  const keys = ACTS[act] ?? ACTS.Idle;
  const len = keys[keys.length - 1][0];
  const at = (t * 20) % len;
  let i = 1;
  while (i < keys.length - 1 && at > keys[i][0]) i++;
  const p = keys[i - 1];
  const q = keys[i];
  let u = clamp(((at - p[0]) / (q[0] - p[0])) * st.snap, 0, 1);
  u = u * u * (3 - 2 * u);
  const m = (k: number) => p[k] + (q[k] - p[k]) * u;
  const k = st.reach;
  return {
    x: m(1) * k, y: m(2) * k, roll: m(3) * k, yaw: m(4) * k, sx: (m(5) / 100) * k, sy: (m(6) / 100) * k,
    open: m(7) / 100, mouth: m(8),
  };
}

function autoStyle(from: string, to: string): TransStyle {
  if (to === 'sleepy' || from === 'sleepy') return 'wipe';
  if (lookOf(from).valence * lookOf(to).valence < 0) return 'turn';
  return lookOf(to).antic === 'lookaway' ? 'slide' : 'morph';
}

function scaleEye(s: EyeTuple, sx: number, sy: number, open: number, mirror: number, flat: boolean): EyeTuple {
  const rs = Math.min(sx, sy);
  const shut = open < 0.4 ? 1 - open * 2.5 : 0;
  const full = s[2] * sy;
  const lid = s[2] > 12 && s[9] < 1 && !flat ? shut * 6 : 0;
  return [
    s[0] * sx * mirror, s[1] * sy, Math.max(Math.min(full, 3.4 * rs + 0.4), full * open), s[3] * sx,
    s[4] * mirror * (1 - shut), s[5] * mirror * (1 - shut), Math.max(0, s[6] * rs), Math.max(0, s[7] * rs),
    (s[8] * (1 - (lid > 0 ? shut : 0)) - lid) * sy, s[9] * sx * mirror, open > 0.5 ? s[10] : 0,
  ];
}

function buildBrow(
  path: Path2D1Bit, brow: readonly number[], cx: number, cy: number, sx: number, sy: number, mirror: number,
) {
  path.clear();
  const half = brow[3] * 0.5 * sx;
  if (half < 1.5) return;
  const line: Vec2[] = [];
  for (let i = 0; i < 7; i++) {
    const u = -1 + i / 3;
    line.push({
      x: cx + (u * half - 3 * sx) * mirror,
      y: cy + (-brow[0] + brow[1] * 0.5 * u - brow[2] * (1 - u * u)) * sy,
    });
  }
  path.stroke(line, Math.max(1.2, 3.2 * Math.min(sx, sy)));
}

function addHeart(path: Path2D1Bit, cx: number, cy: number, scale: number) {
  for (const [x, y] of HEART_PTS) path.add(cx + x * scale, cy + (y - 1) * scale);
  path.closeContour();
}

const frac = (v: number) => v - Math.floor(v);
const hump = (p: number) => 4 * p * (1 - p);

/** One frame of the symbol beside the head; see draw_fx() in face_looks.cpp. */
function drawFx(fx: string, t: number, amount: number, draw: (p: Path2D1Bit, mode: FillMode) => void) {
  if (amount < 0.05 || fx === 'none') return;
  const path = new Path2D1Bit();
  const flush = (mode: FillMode = 'solid') => {
    if (path.ends.length) draw(path, mode);
    path.clear();
  };
  switch (fx) {
    case 'hearts':
      for (let i = 0; i < 4; i++) {
        const p = frac(t * 0.42 + i * 0.27);
        const x = (i & 1 ? 1 : -1) * (50 + 5 * Math.sin(t * 2 + i * 1.9));
        const grow = Math.min(1, p * 5) * Math.min(1, (1 - p) * 4);
        addHeart(path, x, 18 - 44 * p, amount * grow * (i < 2 ? 0.34 : 0.22));
      }
      flush();
      break;
    case 'sparkles':
      [[-54, -20, 6], [53, -17, 7], [-57, 12, 4], [58, 10, 5], [0, -26, 4]].forEach(([x, y, r], i) => {
        addStar(path, x, y, amount * r * hump(frac(t * 0.8 + i * 0.37)) + 0.2);
      });
      flush();
      break;
    case 'notes':
      for (let i = 0; i < 2; i++) {
        const p = frac(t * 0.36 + i * 0.5);
        const x = (i ? -1 : 1) * (49 + 9 * p) + 3 * Math.sin(t * 3.5 + i * 2);
        const y = 4 - 30 * p;
        const s = amount * Math.min(1, p * 6) * Math.min(1, (1 - p) * 5);
        if (s < 0.3) continue;
        path.ellipse(x, y, 2.9 * s, 2.3 * s);
        path.rrect(x + 1.5 * s, y - 10 * s, 1.5, 10 * s, 0);
        path.stroke(
          [{ x: x + 2 * s, y: y - 9.6 * s }, { x: x + 5 * s, y: y - 7.6 * s }, { x: x + 5.6 * s, y: y - 4.6 * s }],
          1.9 * s,
        );
      }
      flush();
      break;
    case 'anger': {
      const s = amount * (1 + 0.16 * Math.sin(t * 7));
      for (let i = 0; i < 4; i++) {
        const dx = (i & 1 ? 1 : -1) * s;
        const dy = (i & 2 ? 1 : -1) * s;
        path.stroke(
          [[7, 2.2], [3.4, 2.4], [2.4, 3.4], [2.2, 7]].map(([a, b]) => ({ x: 49 + dx * a, y: -20 + dy * b })),
          2.2,
        );
      }
      flush();
      break;
    }
    case 'steam':
      for (let i = 0; i < 4; i++) {
        const p = frac(t * 0.95 + (i >> 1) * 0.5);
        const side = i & 1 ? 1 : -1;
        const r = amount * (2 + 3.6 * p);
        path.circle(side * (46 + 13 * p), -12 - 9 * p, r);
        path.circle(side * (46 + 13 * p) + side * r, -10 - 9 * p, r * 0.7);
        flush(p < 0.45 ? 'solid' : p < 0.75 ? 'dither50' : 'dither25');
      }
      break;
    case 'drop': {
      const p = frac(t * 0.55);
      const slide = p < 0.35 ? 0 : (p - 0.35) * 1.54;
      const s = amount * Math.min(1, p * 6) * Math.min(1, (1 - p) * 8);
      if (s > 0.2) addTeardrop(path, 50, -14 + 16 * slide * slide, 3.9 * s, 9.5 * s);
      flush();
      break;
    }
    case 'gloom':
      [13, 18, 15, 20, 11].forEach((len, i) => {
        path.rrect(36 + i * 5, -33, 2, amount * (len + 2 * Math.sin(t * 1.8 + i * 1.3)), 0);
      });
      flush('dither75');
      break;
    case 'question': {
      const sway = Math.sin(t * 2.6);
      const x = 50 + 1.5 * sway;
      const y = -17 - 1.5 * Math.abs(sway);
      const s = amount;
      path.stroke(
        [[-4.2, -3.4], [-3, -6.4], [0, -7.6], [3.2, -6.2], [3.9, -3], [2, -0.4], [0.2, 1.2], [0, 3.6]].map(
          ([a, b]) => ({ x: x + a * s, y: y + b * s }),
        ),
        2.6 * s,
      );
      path.circle(x, y + 7.2 * s, 1.7 * s);
      flush();
      break;
    }
    case 'bang': {
      const s = amount * (t < 0.3 ? 1 + 2.6 * hump(t / 0.3) * (1 - t / 0.3) : 1);
      for (let i = 0; i < 2; i++) {
        const x = 48 + i * 7.5;
        const y = -17 - i;
        const lean = 1 + i * 0.8;
        path.add(x + (lean - 2) * s, y - 8 * s);
        path.add(x + (lean + 2) * s, y - 8 * s);
        path.add(x + s, y + 2.6 * s);
        path.add(x - s, y + 2.6 * s);
        path.closeContour();
        path.circle(x - 0.4 * s, y + 6.2 * s, 1.7 * s);
      }
      flush();
      break;
    }
    case 'dots': {
      const p = frac(t * 0.45) * 5;
      for (let i = 0; i < 3; i++) {
        const s = clamp(p - i, 0, 1) * clamp((5 - p) * 2, 0, 1);
        if (s > 0.2) path.circle(40 + i * 7, -22, 2.1 * s * amount);
      }
      flush();
      break;
    }
    case 'snooze': {
      const r = amount * (3.2 + 3.6 * (0.5 + 0.5 * Math.sin(t * 2)));
      path.circle(4 + r * 0.8, 17 + r * 0.2, r);
      path.circle(4 + r * 0.8, 17 + r * 0.2, Math.max(0, r - 1.4), true);
      flush();
      for (let i = 0; i < 2; i++) {
        const p = frac(t * 0.3 + i * 0.5);
        const z = amount * (2.4 + 2.8 * p) * Math.min(1, (1 - p) * 5);
        const x = 38 + 18 * p + 2 * Math.sin(t * 2 + i * 2);
        const y = -26 * p;
        const c = [{ x: x - z, y: y - z }, { x: x + z, y: y - z }, { x: x - z, y: y + z }, { x: x + z, y: y + z }];
        for (let k = 0; k < 3; k++) path.stroke([c[k], c[k + 1]], 1.5);
      }
      flush();
      break;
    }
  }
}

function addOutline(path: Path2D1Bit, pts: Vec2[], split: boolean) {
  let step = 3;
  if (split) {
    let perim = 0;
    for (let i = 0; i < pts.length; i++) {
      const a = pts[i];
      const b = pts[(i + 1) % pts.length];
      perim += Math.max(Math.abs(b.x - a.x), Math.abs(b.y - a.y));
    }
    if (perim > 48 * step) step = perim / 48;
  }
  for (let i = 0; i < pts.length; i++) {
    const a = pts[i];
    if (!split) {
      path.add(a.x, a.y);
      continue;
    }
    const b = pts[(i + 1) % pts.length];
    let pieces = Math.floor(Math.max(Math.abs(b.x - a.x), Math.abs(b.y - a.y)) / step) + 1;
    pieces += pieces & 1;
    for (let j = 0; j < pieces; j++) {
      const t = j / pieces;
      path.add(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t);
    }
  }
  path.closeContour();
}

function deformEye(path: Path2D1Bit, ex: number, ey: number, hw: number, hh: number, bend: number, fold: number) {
  for (let i = 0; i < path.pts.length; i++) {
    let x = path.pts[i].x - ex;
    const y = path.pts[i].y - ey;
    x += fold * (1 - Math.abs(clamp(y / hh, -1, 1)));
    const u = clamp(x / hw, -1, 1);
    const slope = (2 * bend * u) / hw;
    const invLen = 1 / Math.sqrt(1 + slope * slope);
    const k = Math.max(0, clamp((Math.abs(bend) - 4) * 0.25, -1, 1));
    path.pts[i] = {
      x: ex + x - y * slope * invLen * k,
      y: ey - bend * (1 - u * u) + y * (k * invLen + 1 - k),
    };
  }
}

function buildEye(path: Path2D1Bit, s: EyeTuple, cx: number, cy: number) {
  path.clear();
  const [ox, oy, rawH, w, st, sb, rawRt, rawRb, bend, fold] = s;
  const h = Math.max(1, rawH);
  if (w < 2) return;

  const l = cx + ox - w * 0.5;
  const r = l + w;
  const top = cy + oy - h * 0.5;
  const bot = top + h;
  const dt = h * st * 0.5;
  const db = h * sb * 0.5;

  let rt = Math.max(0, rawRt);
  let rb = Math.max(0, rawRb);
  const total = h + dt - db;
  if (rt > 0 && rb > 0 && total - 1 < rt + rb) {
    const k = total > 1 ? (total - 1) / (rt + rb) : 0;
    rt *= k;
    rb *= k;
  }
  const hw = w * 0.5;
  if (rt > hw) rt = hw;
  if (rb > hw) rb = hw;

  let tlY = top - dt + rt;
  let trY = top + dt + rt;
  let brY = bot + db - rb;
  let blY = bot - db - rb;
  if (tlY > blY) tlY = blY = (tlY + blY) * 0.5;
  if (trY > brY) trY = brY = (trY + brY) * 0.5;

  const cxs = [l + rt, r - rt, r - rb, l + rb];
  const cys = [tlY, trY, brY, blY];
  const rads = [rt, rt, rb, rb];
  const cornerY = [top - dt, top + dt, bot + db, bot - db];
  const startCos = [-1, 0, 1, 0];
  const startSin = [0, -1, 0, 1];
  const qc = [1, 0.9238795, 0.7071068, 0.3826834, 0];
  const qs = [0, 0.3826834, 0.7071068, 0.9238795, 1];

  const pts: Vec2[] = [];
  for (let c = 0; c < 4; c++) {
    if (rads[c] < 0.5) {
      pts.push({ x: c === 0 || c === 3 ? l : r, y: cornerY[c] });
      continue;
    }
    for (let k = 0; k <= 4; k++) {
      const ux = startCos[c] * qc[k] - startSin[c] * qs[k];
      const uy = startSin[c] * qc[k] + startCos[c] * qs[k];
      pts.push({ x: cxs[c] + ux * rads[c], y: cys[c] + uy * rads[c] });
    }
  }

  const deformed = Math.abs(bend) > 0.05 || Math.abs(fold) > 0.05;
  addOutline(path, pts, deformed);
  if (deformed) deformEye(path, cx + ox, cy + oy, hw, h * 0.5, bend, fold);
}

function buildEyeStar(path: Path2D1Bit, s: EyeTuple, cx: number, cy: number) {
  path.clear();
  const r = Math.min(s[3], s[2]) * 0.36;
  if (s[10] > 0.5 && r > 3) addStar(path, cx + s[0], cy + s[1], r);
}

function halfEllipse(path: Path2D1Bit, cx: number, y: number, rx: number, ry: number, dir: number, hole: boolean) {
  const forward = (dir > 0) !== hole;
  for (let k = 0; k <= 12; k++) {
    const i = forward ? k : 12 - k;
    path.add(cx + rx * HALF_CIRCLE[i].x, y + dir * ry * HALF_CIRCLE[i].y);
  }
  path.closeContour();
}

function addSpiral(path: Path2D1Bit, cx: number, cy: number, radius: number, angle: number, dir: number, width: number) {
  const samples = 28;
  const turns = 2.25 * Math.PI * 2;
  const r0 = width * 0.8;
  const line: Vec2[] = [];
  for (let i = 0; i < samples; i++) {
    const t = i / (samples - 1);
    const a = angle + dir * t * turns;
    const r = r0 + (radius - r0) * t;
    line.push({ x: cx + Math.cos(a) * r, y: cy + Math.sin(a) * r });
  }
  path.stroke(line, width);
}

function addTeardrop(path: Path2D1Bit, cx: number, cy: number, r: number, tip: number) {
  for (let k = 0; k <= 10; k++) {
    const a = (-30 + 24 * k) * DEG;
    path.add(cx + Math.cos(a) * r, cy + Math.sin(a) * r);
  }
  path.add(cx, cy - tip);
  path.closeContour();
}

function addStar(path: Path2D1Bit, cx: number, cy: number, r: number) {
  const pts: [number, number][] = [
    [0, -1], [0.3, -0.3], [1, 0], [0.3, 0.3], [0, 1], [-0.3, 0.3], [-1, 0], [-0.3, -0.3],
  ];
  for (const [px, py] of pts) path.add(cx + px * r, cy + py * r);
  path.closeContour();
}

interface MouthPose {
  width: number;
  open: number;
  curve: number;
  round: number;
  tilt: number;
  wave: number;
  phase: number;
  dx: number;
}

function buildMouthPose(path: Path2D1Bit, m: MouthPose, ax: number, ay: number) {
  path.clear();
  const n = 12;
  const kLine = 1.35;
  const hw = m.width * 0.5;
  if (hw < 1) return;
  const base = ay + 2 + m.open * 0.4;

  const profile = (u: number) => {
    const u2 = u * u;
    const flat = 1 - u2 * u2 * u2 * u2;
    const oval = Math.sqrt(u2 < 1 ? 1 - u2 : 0);
    return flat + (oval - flat) * m.round;
  };
  const centre = (u: number) =>
    base + m.curve * (0.5 - u * u) + m.tilt * u * 0.5 + m.wave * Math.sin(m.phase + u * 3.5);

  const xs: number[] = [];
  const top: number[] = [];
  const bot: number[] = [];
  for (let i = 0; i <= n; i++) {
    const u = -1 + (2 * i) / n;
    const half = Math.max(kLine, m.open * 0.5 * profile(u));
    const yc = centre(u);
    xs.push(ax + m.dx + u * hw);
    top.push(yc - half);
    bot.push(yc + half);
  }
  for (let i = 0; i <= n; i++) path.add(xs[i], top[i]);
  for (let i = n; i >= 0; i--) path.add(xs[i], bot[i]);
  path.closeContour();

}

function buildMouth(path: Path2D1Bit, shape: string, width: number, ax: number, ay: number) {
  path.clear();
  const u = width / 20;
  const t = 2.6 * (u < 0.55 ? 0.6 : 1);
  const curve = (x: number, y: number, w: number, rise: number) => {
    const line: Vec2[] = [];
    for (let i = 0; i <= 8; i++) {
      const n = -1 + i * 0.25;
      line.push({ x: x + n * w * 0.5, y: y + rise * (1 - n * n) });
    }
    path.stroke(line, t);
  };
  const moon = (rx: number, ry: number) => {
    halfEllipse(path, ax, ay, rx, ry, 1, false);
    if (rx > 4) path.ellipse(ax, ay + ry * 0.6, rx * 0.44, ry * 0.19, true);
  };
  const line: Vec2[] = [];
  switch (shape) {
    case 'smile':
      curve(ax, ay + 0.5, 13 * u, 4.6 * u);
      break;
    case 'frown':
      curve(ax, ay + 5.5 * u, 12 * u, -4.2 * u);
      break;
    case 'open':
      moon(6.6 * u, 9 * u);
      break;
    case 'ooo':
      path.ellipse(ax, ay + 4 * u, 3.4 * u, 4 * u);
      if (u > 0.7) path.ellipse(ax, ay + 4 * u, 1.3 * u, 1.8 * u, true);
      break;
    case 'flat':
      path.rrect(ax - 5.5 * u, ay + 2 * u, 11 * u, t, t * 0.5);
      break;
    case 'uwum': {
      const b = 4.1 * u;
      const y = (i: number) => ay + 0.5 + 4.8 * u * HALF_CIRCLE[i].y;
      for (let i = 12; i >= 0; i -= 2) line.push({ x: ax - b + b * HALF_CIRCLE[i].x, y: y(i) });
      for (let i = 10; i >= 0; i -= 2) line.push({ x: ax + b + b * HALF_CIRCLE[i].x, y: y(i) });
      path.stroke(line, t * 0.95);
      break;
    }
    case 'xdm':
      moon(11 * u, 12 * u);
      break;
    case 'smirk':
      for (let i = 0; i <= 6; i++) {
        const n = i / 6;
        line.push({ x: ax + (-6 + 13 * n) * u, y: ay + (3.6 + 1.6 * n - 5.4 * n * n * n) * u });
      }
      path.stroke(line, t);
      break;
    case 'zigzag':
      for (let i = 0; i <= 6; i++) line.push({ x: ax + (-9 + 3 * i) * u, y: ay + (i & 1 ? 1 : 5) * u });
      path.stroke(line, t * 0.9);
      break;
    case 'bigo':
      path.ellipse(ax, ay + 5.5 * u, 5 * u, 6.4 * u);
      if (u > 0.55) path.ellipse(ax, ay + 5.5 * u, 2.6 * u, 4 * u, true);
      break;
    case 'grin':
      moon(9.6 * u, 10.5 * u);
      break;
    case 'pout':
      curve(ax, ay + 4.8 * u, 8.5 * u, -3.8 * u);
      break;
    case 'wavy':
      for (let i = 0; i <= 12; i++) {
        const w = [0, 0.7, 1, 0.7, 0, -0.7, -1, -0.7][i & 7];
        line.push({ x: ax + (-9 + 1.5 * i) * u, y: ay + (3 - 2.1 * w) * u });
      }
      path.stroke(line, t * 0.9);
      break;
    case 'blep':
      halfEllipse(path, ax + 2.4 * u, ay + 4.2 * u, 3.6 * u, 5.6 * u, 1, false);
      curve(ax, ay + 0.5, 13 * u, 4.2 * u);
      break;
    case 'grit':
      path.rrect(ax - 9 * u, ay, 18 * u, 8 * u, 3 * u);
      if (u > 0.55) {
        for (let i = 0; i < 4; i++) path.rrect(ax + (-6.4 + 4 * i) * u, ay + 1.8 * u, 1.3, 4.6 * u, 0, true);
      }
      break;
    case 'tiny':
      path.rrect(ax - 2.4 * u, ay + 2.5 * u, 4.8 * u, t, t * 0.5);
      break;
  }
}

/** Where the mouth goes: between the eyes if it fits, below them if not. */
function mouthAnchor(l: EyeTuple, r: EyeTuple, mw: number): number {
  const sx = EW / 40;
  const sy = EH / 40;
  const inner = (e: EyeTuple) => (e[0] + e[3] * 0.5 + Math.max(0, e[9])) * sx;
  const gap = EW + ES - inner(l) - inner(r);
  const tall = Math.max(l[2] + l[1] * 2, r[2] + r[1] * 2) * sy;
  const between = 11 * sy;
  const below = Math.max(between, tall * 0.5 + 1);
  return below + (between - below) * clamp((gap - mw * 0.62) * 0.2, 0, 1);
}

interface EyeSprings {
  s: Spring[];
}

function makeEyeSprings(init: EyeTuple): EyeSprings {
  return {
    s: init.map((v) => {
      const sp = new Spring();
      sp.snap(v);
      return sp;
    }),
  };
}

function stepEyeSprings(es: EyeSprings, tgt: EyeTuple, omega: number, zeta: number, dt: number) {
  for (let i = 0; i < 11; i++) es.s[i].step(tgt[i], omega, zeta, dt);
}

function snapEyeSprings(es: EyeSprings, tgt: EyeTuple) {
  for (let i = 0; i < 11; i++) es.s[i].snap(tgt[i]);
}

function readEyeSprings(es: EyeSprings): EyeTuple {
  return [
    es.s[0].x, es.s[1].x, es.s[2].x, es.s[3].x, es.s[4].x, es.s[5].x,
    es.s[6].x, es.s[7].x, es.s[8].x, es.s[9].x, es.s[10].x,
  ];
}

interface Tear {
  wait: number;
  grow: number;
  y: number;
  v: number;
  falling: boolean;
}

interface FaceSnapshot {
  left: EyeTuple;
  right: EyeTuple;
  browL: number[];
  browR: number[];
  cheeks: number;
  hearts: number;
  gape: number;
  openL: number;
  openR: number;
  squish: number;
  mouth: string;
  dizzy: number;
  spin: number;
  posed: boolean;
  pose: MouthPose;
}

const VISEMES = [
  { open: 8, width: 1, round: 0.3, curve: 1 },
  { open: 4.5, width: 1.15, round: 0, curve: 2 },
  { open: 7.5, width: 0.6, round: 1, curve: 0 },
  { open: 3.5, width: 0.45, round: 1, curve: 0 },
  { open: 3, width: 1.1, round: 0, curve: 1.5 },
  { open: 0, width: 0.85, round: 0, curve: 0.5 },
];

export class PipoMirrorEngine {
  fb = new Framebuffer1Bit();
  private proj = new Projector();

  private time = 0;
  private depth = 0.6;
  private edgeMode = 1;
  private transPref = 0;
  private expr = 'neutral';
  private shownKey = 'neutral';
  private mouth = 'smile';
  private lastMouth = 'smile';

  private leftSprings = makeEyeSprings(lookEye(LOOKS.neutral.left));
  private rightSprings = makeEyeSprings(lookEye(LOOKS.neutral.right));
  private leftTarget: EyeTuple = lookEye(LOOKS.neutral.left);
  private rightTarget: EyeTuple = lookEye(LOOKS.neutral.right);
  private brows = [0, 1].map(() => [0, 1, 2, 3].map(() => new Spring()));
  private cheeks = new Eased();
  private fx = 'none';
  private fxT = 0;
  private fxAmount = new Eased();
  private act = 'Idle';
  private actT = 0;
  private actAmount = 0;
  private pose: ActPose = actPose('Idle', 0, EYE_STYLES[0]);
  private style = EYE_STYLES[0];
  private mouthW = new Spring();
  private glanceX = new Eased();
  private glanceY = new Eased();
  private glanceLeft = 1.5;
  private idleActLeft = 4;
  private flood = 0;
  private aim = { x: 0, y: 0 };

  private open = new Eased();
  private openL = new Eased();
  private openR = new Eased();
  private squish = new Eased();
  private gazeX = new Eased();
  private gazeY = new Eased();
  private breathPhase = 0;
  private blinkCooldown = 2.6;

  private yaw = new Spring();
  private pitch = new Spring();
  private roll = new Spring();
  private z = new Spring();
  private faceSX = new Spring();
  private faceSY = new Spring();
  private dirOpen = new Spring();
  private mouthPop = new Spring();

  private mpOpen = new Spring();
  private mpWidth = new Spring();
  private mpRound = new Spring();
  private mpCurve = new Spring();
  private mpTilt = new Spring();
  private mpDx = new Spring();
  private posed = false;
  private mouthWave = 0;
  private mouthPhase = 0;
  private mouthBeat = 0;
  private mouthAnim: 0 | 1 | 2 | 3 = 0;
  private mouthAnimLeft = 0;
  private viseme = 0;
  private visemeLeft = 0;
  private syllablesLeft = 3;

  private transActive = false;
  private transSwapped = false;
  private transStyle: TransStyle = 'morph';
  private transTo = 'neutral';
  private transDir = 1;
  private transAntic = 'none';
  private transAnticDur = 0;
  private transT = 0;
  private transSwapT = 0;
  private slideCounter = 0;
  private oldFace: FaceSnapshot | null = null;

  private love = new Eased();
  private heart = new Eased();
  private heartPulse = 0;
  private uwu = new Eased();
  private xd = new Eased();
  private knocked = new Eased();
  private cry = new Eased();
  private spiral = 0;
  private laughInt = 0;
  private laughRem = 0;
  private laughPhase = 0;
  private tears: Tear[] = [
    { wait: 0.1, grow: 0, y: 0, v: 0, falling: false },
    { wait: 0.45, grow: 0, y: 0, v: 0, falling: false },
  ];

  private eyeLocalX: [number, number] = [-23, 23];
  private eyeLocalBottom: [number, number] = [18, 18];
  constructor() {
    this.open.set(1);
    this.openL.set(1);
    this.openR.set(1);
    this.squish.set(1);
    this.faceSX.snap(1);
    this.faceSY.snap(1);
    this.dirOpen.snap(1);
    this.mouthPop.snap(1);
    this.mpWidth.snap(1);
    this.mouthW.snap(20);
  }

  wakeInstant() {
    this.open.set(1);
    this.openL.set(1);
    this.openR.set(1);
    this.dirOpen.snap(1);
  }

  wakeAnimate() {
    this.open.cur = 0;
    this.open.tgt = 1;
    this.openL.set(1);
    this.openR.set(1);
    this.dirOpen.snap(0.1);
    this.faceSY.v += 2.0;
    this.blinkCooldown = 0.5;
  }

  triggerBlink() {
    this.open.cur = 0;
    this.open.tgt = 1;
    this.faceSY.v -= 1.5;
    this.faceSX.v += 0.9;
  }

  triggerAction(cmd: string) {
    const c = cmd.toLowerCase();
    if (c === 'blink') {
      this.triggerBlink();
    } else if (c === 'wink') {
      this.openL.cur = 0;
      this.openL.tgt = 1;
    } else if (c === 'winkr') {
      this.openR.cur = 0;
      this.openR.tgt = 1;
    } else if (c === 'laugh') {
      this.laughInt = 1;
      this.laughRem = 1.6;
      this.laughPhase = 0;
    } else if (c === 'cry') {
      this.cry.tgt = 1;
    } else if (c === 'talk') {
      this.mouthAnim = 1;
      this.mouthAnimLeft = 1.4;
    } else if (c === 'chew') {
      this.mouthAnim = 2;
      this.mouthAnimLeft = 1.5;
    } else if (c === 'wobble') {
      this.mouthAnim = 3;
      this.mouthAnimLeft = 1.5;
    }
  }

  private resolveTargetKey(): string {
    if (this.knocked.tgt > 0.5) return 'knocked';
    if (this.xd.tgt > 0.5) return 'xd';
    if (this.uwu.tgt > 0.5) return 'uwu';
    if (this.cry.tgt > 0.5) return 'cry';
    if (this.laughInt > 0.1) return 'joy';
    return LOOKS[this.expr] ? this.expr : 'neutral';
  }

  private applyTargets() {
    this.shownKey = this.resolveTargetKey();
    const p = lookOf(this.shownKey);
    this.leftTarget = styleEye(lookEye(p.left), this.style);
    this.rightTarget = styleEye(lookEye(p.right), this.style);
  }

  private setExpression(next: string) {
    const key = LOOKS[next] ? next : 'neutral';
    this.love.tgt = key === 'love' ? 1 : 0;
    this.heart.tgt = key === 'love' ? 1 : 0;
    this.uwu.tgt = key === 'uwu' ? 1 : 0;
    this.xd.tgt = key === 'xd' ? 1 : 0;
    this.knocked.tgt = key === 'knocked' ? 1 : 0;
    this.cry.tgt = key === 'cry' ? 1 : 0;
    if (key === this.expr) return;
    if (this.transActive && !this.transSwapped) {
      this.transTo = key;
      return;
    }
    this.transActive = true;
    this.transSwapped = false;
    this.transTo = key;
    this.transT = 0;
    this.transSwapT = 0;
    const styleMap: TransStyle[] = ['morph', 'morph', 'slide', 'turn', 'wipe'];
    this.transStyle =
      this.transPref >= 1 && this.transPref <= 4
        ? styleMap[this.transPref]
        : autoStyle(this.expr, key);
    if (!this.transPref && this.style.shutter && this.transStyle === 'morph') this.transStyle = 'wipe';
    if (this.transStyle === 'slide') {
      this.transDir = this.slideCounter++ & 1 ? 1 : -1;
    } else if (this.gazeX.cur > 0.1) {
      this.transDir = 1;
    } else if (this.gazeX.cur < -0.1) {
      this.transDir = -1;
    } else {
      this.transDir = Math.random() < 0.5 ? -1 : 1;
    }
    const ownMotion = this.transStyle === 'turn' || this.transStyle === 'slide';
    this.transAntic = ownMotion ? 'none' : lookOf(key).antic;
    this.transAnticDur = this.transAntic !== 'none' || this.transStyle === 'turn' ? 0.11 : 0;
  }

  private swapNow(snapShapes: boolean) {
    this.expr = this.transTo;
    this.applyTargets();
    if (snapShapes) {
      snapEyeSprings(this.leftSprings, this.leftTarget);
      snapEyeSprings(this.rightSprings, this.rightTarget);
    }
    this.transSwapped = true;
    this.transSwapT = this.transT;
  }

  private snapshotFace(): FaceSnapshot {
    const lid = Math.max(0, this.dirOpen.x) * (1 + (this.pose.open - 1) * this.actAmount);
    return {
      left: readEyeSprings(this.leftSprings),
      right: readEyeSprings(this.rightSprings),
      browL: this.brows[0].map((s) => s.x),
      browR: this.brows[1].map((s) => s.x),
      cheeks: this.cheeks.cur,
      hearts: this.love.cur > 0.05 ? this.heart.cur : 0,
      gape: this.pose.mouth * this.actAmount,
      openL: this.open.cur * this.openL.cur * lid,
      openR: this.open.cur * this.openR.cur * lid,
      squish: this.squish.cur,
      mouth: this.mouth,
      dizzy: this.knocked.cur,
      spin: this.spiral,
      posed: this.posed,
      pose: {
        width: this.mouthW.x * 0.68 * this.mpWidth.x,
        open: Math.max(0, this.mpOpen.x),
        curve: this.mpCurve.x,
        round: clamp(this.mpRound.x, 0, 1),
        tilt: this.mpTilt.x,
        wave: this.mouthWave,
        phase: this.mouthPhase,
        dx: this.mpDx.x,
      },
    };
  }

  step(rawDt: number, cfg: MirrorConfig) {
    const dt = clamp(rawDt, 0.005, 0.05);
    this.time += dt;
    this.depth = clamp((cfg.depth ?? 60) / 100, 0, 1);
    this.edgeMode = clamp(cfg.edgeMode ?? 1, 0, 2);
    this.transPref = clamp(cfg.transitionStyle ?? 0, 0, 4);
    this.fb.clear();

    if (styleOf(cfg.style) !== this.style) {
      this.style = styleOf(cfg.style);
      this.faceSY.v += 2.6;
      this.faceSX.v -= 1.6;
      this.mouthPop.snap(0.3);
      this.open.cur = 0;
    }
    const st = this.style;

    if (!cfg.power) {
      // Powered-off silhouette matching Pipo's resting screen
      const w = 27 * this.style.w;
      for (const cx of EYE_CX) this.fb.fillRect(OLED_W * 0.5 + cx - w * 0.5, OLED_H * 0.5 - 1, w, 3, 1);
      return;
    }

    const desiredExpr = cfg.expression.toLowerCase();
    if (desiredExpr !== this.expr && (!this.transActive || this.transTo !== desiredExpr)) {
      this.setExpression(desiredExpr);
    }

    if (cfg.mouth !== this.lastMouth) {
      this.lastMouth = cfg.mouth;
      this.mouth = cfg.mouth;
      this.mouthPop.snap(0.25);
    }

    // Update timed effects
    if (this.laughRem > 0) {
      this.laughRem -= dt;
      this.laughPhase += dt;
    } else if (this.laughInt > 0) {
      this.laughInt = Math.max(0, this.laughInt - dt * 3);
    }
    if (this.mouthAnimLeft > 0) {
      this.mouthAnimLeft -= dt;
      if (this.mouthAnimLeft <= 0) this.mouthAnim = 0;
    }

    this.applyTargets();

    // Director outputs
    let dYaw = 0;
    let dYawOmega = 14;
    let dYawZeta = 0.72;
    let dOpen = 1;
    let dOpenOmega = 36;
    let dOpenZeta = 0.85;
    let dSX = 1;
    let dSY = 1;
    let dScaleOmega = 24;
    let dScaleZeta = 0.7;
    let slideNew = 0;
    let slideOld = 0;
    let drawOld = false;

    if (this.transActive) {
      this.transT += dt;
      const t = this.transT;
      if (t < this.transAnticDur) {
        if (this.transAntic === 'squash' || this.transAntic === 'stretch') {
          const sq = this.transAntic === 'squash';
          dSX = sq ? 1.14 : 0.9;
          dSY = sq ? 0.8 : 1.14;
          dScaleOmega = 32;
          dScaleZeta = 0.7;
        } else if (this.transAntic === 'lookaway') {
          dYaw = -this.transDir * 18;
          dYawOmega = 30;
          dYawZeta = 0.8;
          slideNew = -this.transDir * 3;
        } else if (this.transAntic === 'squint') {
          dOpen = 0.1;
          dOpenOmega = 46;
          dOpenZeta = 1;
        }
        if (this.transStyle === 'turn') {
          dYaw = -this.transDir * 14;
          dYawOmega = 30;
          dYawZeta = 0.8;
        }
      } else {
        const u = t - this.transAnticDur;
        const sinceSwap = this.transSwapped ? t - this.transSwapT : 0;
        if (this.transStyle === 'wipe') {
          if (!this.transSwapped) {
            dOpen = 0;
            dOpenOmega = 55;
            dOpenZeta = 1;
            if (u >= 0.09 || this.dirOpen.x < 0.06) {
              this.swapNow(true);
              this.faceSY.v += 2.5;
              this.faceSX.v -= 1.2;
            }
          } else {
            dOpenOmega = 24;
            dOpenZeta = 0.55;
            if (sinceSwap > 0.45) this.transActive = false;
          }
        } else if (this.transStyle === 'turn') {
          if (!this.transSwapped) {
            dYaw = this.transDir * 88;
            dYawOmega = 26;
            dYawZeta = 0.9;
            dSY = 1.06;
            dScaleOmega = 30;
            dScaleZeta = 0.8;
            if (Math.abs(this.yaw.x) > 72 || u > 0.24) {
              this.swapNow(true);
              this.yaw.x = -this.yaw.x;
              this.yaw.v *= 0.35;
              dYaw = 0;
              dYawOmega = 12;
              dYawZeta = 0.8;
              dSY = 1;
            }
          } else {
            dYawOmega = 12;
            dYawZeta = 0.8;
            if (sinceSwap > 0.75) this.transActive = false;
          }
        } else if (this.transStyle === 'slide') {
          if (!this.transSwapped) {
            this.oldFace = this.snapshotFace();
            this.swapNow(true);
          }
          const p = clamp(sinceSwap / 0.34, 0, 1);
          slideNew = this.transDir * OLED_W * (1 - easeOutBack(p));
          slideOld = slideNew - this.transDir * OLED_W;
          drawOld = p < 1 && this.oldFace !== null;
          const s = Math.sin(Math.PI * p);
          dSX = 1 + 0.18 * s;
          dSY = 1 - 0.12 * s;
          dScaleOmega = 40;
          dScaleZeta = 0.9;
          if (p >= 1) this.transActive = false;
        } else {
          if (!this.transSwapped) {
            this.swapNow(false);
            this.faceSY.v += 1.6;
            this.faceSX.v -= 1.0;
          }
          if (sinceSwap > 0.45) this.transActive = false;
        }
      }
    }

    // Eased parameters
    this.gazeX.tgt = clamp(cfg.lookX, -1, 1);
    this.gazeY.tgt = clamp(cfg.lookY, -1, 1);
    this.gazeX.step(st.gazeSpeed, dt);
    this.gazeY.step(st.gazeSpeed, dt);

    if (cfg.breathingEnabled) {
      this.breathPhase += dt * cfg.breathingSpeed * Math.PI * 2;
      this.squish.tgt = 1 + Math.sin(this.breathPhase) * cfg.breathingIntensity;
    } else {
      this.squish.tgt = 1;
    }

    if (!this.transActive && this.knocked.cur < 0.5) {
      this.blinkCooldown -= dt;
      if (this.blinkCooldown <= 0) {
        const roll = Math.random();
        if (roll < 0.9) {
          this.open.cur = 0;
        } else {
          this.openL.cur = 0;
          this.openR.cur = 0.3;
        }
        this.open.tgt = 1;
        this.openL.tgt = 1;
        this.openR.tgt = 1;
        this.blinkCooldown = Math.max(1, st.blinkEvery + (Math.random() * 2 - 0.5) * 3);
        if (st.jelly) {
          this.faceSY.v -= 2.4;
          this.faceSX.v += 1.8;
        }
      }
    }

    this.open.step(st.blinkSpeed, dt);
    this.openL.step(st.blinkSpeed, dt);
    this.openR.step(st.blinkSpeed, dt);
    this.mouthW.step(20 * st.mouth, 14, 0.6, dt);
    this.squish.step(10, dt);

    this.love.step(8, dt);
    this.heart.step(9, dt);
    this.heartPulse += dt * 6;
    this.uwu.step(8, dt);
    this.xd.step(10, dt);
    this.knocked.step(8, dt);
    this.cry.step(7, dt);
    this.spiral += dt * 5.2;

    this.flood = clamp(this.flood + dt * (this.cry.tgt > 0.5 ? 0.14 : -1.6), 0, 1);
    if (this.cry.cur > 0.05) {
      for (const tear of this.tears) {
        if (tear.wait > 0) {
          tear.wait -= dt;
        } else if (!tear.falling) {
          tear.grow += dt / 0.6;
          if (tear.grow >= 1) {
            tear.falling = true;
            tear.y = 0;
            tear.v = 10;
          }
        } else {
          tear.v += 160 * dt;
          tear.y += tear.v * dt;
          if (tear.y > OLED_H * 0.5 + 8) {
            tear.wait = 0.12 + Math.random() * 0.35;
            tear.grow = 0;
            tear.y = 0;
            tear.v = 0;
            tear.falling = false;
          }
        }
      }
    }

    this.updateMouthPose(dt);

    // Step shape & pose springs
    stepEyeSprings(this.leftSprings, this.leftTarget, st.omega, st.zeta, dt);
    stepEyeSprings(this.rightSprings, this.rightTarget, st.omega, st.zeta, dt);
    const look = lookOf(this.shownKey);
    const browL = styleBrow(look.browL, st);
    const browR = styleBrow(look.browR, st);
    for (let k = 0; k < 4; k++) {
      this.brows[0][k].step(browL[k], st.omega * 0.77, st.zeta, dt);
      this.brows[1][k].step(browR[k], st.omega * 0.77, st.zeta, dt);
    }
    this.cheeks.tgt = Math.max(st.blush, look.cheeks / 10);
    this.cheeks.step(6, dt);
    this.updateAct(dt);
    const a = this.actAmount;
    this.aim = { x: this.gazeX.cur + this.glanceX.cur, y: this.gazeY.cur + this.glanceY.cur };
    this.faceSX.step(dSX, dScaleOmega, dScaleZeta, dt);
    this.faceSY.step(dSY, dScaleOmega, dScaleZeta, dt);
    this.dirOpen.step(dOpen, dOpenOmega, dOpenZeta, dt);
    this.mouthPop.step(1, 28, 0.62, dt);

    const d = this.depth;
    const driftYaw = (Math.sin(this.time * 0.37) * 3 + Math.sin(this.time * 0.13 + 1) * 2) * d;
    const driftPitch = Math.sin(this.time * 0.29 + 2) * 2 * d;
    const driftRoll = Math.sin(this.time * 0.21 + 0.5) * 1.5 * d;

    const yawT = this.aim.x * 44 * d + driftYaw + dYaw + this.pose.yaw * a * d;
    let pitchT = -this.aim.y * 22 * d + driftPitch;
    let rollT = driftRoll + this.pose.roll * a * d * 1.6;
    if (this.knocked.cur > 0.05) rollT += Math.sin(this.spiral * 0.5) * 9 * this.knocked.cur * d;
    if (this.laughInt > 0.05) pitchT += Math.sin(this.laughPhase * 20) * 5 * this.laughInt * d;
    if (this.posed) pitchT += this.mpOpen.x * 0.5 * d;

    const zT = look.lean * d;

    this.yaw.step(yawT, dYawOmega, dYawZeta, dt);
    this.pitch.step(pitchT, 16, 0.7, dt);
    this.roll.step(rollT, 14, 0.6, dt);
    this.z.step(zT, 9, 0.6, dt);

    const maxGazeX = (OLED_W - EW * 2 - ES) * 0.5;
    const maxGazeY = (OLED_H - EH) * 0.5;
    const translate = 1 - 0.35 * d;
    const basePose: HeadPose = {
      yaw: this.yaw.x,
      pitch: this.pitch.x,
      roll: this.roll.x,
      z: this.z.x,
      tx: this.aim.x * maxGazeX * translate + this.pose.x * a,
      ty: this.aim.y * maxGazeY * translate + this.pose.y * a + (this.laughInt > 0.1 ? Math.sin(this.laughPhase * 20) * 2 * this.laughInt : 0),
      sx: this.faceSX.x * (1 + this.pose.sx * a),
      sy: this.faceSY.x * (1 + this.pose.sy * a),
    };

    if (drawOld && this.oldFace) {
      this.renderFace(this.oldFace, basePose, slideOld, cfg, false);
    }
    this.renderFace(this.snapshotFace(), basePose, slideNew, cfg, true);

    if (this.cry.cur >= 0.3) this.drawTears(basePose);
    // The symbols follow the head loosely, so they stay on the screen.
    this.proj.setup(
      {
        yaw: basePose.yaw * 0.35, pitch: basePose.pitch, roll: basePose.roll * 0.35, z: 0,
        tx: basePose.tx * 0.35, ty: Math.min(4, basePose.ty * 0.35), sx: 1, sy: 1,
      },
      OLED_W * 0.5,
      OLED_H * 0.5,
    );
    const wide = this.fx === 'snooze' ? clamp(1 - this.pose.mouth * a * 0.3, 0, 1) : 1;
    drawFx(this.fx, this.fxT, this.fxAmount.cur * wide, (p, mode) => {
      this.proj.projectPath(p, 0);
      this.fb.fill(p, mode);
    });
    this.drawFlood();
  }

  /** Plays the look's act, swaps its symbol, and glances about when idle. */
  private updateAct(dt: number) {
    const look = lookOf(this.shownKey);
    const st = this.style;
    let act = styledAct(look.act, st);
    const idling =
      look.act === 'Idle' && this.gazeX.tgt === 0 && this.gazeY.tgt === 0 && !this.transActive && this.mouthAnim === 0;
    if (look.act === 'Idle') {
      // One loop of a small act, then a random while of just looking about.
      act = 'Idle';
      const loop = ACTS[this.act];
      if (!idling) {
        this.idleActLeft = Math.max(this.idleActLeft, 2);
      } else if (this.act !== 'Idle' && this.idleActLeft < 0) {
        if (this.actT < loop[loop.length - 1][0] / 20) act = this.act;
        else this.idleActLeft = 5 + Math.random() * 9;
      } else if ((this.idleActLeft -= dt) < 0) {
        const extras = ['Puzzle', 'Swoon', 'Peer', 'Wiggle'];
        act = Math.random() < 0.6 ? st.idle : extras[Math.floor(Math.random() * extras.length)];
      }
    }
    if (act !== this.act) {
      this.act = act;
      this.actT = 0;
      this.actAmount = 0;
    }
    if (!this.transActive || this.transSwapped) {
      this.actT += dt * st.pace;
      this.actAmount = Math.min(1, this.actAmount + dt * 5);
    }
    this.pose = actPose(this.act, this.actT, st);

    if (this.fx !== look.fx) {
      this.fxAmount.tgt = 0;
      if (this.fxAmount.cur < 0.08 || this.fx === 'none') {
        this.fx = look.fx;
        this.fxT = 0;
        this.fxAmount.cur = 0;
      }
    }
    if (this.fx === look.fx) this.fxAmount.tgt = look.fx === 'none' ? 0 : 1;
    this.fxT += dt;
    this.fxAmount.step(this.fxAmount.tgt > 0 ? 7 : 18, dt);

    this.glanceLeft -= dt;
    if (!idling || this.act !== 'Idle') {
      this.glanceX.tgt = this.glanceY.tgt = 0;
      this.glanceLeft = Math.max(this.glanceLeft, 0.4);
    } else if (this.glanceLeft <= 0) {
      const between = (lo: number, hi: number) => lo + (hi - lo) * Math.random();
      const away = this.glanceX.tgt !== 0 || this.glanceY.tgt !== 0;
      if (away && Math.random() < 0.55) {
        this.glanceX.tgt = this.glanceY.tgt = 0;
        this.glanceLeft = between(0.8, 3.6);
      } else {
        const x = between(-0.62, 0.62);
        if (Math.abs(x - this.glanceX.tgt) > 0.55 && Math.random() < 0.45) this.open.cur = 0;
        this.glanceX.tgt = x;
        this.glanceY.tgt = between(-0.42, 0.3);
        this.glanceLeft = Math.random() < 0.35 ? between(0.16, 0.4) : between(0.6, 2.4);
      }
    }
    this.glanceX.step(14, dt);
    this.glanceY.step(14, dt);
  }

  private updateMouthPose(dt: number) {
    const laughing = this.laughInt > 0.1;
    const active = this.mouthAnim !== 0 || laughing;

    let restCurve = 0;
    if (['smile', 'grin', 'uwum'].includes(this.mouth)) restCurve = 4.5;
    if (this.mouth === 'frown') restCurve = -4;

    if (active && !this.posed) {
      this.posed = true;
      this.mpOpen.snap(0);
      this.mpWidth.snap(1);
      this.mpRound.snap(0);
      this.mpCurve.snap(restCurve);
      this.mpTilt.snap(0);
      this.mpDx.snap(0);
      this.mouthWave = 0;
      this.visemeLeft = 0;
    }
    if (!this.posed) return;

    let open = 0;
    let width = 1;
    let round = 0;
    let curve = restCurve;
    let tilt = 0;
    let dx = 0;
    let wave = 0;
    let omega = 30;
    let zeta = 0.6;
    this.mouthBeat += dt;

    if (laughing) {
      const beat = (Math.sin(this.laughPhase * 12) + 1) * 0.5;
      open = (3 + 6 * beat) * this.laughInt;
      width = 1.1;
      round = 0.2;
      curve = 4;
      omega = 40;
    } else if (this.mouthAnim === 1) {
      this.visemeLeft -= dt;
      if (this.visemeLeft <= 0) {
        if (this.syllablesLeft <= 0 && this.viseme !== VISEMES.length - 1) {
          this.viseme = VISEMES.length - 1;
          this.visemeLeft = 0.16 + Math.random() * 0.14;
          this.syllablesLeft = 2 + Math.floor(Math.random() * 4);
        } else {
          this.viseme = Math.floor(Math.random() * (VISEMES.length - 1));
          this.visemeLeft = 0.09 + Math.random() * 0.08;
          this.syllablesLeft--;
        }
      }
      const v = VISEMES[this.viseme];
      open = v.open;
      width = v.width;
      round = v.round;
      curve = v.curve;
      omega = 38;
      zeta = 0.55;
    } else if (this.mouthAnim === 2) {
      const ph = this.mouthBeat * 13;
      open = Math.max(0, Math.sin(ph)) * 2.5;
      width = 0.75;
      curve = 1;
      dx = Math.sin(ph * 0.5) * 2.5;
      tilt = Math.cos(ph * 0.5) * 2.5;
      omega = 45;
      zeta = 0.7;
    } else if (this.mouthAnim === 3) {
      wave = 1.6;
      curve = -1;
      width = 1.05;
      this.mouthPhase += dt * 16;
    }

    this.mouthWave += (wave - this.mouthWave) * Math.min(1, dt * 10);
    this.mpOpen.step(open, omega, zeta, dt);
    this.mpWidth.step(width, omega * 0.8, 0.7, dt);
    this.mpRound.step(round, omega * 0.8, 0.8, dt);
    this.mpCurve.step(curve, omega * 0.7, 0.7, dt);
    this.mpTilt.step(tilt, omega, 0.7, dt);
    this.mpDx.step(dx, omega, 0.7, dt);

    if (!active && this.mpOpen.x < 0.3 && this.mouthWave < 0.1 && Math.abs(this.mpWidth.x - 1) < 0.05) {
      this.posed = false;
    }
  }

  private renderFace(face: FaceSnapshot, basePose: HeadPose, offsetX: number, cfg: MirrorConfig, primary: boolean) {
    const pose: HeadPose = { ...basePose, tx: basePose.tx + offsetX };
    this.proj.setup(pose, OLED_W * 0.5, OLED_H * 0.5);

    const sx = EW / 40;
    const sy = (EH / 40) * face.squish;
    const eyeCenterY = 0;
    const eyeCX = EYE_CX;

    const rim = this.edgeMode !== 0 && (Math.abs(pose.yaw) > 3 || Math.abs(pose.pitch) > 3);
    const rimFill: FillMode = this.edgeMode === 2 ? 'solid' : 'dither50';
    const rimZ = 3 + 9 * this.depth;
    const spiralR = Math.min(EW, EH) * 0.46;

    if (primary) this.drawDizzyStars(face, eyeCenterY, spiralR, false);

    const path = new Path2D1Bit();
    for (let i = 0; i < 2; i++) {
      const s = i ? face.right : face.left;
      const op = i ? face.openR : face.openL;
      const mirror = i ? -1 : 1;
      const scaled = scaleEye(s, sx, sy, op, mirror, this.style.shutter);

      buildEye(path, scaled, eyeCX[i], eyeCenterY);
      if (primary) {
        const b = path.bounds();
        this.eyeLocalX[i] = eyeCX[i];
        this.eyeLocalBottom[i] = b.y1;
      }

      if (rim) {
        const back = path.clone();
        this.proj.projectPath(back, -rimZ);
        this.fb.fill(back, rimFill);
        const mid = path.clone();
        this.proj.projectPath(mid, -rimZ * 0.5);
        this.fb.fill(mid, rimFill);
      }

      const front = path.clone();
      this.proj.projectPath(front, 0);
      this.fb.fill(front, 'solid');

      if (face.hearts > 0.05) {
        const beat = 1 + Math.sin(this.heartPulse) * 0.06;
        const heart = new Path2D1Bit();
        addHeart(heart, eyeCX[i] + scaled[0], eyeCenterY, face.hearts * beat * 0.98 * Math.min(sx, sy));
        if (rim) {
          const back = heart.clone();
          this.proj.projectPath(back, -rimZ * 0.6);
          this.fb.fill(back, rimFill);
        }
        this.proj.projectPath(heart, 0);
        this.fb.fill(heart, 'solid');
      }

      if (face.dizzy > 0.05) {
        const sp = new Path2D1Bit();
        addSpiral(sp, eyeCX[i], eyeCenterY, spiralR * face.dizzy, i ? Math.PI - face.spin : face.spin, i ? -1 : 1, 2.4);
        if (rim) {
          const spBack = sp.clone();
          this.proj.projectPath(spBack, -rimZ * 0.6);
          this.fb.fill(spBack, rimFill);
        }
        this.proj.projectPath(sp, 0);
        this.fb.fill(sp, 'solid');
      }

      const put = (p: Path2D1Bit, mode: FillMode) => {
        this.proj.projectPath(p, 0);
        this.fb.fill(p, mode);
      };
      const extra = new Path2D1Bit();
      buildEyeStar(extra, scaled, eyeCX[i], eyeCenterY);
      put(extra, 'clear');
      buildBrow(extra, i ? face.browR : face.browL, eyeCX[i], eyeCenterY, sx, sy, mirror);
      put(extra, 'solid');
      if (face.cheeks > 0.1) {
        extra.clear();
        extra.ellipse(
          eyeCX[i] - 19 * sx * mirror, eyeCenterY + 15 * sy,
          6.5 * sx * face.cheeks, 3.2 * sy * Math.min(1, face.cheeks * 1.3),
        );
        put(extra, 'dither50');
      }
    }

    if (primary) this.drawDizzyStars(face, eyeCenterY, spiralR, true);

    if (cfg.mouth !== 'none') {
      const ay = eyeCenterY + mouthAnchor(face.left, face.right, this.mouthW.x);
      const mPath = new Path2D1Bit();
      if (face.gape > 1.5 && !face.posed) {
        const r = face.gape * 0.5;
        mPath.ellipse(0, ay + r, r * 0.95, r);
        if (r > 4) mPath.ellipse(0, ay + r * 1.35, r * 0.45, r * 0.3, true);
      } else if (face.posed) {
        buildMouthPose(mPath, face.pose, 0, ay);
      } else {
        buildMouth(mPath, face.mouth, this.mouthW.x, 0, ay);
      }
      if (this.mouthPop.x < 0.999 || this.mouthPop.x > 1.001) {
        const pop = Math.max(0.05, this.mouthPop.x);
        const widen = 1 + (1 - pop) * 0.4;
        const mid = ay + 3;
        for (const p of mPath.pts) {
          p.x *= widen;
          p.y = mid + (p.y - mid) * pop;
        }
      }
      this.proj.projectPath(mPath, 0);
      this.fb.fill(mPath, 'solid');
    }
  }

  private drawDizzyStars(face: FaceSnapshot, eyeCY: number, spiralR: number, front: boolean) {
    if (face.dizzy < 0.05) return;
    const orbitX = (EW + ES) * 0.8;
    const orbitY = eyeCY - spiralR - 6;
    for (let k = 0; k < 3; k++) {
      const a = face.spin * 0.35 + k * 2.0943951;
      const depth = Math.sin(a);
      if (depth >= 0 !== front) continue;
      const p = new Path2D1Bit();
      addStar(p, Math.cos(a) * orbitX, orbitY + depth * 2.5, 4.6 * (1 + 0.3 * depth) * face.dizzy);
      this.proj.projectPath(p, depth * 10);
      this.fb.fill(p, front ? 'solid' : 'dither75');
    }
  }

  private drawFlood() {
    if (this.flood < 0.03) return;
    const top = OLED_H - 15 * this.flood;
    for (let layer = 0; layer < 2; layer++) {
      const p = new Path2D1Bit();
      for (let i = 0; i <= 16; i++) {
        p.add(i * 8, top + layer * 3 + 1.7 * Math.sin(i * 0.9 + this.time * (layer ? 3.1 : -2.4)));
      }
      p.add(OLED_W, OLED_H);
      p.add(0, OLED_H);
      p.closeContour();
      this.fb.fill(p, layer ? 'dither50' : 'dither25');
    }
  }

  private drawTears(pose: HeadPose) {
    this.proj.setup(pose, OLED_W * 0.5, OLED_H * 0.5);
    for (let i = 0; i < 2; i++) {
      const t = this.tears[i];
      if (t.wait > 0) continue;
      const side = i ? 1 : -1;
      const x = this.eyeLocalX[i] + side * 10;
      const lid = this.eyeLocalBottom[i] - 1;
      const p = new Path2D1Bit();
      if (!t.falling) {
        const r = 1 + 1.8 * t.grow;
        addTeardrop(p, x, lid + r, r, r * (1 + 0.6 * t.grow));
      } else {
        addTeardrop(p, x, lid + 3 + t.y, 2.8, 2.8 * (1.4 + t.v / 180));
      }
      this.proj.projectPath(p, 0);
      this.fb.fill(p, 'solid');
    }
  }
}

function pathToSvg(path: Path2D1Bit, dx: number, dy: number): string {
  let d = '';
  let start = 0;
  for (const end of path.ends) {
    for (let i = start; i < end; i++) {
      const p = path.pts[i];
      d += `${i === start ? 'M' : 'L'}${(p.x + dx).toFixed(2)} ${(p.y + dy).toFixed(2)}`;
    }
    d += 'Z';
    start = end;
  }
  return d;
}

/**
 * The resting face for an expression as SVG paths (nonzero fill) in the
 * 128×64 OLED frame, built with the same eye and mouth geometry the mirror
 * rasterises. Used by the mascot and the logo so they look like the device.
 */
export function faceSvgPath(
  expression: string,
  mouth = mouthForExpression(expression),
  style = 0,
): { eyes: string; mouth: string; cheeks: string } {
  const look = lookOf(expression);
  const st = styleOf(style);
  const left = styleEye(lookEye(look.left), st);
  const right = styleEye(lookEye(look.right), st);
  const sx = EW / 40;
  const sy = EH / 40;
  const eyeCX = EYE_CX;
  const at = (p: Path2D1Bit) => pathToSvg(p, OLED_W * 0.5, OLED_H * 0.5);

  let eyes = '';
  let mouthD = '';
  let cheeks = '';
  const path = new Path2D1Bit();
  for (let i = 0; i < 2; i++) {
    const mirror = i ? -1 : 1;
    const eye = scaleEye(i ? right : left, sx, sy, 1, mirror, st.shutter);
    if (expression === 'love') {
      path.clear();
      addHeart(path, eyeCX[i] + eye[0], 0, 0.98 * Math.min(sx, sy));
      eyes += at(path);
    } else {
      buildEye(path, eye, eyeCX[i], 0);
      eyes += at(path);
      // Wound the other way, so the nonzero fill leaves holes.
      buildEyeStar(path, eye, eyeCX[i], 0);
      path.reverse();
      eyes += at(path);
    }
    buildBrow(path, styleBrow(i ? look.browR : look.browL, st), eyeCX[i], 0, sx, sy, mirror);
    eyes += at(path);
    if (look.cheeks || st.blush) {
      path.clear();
      path.ellipse(eyeCX[i] - 19 * sx * mirror, 15 * sy, 6.5 * sx, 3.2 * sy);
      cheeks += at(path);
    }
  }

  if (mouth !== 'none') {
    buildMouth(path, mouth, 20 * st.mouth, 0, mouthAnchor(left, right, 20 * st.mouth));
    mouthD = at(path);
  }
  return { eyes, mouth: mouthD, cheeks };
}
