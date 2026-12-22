<script lang="ts" module>
  import { faceSvgPath } from '$lib/oled-renderer';

  // Mouth the device would most likely wear with each expression, so the
  // mascot reads the same as the OLED without needing the live mouth state.
  const mouthFor: Record<string, string> = {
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

  const cache = new Map<string, { eyes: string; mouth: string }>();

  export function botFacePath(expression: string, mouth?: string): { eyes: string; mouth: string } {
    const raw = (expression || 'neutral').toLowerCase();
    // Blink and wink are one-shot actions, not presets; show the closest held face.
    const expr = raw === 'blink' ? 'sleepy' : raw === 'wink' ? 'squint' : raw;
    const m = mouth ?? (raw === 'blink' || raw === 'wink' ? 'smile' : (mouthFor[expr] ?? 'smile'));
    const key = `${expr}|${m}`;
    let d = cache.get(key);
    if (!d) {
      d = faceSvgPath(expr, m);
      cache.set(key, d);
    }
    return d;
  }
</script>

<script lang="ts">
  interface Props {
    expression?: string;
    mouth?: string;
    // 'full' is the whole robot, 'head' the head and ears, 'screen' just the face screen.
    variant?: 'full' | 'head' | 'screen';
    // Rendered width in px; height follows the variant's aspect ratio.
    size?: number;
    blink?: boolean;
    label?: string;
    class?: string;
  }

  let {
    expression = 'neutral',
    mouth,
    variant = 'full',
    size = 120,
    blink = true,
    label,
    class: className = '',
  }: Props = $props();

  let face = $derived(botFacePath(expression, mouth));
  const boxes = {
    full: { box: '0 10 240 292', ratio: 292 / 240 },
    head: { box: '0 10 240 150', ratio: 150 / 240 },
    screen: { box: '54 46 132 70', ratio: 70 / 132 },
  };
  let viewBox = $derived(boxes[variant].box);
  let height = $derived(Math.round(size * boxes[variant].ratio));
  let canBlink = $derived(blink && !['sleepy', 'serene', 'joy', 'uwu', 'knocked'].includes(expression));
</script>

<svg
  {viewBox}
  width={size}
  {height}
  class="block {className}"
  role={label ? 'img' : undefined}
  aria-label={label}
  aria-hidden={label ? undefined : 'true'}
  xmlns="http://www.w3.org/2000/svg"
>
  {#if variant !== 'screen'}
  <!-- ear discs sit behind the head -->
  {#each [30, 210] as cx (cx)}
    <circle {cx} cy="86" r="24" fill="#D99D1E" />
    <circle {cx} cy="86" r="14" fill="none" stroke="#B57F0E" stroke-width="3" />
    <circle {cx} cy="86" r="6" fill="#EDB12E" />
  {/each}

  {#if variant === 'full'}
    <!-- shoes and legs -->
    <rect x="70" y="252" width="100" height="26" rx="8" fill="#1F2027" />
    <rect x="48" y="270" width="68" height="28" rx="14" fill="#26272E" />
    <rect x="124" y="270" width="68" height="28" rx="14" fill="#26272E" />

    <!-- neck -->
    <rect x="96" y="150" width="48" height="40" rx="6" fill="#1B1C22" />

    <!-- open blue jacket over a black shirt, gold tie -->
    <path d="M64 188 Q120 178 176 188 L198 258 Q120 270 42 258 Z" fill="#2F63D9" />
    <path d="M101 186 L139 186 L148 262 L92 262 Z" fill="#1F2027" />
    <rect x="113" y="190" width="14" height="8" rx="2.5" fill="#EDB12E" />
    <path d="M113.5 197 L126.5 197 L130 230 L120 241 L110 230 Z" fill="#EDB12E" />
  {/if}

  <!-- cube head; the darker copy underneath gives the bottom edge depth -->
  <rect x="32" y="28" width="176" height="130" rx="38" fill="#C48A14" />
  <rect x="32" y="20" width="176" height="130" rx="38" fill="#EDB12E" />
  <rect x="98" y="15" width="44" height="10" rx="5" fill="#C48A14" />

  <!-- bezel and a 2:1 screen, the same shape as the OLED -->
  <rect x="44" y="36" width="152" height="90" rx="24" fill="#1B1C22" />
  {/if}
  <rect x="54" y="46" width="132" height="70" rx="12" fill="#0E1018" />

  <g transform="translate(120 81) scale(0.94) translate(-64 -32)">
    <path d={face.eyes} fill="#F6A8C6" class={canBlink ? 'pipo-bot-blink' : ''} />
    <path d={face.mouth} fill="#F6A8C6" />
  </g>
</svg>

<style>
  .pipo-bot-blink {
    transform-box: fill-box;
    transform-origin: center;
    animation: pipo-bot-blink 5s infinite;
  }

  @keyframes pipo-bot-blink {
    0%,
    94%,
    100% {
      transform: scaleY(1);
    }
    97% {
      transform: scaleY(0.1);
    }
  }

  @media (prefers-reduced-motion: reduce) {
    .pipo-bot-blink {
      animation: none;
    }
  }
</style>
