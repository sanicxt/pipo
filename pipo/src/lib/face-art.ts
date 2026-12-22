import { faceSvgPath, OLED_H, OLED_W } from './oled-renderer';

// Mouth the device would most likely wear with each expression, so the
// mascot reads the same as the OLED without needing the live mouth state.
const MOUTH_FOR: Record<string, string> = {
  sad: 'frown',
  cry: 'frown',
  worried: 'frown',
  nervous: 'frown',
  scared: 'frown',
  surprised: 'ooo',
  awe: 'ooo',
  knocked: 'ooo',
  angry: 'flat',
  furious: 'flat',
  annoyed: 'flat',
  frustrated: 'flat',
  focused: 'flat',
  unimpressed: 'flat',
  skeptic: 'flat',
  suspicious: 'flat',
  sleepy: 'flat',
  serene: 'flat',
  uwu: 'uwum',
  xd: 'xdm',
};

const faceCache = new Map<string, { eyes: string; mouth: string }>();

export function botFacePath(expression: string, mouth?: string): { eyes: string; mouth: string } {
  const raw = (expression || 'neutral').toLowerCase();
  // Blink and wink are one-shot actions, not presets; show the closest held face.
  const expr = raw === 'blink' ? 'sleepy' : raw === 'wink' ? 'squint' : raw;
  const m = mouth ?? (raw === 'blink' || raw === 'wink' ? 'smile' : (MOUTH_FOR[expr] ?? 'smile'));
  const key = `${expr}|${m}`;
  let d = faceCache.get(key);
  if (!d) {
    d = faceSvgPath(expr, m);
    faceCache.set(key, d);
  }
  return d;
}

export type BotVariant = 'full' | 'head' | 'screen';

export const BOT_BOX: Record<BotVariant, { box: string; ratio: number }> = {
  full: { box: '0 10 240 292', ratio: 292 / 240 },
  head: { box: '0 10 240 150', ratio: 150 / 240 },
  screen: { box: '54 46 132 70', ratio: 70 / 132 },
};

const PINK = '#F6A8C6';
const svgCache = new Map<string, string>();

/** The gold robot mascot with an engine-accurate face, as SVG markup. */
export function botSvg(expression: string, variant: BotVariant = 'full', mouth?: string): string {
  const key = `${variant}|${expression}|${mouth ?? ''}`;
  const hit = svgCache.get(key);
  if (hit) return hit;
  const face = botFacePath(expression, mouth);
  let body = '';
  if (variant !== 'screen') {
    for (const cx of [30, 210]) {
      body +=
        `<circle cx="${cx}" cy="86" r="24" fill="#D99D1E"/>` +
        `<circle cx="${cx}" cy="86" r="14" fill="none" stroke="#B57F0E" stroke-width="3"/>` +
        `<circle cx="${cx}" cy="86" r="6" fill="#EDB12E"/>`;
    }
    if (variant === 'full') {
      body +=
        '<rect x="70" y="252" width="100" height="26" rx="8" fill="#1F2027"/>' +
        '<rect x="48" y="270" width="68" height="28" rx="14" fill="#26272E"/>' +
        '<rect x="124" y="270" width="68" height="28" rx="14" fill="#26272E"/>' +
        '<rect x="96" y="150" width="48" height="40" rx="6" fill="#1B1C22"/>' +
        '<path d="M64 188 Q120 178 176 188 L198 258 Q120 270 42 258 Z" fill="#2F63D9"/>' +
        '<path d="M101 186 L139 186 L148 262 L92 262 Z" fill="#1F2027"/>' +
        '<rect x="113" y="190" width="14" height="8" rx="2.5" fill="#EDB12E"/>' +
        '<path d="M113.5 197 L126.5 197 L130 230 L120 241 L110 230 Z" fill="#EDB12E"/>';
    }
    body +=
      '<rect x="32" y="28" width="176" height="130" rx="38" fill="#C48A14"/>' +
      '<rect x="32" y="20" width="176" height="130" rx="38" fill="#EDB12E"/>' +
      '<rect x="98" y="15" width="44" height="10" rx="5" fill="#C48A14"/>' +
      '<rect x="44" y="36" width="152" height="90" rx="24" fill="#1B1C22"/>';
  }
  body += '<rect x="54" y="46" width="132" height="70" rx="12" fill="#0E1018"/>';
  body +=
    '<g transform="translate(120 81) scale(0.94) translate(-64 -32)">' +
    `<path d="${face.eyes}" fill="${PINK}"/><path d="${face.mouth}" fill="${PINK}"/></g>`;
  const svg = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="${BOT_BOX[variant].box}">${body}</svg>`;
  svgCache.set(key, svg);
  return svg;
}

/**
 * A 1-bit framebuffer as SVG: one path, a rectangle per horizontal run of
 * lit pixels. Typically a few hundred runs, which the SVG element rasterises
 * far faster than per-pixel views.
 */
export function framebufferSvg(data: Uint8Array, lit: string, bg: string, alpha = 1): string {
  let d = '';
  for (let y = 0; y < OLED_H; y++) {
    const row = y * OLED_W;
    let x = 0;
    while (x < OLED_W) {
      if (!data[row + x]) {
        x++;
        continue;
      }
      const start = x;
      while (x < OLED_W && data[row + x]) x++;
      d += `M${start} ${y}h${x - start}v1h${start - x}z`;
    }
  }
  return (
    `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${OLED_W} ${OLED_H}" preserveAspectRatio="none">` +
    `<rect width="${OLED_W}" height="${OLED_H}" fill="${bg}"/>` +
    (d ? `<path d="${d}" fill="${lit}" fill-opacity="${alpha.toFixed(2)}"/>` : '') +
    '</svg>'
  );
}
