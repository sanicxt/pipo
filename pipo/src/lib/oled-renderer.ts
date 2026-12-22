export const OLED_W = 128;
export const OLED_H = 64;

export interface MirrorConfig {
  ew: number;
  eh: number;
  es: number;
  er: number;
  mw: number;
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

// Replicates Pipo's feat/face-3d-engine renderer directly onto a 128×64 1-bit framebuffer:
// - HeadPose 3D yaw/pitch/roll projection + Bayer-dithered eye side walls
// - Sub-stepped damped harmonic springs with squash/stretch anticipation & transitions
// - Curved (bend), chevron (fold), and glossy shine-glint eye outlines
// - Heart pulse + blush, falling teardrops, dizzy spirals + depth-sorted sparkle stars
// - Continuous spring-morphed mouth poses (talk, chew, wobble, laugh, cry)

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

const HEART_PTS: Vec2[] = [
  { x: 0, y: -5 }, { x: 0.12, y: -5.76 }, { x: 0.9, y: -7.71 }, { x: 2.74, y: -9.99 },
  { x: 5.66, y: -11.61 }, { x: 9.2, y: -11.8 }, { x: 12.62, y: -10.36 }, { x: 15.1, y: -7.56 },
  { x: 16, y: -4 }, { x: 15.1, y: -0.26 }, { x: 12.62, y: 3.29 }, { x: 9.2, y: 6.56 },
  { x: 5.66, y: 9.61 }, { x: 2.74, y: 12.41 }, { x: 0.9, y: 14.78 }, { x: 0.12, y: 16.41 },
  { x: 0, y: 17 }, { x: -0.12, y: 16.41 }, { x: -0.9, y: 14.78 }, { x: -2.74, y: 12.41 },
  { x: -5.66, y: 9.61 }, { x: -9.2, y: 6.56 }, { x: -12.62, y: 3.29 }, { x: -15.1, y: -0.26 },
  { x: -16, y: -4 }, { x: -15.1, y: -7.56 }, { x: -12.62, y: -10.36 }, { x: -9.2, y: -11.8 },
  { x: -5.66, y: -11.61 }, { x: -2.74, y: -9.99 }, { x: -0.9, y: -7.71 }, { x: -0.12, y: -5.76 },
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

// EyeParam indices: [ox, oy, h, w, slopeTop, slopeBottom, radiusTop, radiusBottom, bend, fold, shine]
type EyeTuple = [number, number, number, number, number, number, number, number, number, number, number];
type AnticKind = 'none' | 'squash' | 'stretch' | 'lookaway' | 'squint';
type TransStyle = 'morph' | 'slide' | 'turn' | 'wipe';

interface ExprPreset {
  right: EyeTuple;
  left: EyeTuple;
  antic: AnticKind;
  valence: -1 | 0 | 1;
  lean: number;
}

const E = (
  ox = 0, oy = 0, h = 40, w = 40, st = 0, sb = 0, rt = 8, rb = 8, bend = 0, fold = 0, shine = 0,
): EyeTuple => [ox, oy, h, w, st / 100, sb / 100, rt, rb, bend, fold, shine];

const EXPR_PRESETS: Record<string, ExprPreset> = {
  neutral:     { right: E(0, 0, 40, 40, 0, 0, 8, 8), left: E(0, 0, 40, 40, 0, 0, 8, 8), antic: 'none', valence: 0, lean: 0 },
  idle:        { right: E(0, 0, 40, 40, 0, 0, 8, 8), left: E(0, 0, 40, 40, 0, 0, 8, 8), antic: 'none', valence: 0, lean: 0 },
  angry:       { right: E(-3, 0, 24, 40, 30, 0, 4, 10), left: E(-3, 0, 24, 40, 30, 0, 4, 10), antic: 'squash', valence: -1, lean: 3 },
  glee:        { right: E(0, -2, 16, 40, 0, 0, 8, 4, 3), left: E(0, -2, 16, 40, 0, 0, 8, 4, 3), antic: 'squint', valence: 1, lean: 4 },
  happy:       { right: E(0, -1, 26, 40, 0, 0, 8, 6, 3), left: E(0, -1, 26, 40, 0, 0, 8, 6, 3), antic: 'squint', valence: 1, lean: 2 },
  sad:         { right: E(0, 0, 22, 40, -40, 0, 2, 10), left: E(0, 0, 22, 40, -40, 0, 2, 10), antic: 'stretch', valence: -1, lean: -4 },
  worried:     { right: E(-1, 0, 30, 40, -20, 0, 8, 8), left: E(-1, 0, 24, 40, -10, 0, 8, 8), antic: 'stretch', valence: -1, lean: -3 },
  focused:     { right: E(0, 1, 16, 40, 20, 0, 4, 4), left: E(0, 1, 16, 40, 20, 0, 4, 4), antic: 'squint', valence: 0, lean: 2 },
  annoyed:     { right: E(0, -1, 10, 40, 0, 0, 2, 4), left: E(0, 0, 16, 40, 0, 0, 4, 6), antic: 'lookaway', valence: -1, lean: -2 },
  surprised:   { right: E(-2, 0, 45, 45, 0, 0, 16, 16), left: E(-2, 0, 45, 45, 0, 0, 16, 16), antic: 'squash', valence: 0, lean: 5 },
  skeptic:     { right: E(0, -4, 22, 40, 30, 0, 2, 8), left: E(0, 0, 30, 40, 0, 0, 8, 8), antic: 'lookaway', valence: 0, lean: 0 },
  frustrated:  { right: E(3, -4, 14, 40, 0, 0, 2, 6), left: E(3, -4, 14, 40, 0, 0, 2, 6), antic: 'squash', valence: -1, lean: 0 },
  unimpressed: { right: E(3, -2, 24, 40, 0, 0, 2, 8), left: E(3, 0, 18, 40, 0, 0, 2, 6), antic: 'lookaway', valence: 0, lean: -2 },
  sleepy:      { right: E(0, -2, 10, 35, -10, -10, 4, 4), left: E(0, -2, 10, 35, -10, -10, 4, 4), antic: 'stretch', valence: 0, lean: -5 },
  suspicious:  { right: E(0, -2, 16, 40, 20, 0, 4, 4), left: E(0, 0, 22, 40, 0, 0, 6, 4), antic: 'lookaway', valence: 0, lean: 2 },
  squint:      { right: E(4, 0, 16, 26, 0, 0, 4, 4), left: E(-4, -2, 24, 35, 0, 0, 6, 6), antic: 'squint', valence: 0, lean: 0 },
  furious:     { right: E(-2, 0, 26, 40, 40, 0, 2, 8), left: E(-2, 0, 26, 40, 40, 0, 2, 8), antic: 'squash', valence: -1, lean: 6 },
  scared:      { right: E(-3, 0, 36, 40, -20, 0, 10, 8), left: E(-3, 0, 36, 40, -20, 0, 10, 8), antic: 'squash', valence: -1, lean: -8 },
  awe:         { right: E(2, -3, 40, 48, -10, 10, 12, 12, 0, 0, 4), left: E(2, -3, 40, 48, -10, 10, 12, 12, 0, 0, 4), antic: 'squash', valence: 1, lean: 6 },
  // Effect/extended presets matching feat/face-3d-engine
  joy:         { right: E(0, -3, 9, 38, 0, 0, 5, 5, 11), left: E(0, -3, 9, 38, 0, 0, 5, 5, 11), antic: 'squint', valence: 1, lean: 4 },
  serene:      { right: E(0, 3, 7, 36, 0, 0, 4, 4, -8), left: E(0, 3, 7, 36, 0, 0, 4, 4, -8), antic: 'none', valence: 0, lean: -2 },
  squeeze:     { right: E(-6, 0, 30, 8, 0, 0, 4, 4, 0, 13), left: E(-6, 0, 30, 8, 0, 0, 4, 4, 0, 13), antic: 'squash', valence: 0, lean: 3 },
  blank:       { right: E(0, 0, 12, 12, 0, 0, 6, 6), left: E(0, 0, 12, 12, 0, 0, 6, 6), antic: 'stretch', valence: 0, lean: -3 },
  sparkle:     { right: E(0, -2, 44, 40, 0, 0, 16, 12, 0, 0, 4), left: E(0, -2, 44, 40, 0, 0, 16, 12, 0, 0, 4), antic: 'squash', valence: 1, lean: 5 },
  uwu:         { right: E(0, -6, 11, 32, 0, 0, 5, 5, -12), left: E(0, -6, 11, 32, 0, 0, 5, 5, -12), antic: 'none', valence: 1, lean: 2 },
  xd:          { right: E(-5, 0, 32, 12, 0, 0, 6, 6, 0, 16), left: E(-5, 0, 32, 12, 0, 0, 6, 6, 0, 16), antic: 'squash', valence: 1, lean: 4 },
  knocked:     { right: E(0, 0, 7, 7, 0, 0, 4, 4), left: E(0, 0, 7, 7, 0, 0, 4, 4), antic: 'none', valence: 0, lean: 0 },
  cry:         { right: E(0, 1, 24, 40, -40, 0, 2, 10, 0, 0, 4), left: E(0, 1, 24, 40, -40, 0, 2, 10, 0, 0, 4), antic: 'stretch', valence: -1, lean: -4 },
  love:        { right: E(0, -1, 28, 40, 0, 0, 10, 10), left: E(0, -1, 28, 40, 0, 0, 10, 10), antic: 'squint', valence: 1, lean: 6 },
  confused:    { right: E(-1, 0, 30, 40, -15, 0, 8, 8), left: E(0, -3, 22, 40, 25, 0, 4, 8), antic: 'lookaway', valence: 0, lean: 1 },
  curious:     { right: E(0, -2, 34, 40, 0, 0, 10, 10, 0, 0, 3), left: E(0, 0, 42, 42, 0, 0, 14, 14, 0, 0, 4), antic: 'lookaway', valence: 0, lean: 3 },
  nervous:     { right: E(-2, 1, 24, 34, -25, 0, 6, 8), left: E(2, -1, 28, 36, -15, 0, 8, 8), antic: 'stretch', valence: -1, lean: -4 },
};

function autoStyle(from: string, to: string): TransStyle {
  if (to === 'sleepy' || from === 'sleepy') return 'wipe';
  const a = EXPR_PRESETS[from] ?? EXPR_PRESETS.neutral;
  const b = EXPR_PRESETS[to] ?? EXPR_PRESETS.neutral;
  if (a.valence * b.valence < 0) return 'turn';
  return b.antic === 'lookaway' ? 'slide' : 'morph';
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

function buildEyeShine(path: Path2D1Bit, s: EyeTuple, cx: number, cy: number) {
  path.clear();
  const [ox, oy, h, w, , , , , , , shine] = s;
  const t = Math.min(shine, h * 0.18);
  if (t < 0.8 || w < 6) return;
  const hw = w * 0.5;
  const hh = h * 0.5;
  const gx = cx + ox - hw * 0.42;
  const gy = cy + oy - hh * 0.42;
  const a = Math.min(hw, hh) * 0.32;
  path.stroke([{ x: gx - a, y: gy + a }, { x: gx + a, y: gy - a }], t);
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
  const kLine = 1.3;
  const hw = m.width * 0.5;
  if (hw < 1) return;
  const base = ay + 3 + m.open * 0.35;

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

  const kRim = 2;
  if (m.open > 2 * kRim + 1.5 && hw > kRim + 2) {
    const s = (hw - kRim) / hw;
    for (let i = n; i >= 0; i--) {
      const u = (-1 + (2 * i) / n) * s;
      const half = Math.max(0, m.open * 0.5 * profile(u / s) - kRim);
      path.add(ax + m.dx + u * hw, centre(u) - half);
    }
    for (let i = 0; i <= n; i++) {
      const u = (-1 + (2 * i) / n) * s;
      const half = Math.max(0, m.open * 0.5 * profile(u / s) - kRim);
      path.add(ax + m.dx + u * hw, centre(u) + half);
    }
    path.closeContour();
  }
}

function buildMouth(path: Path2D1Bit, shape: string, mw: number, ax: number, ay: number) {
  path.clear();
  const mx = ax - mw * 0.5;
  const my = ay;

  const curve = (base: number, k: number) => {
    const line: Vec2[] = [];
    for (let i = 0; i <= 10; i++) {
      const x = mx + ((mw + 1) * i) / 10;
      const n = (x - ax) / (mw * 0.5);
      line.push({ x, y: my + base + n * n * k });
    }
    path.vstroke(line, 3);
  };
  const ring = (y: number, ro: number, ri: number) => {
    path.circle(ax + 0.5, my + y, ro);
    path.circle(ax + 0.5, my + y, ri, true);
  };

  switch (shape) {
    case 'smile':
      curve(5, -5);
      break;
    case 'frown':
      curve(0, 4);
      break;
    case 'open':
      path.rrect(mx + 4, my - 2, mw - 8, 10, 4);
      path.rrect(mx + 6, my, mw - 12, 6, 3, true);
      break;
    case 'ooo':
      ring(3.5, 5.5, 3.5);
      break;
    case 'flat':
      path.rrect(mx + 2, my + 2, mw - 4, 3, 1);
      break;
    case 'uwum': {
      const bump = Math.floor(mw / 4.5);
      const line: Vec2[] = [];
      for (let i = 0; i <= 12; i += 2) {
        line.push({ x: ax - bump - bump * HALF_CIRCLE[i].x, y: my + 0.5 + 6 * HALF_CIRCLE[i].y });
      }
      for (let i = 12; i >= 0; i -= 2) {
        line.push({ x: ax + 1 + bump + bump * HALF_CIRCLE[i].x, y: my + 0.5 + 6 * HALF_CIRCLE[i].y });
      }
      path.stroke(line, 2.5);
      break;
    }
    case 'xdm': {
      const rx = mw * 0.5;
      const ry = 11;
      halfEllipse(path, ax + 0.5, my, rx, ry, 1, false);
      halfEllipse(path, ax + 0.5, my + 2, rx - 2.5, ry - 4.5, 1, true);
      halfEllipse(path, ax + 0.5, my + ry - 1, rx * 0.55, 4.5, -1, false);
      break;
    }
    case 'smirk':
      path.stroke([{ x: mx, y: my + 4.5 }, { x: mx + mw, y: my + 0.5 }], 3);
      path.circle(mx + mw + 0.5, my - 1.5, 2.5);
      break;
    case 'zigzag': {
      const segs = 5;
      const segW = Math.floor(mw / segs);
      let px = mx;
      const line: Vec2[] = [{ x: px, y: my + 1.5 }];
      for (let i = 0; i < segs; i++) {
        const nx = i === segs - 1 ? mx + mw : px + segW;
        line.push({ x: nx, y: my + 1.5 + ((i + 1) % 2 === 0 ? 0 : 4) });
        px = nx;
      }
      path.stroke(line, 3);
      break;
    }
    case 'bigo':
      ring(4.5, 8.5, 5.5);
      break;
    default:
      break;
  }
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

  private leftSprings = makeEyeSprings(EXPR_PRESETS.neutral.left);
  private rightSprings = makeEyeSprings(EXPR_PRESETS.neutral.right);
  private leftTarget: EyeTuple = EXPR_PRESETS.neutral.left;
  private rightTarget: EyeTuple = EXPR_PRESETS.neutral.right;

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
  private transAntic: AnticKind = 'none';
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
  private sobPhase = 0;
  private laughInt = 0;
  private laughRem = 0;
  private laughPhase = 0;
  private confusedInt = 0;
  private confusedRem = 0;
  private confusedPhase = 0;
  private sleepAmt = new Eased();
  private tears: Tear[] = [
    { wait: 0.1, grow: 0, y: 0, v: 0, falling: false },
    { wait: 0.45, grow: 0, y: 0, v: 0, falling: false },
  ];

  private eyeLocalX: [number, number] = [-23, 23];
  private eyeLocalBottom: [number, number] = [18, 18];
  private eyeBox: { x: number; y: number; w: number; h: number }[] = [
    { x: 20, y: 14, w: 36, h: 36 },
    { x: 72, y: 14, w: 36, h: 36 },
  ];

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
    return EXPR_PRESETS[this.expr] ? this.expr : 'neutral';
  }

  private applyTargets() {
    this.shownKey = this.resolveTargetKey();
    const p = EXPR_PRESETS[this.shownKey] ?? EXPR_PRESETS.neutral;
    this.leftTarget = p.left;
    this.rightTarget = p.right;
  }

  private setExpression(next: string) {
    const key = EXPR_PRESETS[next] ? next : 'neutral';
    this.love.tgt = key === 'love' ? 1 : 0;
    this.heart.tgt = key === 'love' ? 1 : 0;
    this.uwu.tgt = key === 'uwu' ? 1 : 0;
    this.xd.tgt = key === 'xd' ? 1 : 0;
    this.knocked.tgt = key === 'knocked' ? 1 : 0;
    this.cry.tgt = key === 'cry' ? 1 : 0;
    this.sleepAmt.tgt = key === 'sleepy' ? 1 : 0;
    if (key === 'confused' && this.expr !== 'confused') {
      this.confusedInt = 1;
      this.confusedRem = 1.2;
      this.confusedPhase = 0;
    }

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
    if (this.transStyle === 'slide') {
      this.transDir = this.slideCounter++ & 1 ? 1 : -1;
    } else if (this.gazeX.cur > 0.1) {
      this.transDir = 1;
    } else if (this.gazeX.cur < -0.1) {
      this.transDir = -1;
    } else {
      this.transDir = Math.random() < 0.5 ? -1 : 1;
    }
    const preset = EXPR_PRESETS[key] ?? EXPR_PRESETS.neutral;
    const ownMotion = this.transStyle === 'turn' || this.transStyle === 'slide';
    this.transAntic = ownMotion ? 'none' : preset.antic;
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

  private snapshotFace(cfg: MirrorConfig): FaceSnapshot {
    const lid = Math.max(0, this.dirOpen.x);
    return {
      left: readEyeSprings(this.leftSprings),
      right: readEyeSprings(this.rightSprings),
      openL: this.open.cur * this.openL.cur * lid,
      openR: this.open.cur * this.openR.cur * lid,
      squish: this.squish.cur,
      mouth: this.knocked.cur > 0.5 ? 'ooo' : this.xd.tgt > 0.5 ? 'xdm' : this.uwu.tgt > 0.5 ? 'uwum' : this.mouth,
      dizzy: this.knocked.cur,
      spin: this.spiral,
      posed: this.posed,
      pose: {
        width: cfg.mw * this.mpWidth.x,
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

    if (!cfg.power) {
      // Powered-off silhouette matching Pipo's resting screen
      const ew = Math.min(42, cfg.ew);
      const eh = 3;
      const lx = (OLED_W - (ew * 2 + cfg.es)) * 0.5;
      this.fb.fillRect(lx, OLED_H * 0.5 - 1, ew, eh, 1);
      this.fb.fillRect(lx + ew + cfg.es, OLED_H * 0.5 - 1, ew, eh, 1);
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
    if (this.confusedRem > 0) {
      this.confusedRem -= dt;
      this.confusedPhase += dt;
    } else if (this.confusedInt > 0) {
      this.confusedInt = Math.max(0, this.confusedInt - dt * 3);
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
          dOpen = 0.55;
          dOpenOmega = 40;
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
            this.oldFace = this.snapshotFace(cfg);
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
    this.gazeX.step(10, dt);
    this.gazeY.step(10, dt);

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
        this.blinkCooldown = 2.4 + Math.random() * 2.8;
      }
    }

    this.open.step(14, dt);
    this.openL.step(14, dt);
    this.openR.step(14, dt);
    this.squish.step(10, dt);

    this.love.step(8, dt);
    this.heart.step(9, dt);
    this.heartPulse += dt * 6;
    this.uwu.step(8, dt);
    this.xd.step(10, dt);
    this.knocked.step(8, dt);
    this.cry.step(7, dt);
    this.sleepAmt.step(4, dt);
    this.spiral += dt * 5.2;

    if (this.cry.cur > 0.05) {
      this.sobPhase += dt * 3.9;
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
    stepEyeSprings(this.leftSprings, this.leftTarget, 22, 0.72, dt);
    stepEyeSprings(this.rightSprings, this.rightTarget, 22, 0.72, dt);
    this.faceSX.step(dSX, dScaleOmega, dScaleZeta, dt);
    this.faceSY.step(dSY, dScaleOmega, dScaleZeta, dt);
    this.dirOpen.step(dOpen, dOpenOmega, dOpenZeta, dt);
    this.mouthPop.step(1, 28, 0.62, dt);

    const d = this.depth;
    const driftYaw = (Math.sin(this.time * 0.37) * 3 + Math.sin(this.time * 0.13 + 1) * 2) * d;
    const driftPitch = Math.sin(this.time * 0.29 + 2) * 2 * d;
    const driftRoll = Math.sin(this.time * 0.21 + 0.5) * 1.5 * d;

    const yawT = this.gazeX.cur * 42 * d + driftYaw + dYaw;
    let pitchT = -this.gazeY.cur * 22 * d + driftPitch;
    let rollT = driftRoll;
    if (this.confusedInt > 0.05) rollT += Math.sin(this.confusedPhase * 4) * 7 * this.confusedInt * d;
    if (this.knocked.cur > 0.05) rollT += Math.sin(this.spiral * 0.5) * 9 * this.knocked.cur * d;
    rollT += Math.sin(this.time * 3) * 5 * this.uwu.cur * d;
    pitchT += Math.sin(this.time * 17) * 5 * this.xd.cur * d;
    if (this.laughInt > 0.05) pitchT += Math.sin(this.laughPhase * 20) * 5 * this.laughInt * d;
    pitchT -= 10 * this.sleepAmt.cur * d;
    if (this.cry.cur > 0.05) pitchT += 6 * Math.pow(Math.max(0, Math.sin(this.sobPhase)), 6) * this.cry.cur * d;
    if (this.posed) pitchT += this.mpOpen.x * 0.5 * d;

    const preset = EXPR_PRESETS[this.expr] ?? EXPR_PRESETS.neutral;
    const zT = (preset.lean + this.love.cur * 6) * d;

    this.yaw.step(yawT, dYawOmega, dYawZeta, dt);
    this.pitch.step(pitchT, 16, 0.7, dt);
    this.roll.step(rollT, 14, 0.6, dt);
    this.z.step(zT, 9, 0.6, dt);

    const maxGazeX = (OLED_W - cfg.ew * 2 - cfg.es) * 0.5;
    const maxGazeY = (OLED_H - cfg.eh) * 0.5;
    const translate = 1 - 0.35 * d;
    const basePose: HeadPose = {
      yaw: this.yaw.x,
      pitch: this.pitch.x,
      roll: this.roll.x,
      z: this.z.x,
      tx: this.gazeX.cur * maxGazeX * translate,
      ty: this.gazeY.cur * maxGazeY * translate - Math.abs(Math.sin(this.time * 8.5)) * 1.5 * this.xd.cur,
      sx: this.faceSX.x,
      sy: this.faceSY.x,
    };

    if (drawOld && this.oldFace) {
      this.renderFace(this.oldFace, basePose, slideOld, cfg, false);
    }
    this.renderFace(this.snapshotFace(cfg), basePose, slideNew, cfg, true);

    if (this.love.cur >= 0.1) {
      this.drawLoveOverlay();
    } else if (this.uwu.cur >= 0.3) {
      this.drawBlush(this.uwu.cur, basePose);
    }
    if (this.cry.cur >= 0.3) {
      this.drawTears(basePose);
    }
  }

  private updateMouthPose(dt: number) {
    const laughing = this.laughInt > 0.1;
    const crying = this.cry.tgt > 0.5;
    const active = this.mouthAnim !== 0 || laughing || crying;

    let restCurve = 0;
    if (this.mouth === 'smile') restCurve = 5;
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
    } else if (crying) {
      const sob = Math.pow(Math.max(0, Math.sin(this.sobPhase)), 6);
      wave = 1;
      curve = -4;
      open = 5 * sob;
      round = 0.6;
      width = 0.9;
      this.mouthPhase += dt * 12;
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

    const sx = cfg.ew / 40;
    const sy = (cfg.eh / 40) * face.squish;
    const rs = Math.min(sx, sy);

    const eyeCenterY = 0;
    const leftX = (OLED_W - (cfg.ew + cfg.es + cfg.ew)) * 0.5;
    const eyeCX: [number, number] = [
      leftX + cfg.ew * 0.5 - OLED_W * 0.5,
      leftX + cfg.ew + cfg.es + cfg.ew * 0.5 - OLED_W * 0.5,
    ];

    const rim = this.edgeMode !== 0 && (Math.abs(pose.yaw) > 3 || Math.abs(pose.pitch) > 3);
    const rimFill: FillMode = this.edgeMode === 2 ? 'solid' : 'dither50';
    const rimZ = 3 + 9 * this.depth;
    const spiralR = Math.min(cfg.ew, cfg.eh) * 0.46;

    if (primary) this.drawDizzyStars(face, eyeCenterY, spiralR, cfg, false);

    const path = new Path2D1Bit();
    for (let i = 0; i < 2; i++) {
      const s = i ? face.right : face.left;
      const op = i ? face.openR : face.openL;
      const mirror = i ? -1 : 1;
      const scaled: EyeTuple = [
        s[0] * sx * mirror,
        s[1] * sy,
        Math.max(1, s[2] * sy * op),
        s[3] * sx,
        s[4] * mirror,
        s[5] * mirror,
        Math.max(0, s[6] * rs),
        Math.max(0, s[7] * rs),
        s[8] * sy,
        s[9] * sx * mirror,
        s[10] * sy * op,
      ];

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

      if (primary) {
        const fb = front.bounds();
        this.eyeBox[i] = { x: fb.x0, y: fb.y0, w: Math.max(1, fb.x1 - fb.x0), h: Math.max(1, fb.y1 - fb.y0) };
      }

      if (scaled[10] >= 0.8 && op > 0.25) {
        const glint = new Path2D1Bit();
        buildEyeShine(glint, scaled, eyeCX[i], eyeCenterY);
        this.proj.projectPath(glint, 0);
        this.fb.fill(glint, 'clear');
      }
    }

    if (primary) this.drawDizzyStars(face, eyeCenterY, spiralR, cfg, true);

    if (cfg.mouth !== 'none') {
      const extent = (e: EyeTuple) => {
        const cup = Math.max(0, -e[8]);
        const lift = Math.min(0, e[1]) * Math.min(1, cup * 0.25);
        return (e[2] + 2 * (cup + lift)) * sy;
      };
      const ay = eyeCenterY + Math.max(extent(face.left), extent(face.right), 2 * spiralR * face.dizzy) * 0.5 + 3.5;
      const mPath = new Path2D1Bit();
      if (face.posed) {
        buildMouthPose(mPath, face.pose, 0, ay);
      } else {
        buildMouth(mPath, face.mouth, cfg.mw, 0, ay);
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

  private drawDizzyStars(face: FaceSnapshot, eyeCY: number, spiralR: number, cfg: MirrorConfig, front: boolean) {
    if (face.dizzy < 0.05) return;
    const orbitX = (cfg.ew + cfg.es) * 0.8;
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

  private drawLoveOverlay() {
    if (this.heart.cur >= 0.9) {
      for (const b of this.eyeBox) this.fb.fillRect(b.x - 6, b.y - 6, b.w + 12, b.h + 12, 0);
    }
    const pulse = 1 + Math.sin(this.heartPulse) * 0.15;
    const s = Math.max(0.65, this.heart.cur * pulse * 0.92);
    for (const b of this.eyeBox) {
      const cx = b.x + b.w * 0.5;
      const cy = b.y + b.h * 0.5;
      const p = new Path2D1Bit();
      for (const h of HEART_PTS) p.add(cx + 0.5 + h.x * s, cy + 0.5 + h.y * s + 2 * s);
      p.closeContour();
      this.fb.fill(p, 'solid');
    }
    this.drawBlush(this.love.cur, { yaw: this.yaw.x, pitch: this.pitch.x, roll: this.roll.x, z: this.z.x, tx: 0, ty: 0, sx: 1, sy: 1 });
  }

  private drawBlush(amount: number, pose: HeadPose) {
    if (amount < 0.3) return;
    this.proj.setup(pose, OLED_W * 0.5, OLED_H * 0.5);
    const limit = OLED_H * 0.5 - 4;
    for (let i = 0; i < 2; i++) {
      const side = i ? 1 : -1;
      const p = new Path2D1Bit();
      p.ellipse(this.eyeLocalX[i] + side * 12, Math.min(this.eyeLocalBottom[i] + 4, limit), 6 * amount, 2.6);
      this.proj.projectPath(p, 0);
      this.fb.fill(p, 'dither50');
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
  mouth = 'smile',
  size: { ew: number; eh: number; es: number; mw: number } = { ew: 36, eh: 36, es: 10, mw: 20 },
): { eyes: string; mouth: string } {
  const face = EXPR_PRESETS[expression] ?? EXPR_PRESETS.neutral;
  const sx = size.ew / 40;
  const sy = size.eh / 40;
  const rs = Math.min(sx, sy);
  const leftX = (OLED_W - (size.ew * 2 + size.es)) * 0.5;
  const eyeCX = [leftX + size.ew * 0.5 - OLED_W * 0.5, leftX + size.ew * 1.5 + size.es - OLED_W * 0.5];

  let eyes = '';
  let mouthD = '';
  const path = new Path2D1Bit();
  for (let i = 0; i < 2; i++) {
    const s = i ? face.right : face.left;
    const mirror = i ? -1 : 1;
    buildEye(
      path,
      [s[0] * sx * mirror, s[1] * sy, Math.max(1, s[2] * sy), s[3] * sx, s[4] * mirror, s[5] * mirror,
        s[6] * rs, s[7] * rs, s[8] * sy, s[9] * sx * mirror, s[10] * sy],
      eyeCX[i],
      0,
    );
    eyes += pathToSvg(path, OLED_W * 0.5, OLED_H * 0.5);
  }

  if (mouth !== 'none') {
    const extent = (e: EyeTuple) => {
      const cup = Math.max(0, -e[8]);
      const lift = Math.min(0, e[1]) * Math.min(1, cup * 0.25);
      return (e[2] + 2 * (cup + lift)) * sy;
    };
    const ay = Math.max(extent(face.left), extent(face.right)) * 0.5 + 3.5;
    buildMouth(path, mouth, size.mw, 0, ay);
    mouthD = pathToSvg(path, OLED_W * 0.5, OLED_H * 0.5);
  }
  return { eyes, mouth: mouthD };
}
