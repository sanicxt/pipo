<script lang="ts">
  interface Props {
    shape?: 0 | 1 | 2 | 3;
    color?: string;
    expression?: string;
    size?: number;
    class?: string;
  }

  let {
    shape = 0,
    color = '#FFE59A',
    expression = 'neutral',
    size = 64,
    class: className = '',
  }: Props = $props();

  // Four distinct organic pebble/cloud silhouettes rotated naturally (never circles)
  const BLOB_SHAPES: Record<0 | 1 | 2 | 3, { path: string; transform: string }> = {
    0: {
      path: 'M38 11C59 5 87 12 91 37C95 62 84 89 54 91C24 93 6 77 9 49C11 26 20 16 38 11Z',
      transform: 'rotate(-5 50 50)',
    },
    1: {
      path: 'M53 8C77 10 95 27 90 55C86 78 65 94 37 89C14 84 5 64 11 40C17 16 32 6 53 8Z',
      transform: 'rotate(7 50 50)',
    },
    2: {
      path: 'M44 9C70 8 92 22 93 48C94 74 71 91 45 92C20 93 4 72 9 45C13 21 24 10 44 9Z',
      transform: 'rotate(-8 50 50)',
    },
    3: {
      path: 'M56 9C82 14 94 34 89 60C84 82 61 93 36 89C13 85 5 65 9 40C13 17 34 5 56 9Z',
      transform: 'rotate(6 50 50)',
    },
  };

  type EyeKind =
    | 'neutral'
    | 'happy'
    | 'glee'
    | 'sleepy'
    | 'love'
    | 'angry'
    | 'sad'
    | 'worried'
    | 'surprised'
    | 'scared'
    | 'focused'
    | 'annoyed'
    | 'unimpressed'
    | 'curious'
    | 'xd'
    | 'uwu'
    | 'nervous'
    | 'wink';

  function kindFor(expr: string): EyeKind {
    switch (expr.toLowerCase()) {
      case 'happy':
      case 'laugh':
        return 'happy';
      case 'glee':
        return 'glee';
      case 'sleepy':
      case 'blink':
        return 'sleepy';
      case 'love':
        return 'love';
      case 'angry':
      case 'furious':
        return 'angry';
      case 'sad':
      case 'cry':
        return 'sad';
      case 'worried':
        return 'worried';
      case 'surprised':
      case 'awe':
        return 'surprised';
      case 'scared':
        return 'scared';
      case 'focused':
        return 'focused';
      case 'annoyed':
        return 'annoyed';
      case 'unimpressed':
        return 'unimpressed';
      case 'curious':
      case 'confused':
      case 'skeptic':
      case 'suspicious':
      case 'squint':
        return 'curious';
      case 'xd':
      case 'knocked':
        return 'xd';
      case 'uwu':
        return 'uwu';
      case 'nervous':
        return 'nervous';
      case 'wink':
      case 'winkr':
        return 'wink';
      default:
        return 'neutral';
    }
  }

  let body = $derived(BLOB_SHAPES[shape]);
  let kind = $derived(kindFor(expression));
  let hasBlush = $derived(
    kind === 'happy' ||
      kind === 'glee' ||
      kind === 'love' ||
      kind === 'uwu' ||
      kind === 'wink' ||
      kind === 'neutral',
  );
</script>

<svg
  width={size}
  height={size}
  viewBox="0 0 100 100"
  fill="none"
  aria-hidden="true"
  class="shrink-0 {className}"
>
  <g transform={body.transform}>
    <path d={body.path} fill={color} />
  </g>

  {#if hasBlush}
    <ellipse cx="22" cy="59" rx="7.5" ry="4.2" fill="#FF8FA8" opacity="0.45" />
    <ellipse cx="78" cy="59" rx="7.5" ry="4.2" fill="#FF8FA8" opacity="0.45" />
  {/if}

  {#if kind === 'happy'}
    <path
      d="M27 50 C28 38, 43 38, 44 50"
      stroke="#111111"
      stroke-width="6.2"
      stroke-linecap="round"
    />
    <path
      d="M56 50 C57 38, 72 38, 73 50"
      stroke="#111111"
      stroke-width="6.2"
      stroke-linecap="round"
    />
  {:else if kind === 'glee'}
    <path
      d="M26 51 L35.5 39 L45 51"
      stroke="#111111"
      stroke-width="6"
      stroke-linecap="round"
      stroke-linejoin="round"
    />
    <path
      d="M55 51 L64.5 39 L74 51"
      stroke="#111111"
      stroke-width="6"
      stroke-linecap="round"
      stroke-linejoin="round"
    />
  {:else if kind === 'sleepy'}
    <line
      x1="27"
      y1="47"
      x2="44"
      y2="49"
      stroke="#111111"
      stroke-width="5.8"
      stroke-linecap="round"
    />
    <line
      x1="56"
      y1="49"
      x2="73"
      y2="47"
      stroke="#111111"
      stroke-width="5.8"
      stroke-linecap="round"
    />
  {:else if kind === 'uwu'}
    <path
      d="M27 44 Q35.5 55 44 44"
      stroke="#111111"
      stroke-width="5.6"
      stroke-linecap="round"
    />
    <path
      d="M56 44 Q64.5 55 73 44"
      stroke="#111111"
      stroke-width="5.6"
      stroke-linecap="round"
    />
  {:else if kind === 'xd'}
    <path
      d="M28 38 L42 46 L28 54"
      stroke="#111111"
      stroke-width="5.6"
      stroke-linecap="round"
      stroke-linejoin="round"
    />
    <path
      d="M72 38 L58 46 L72 54"
      stroke="#111111"
      stroke-width="5.6"
      stroke-linecap="round"
      stroke-linejoin="round"
    />
  {:else if kind === 'love'}
    <path
      d="M35.5 56 C23 47, 24 34, 35.5 41 C47 34, 48 47, 35.5 56 Z"
      fill="#141210"
    />
    <path
      d="M64.5 56 C52 47, 53 34, 64.5 41 C76 34, 77 47, 64.5 56 Z"
      fill="#141210"
    />
    <circle cx="31.5" cy="43" r="2.2" fill="#FFFFFF" opacity="0.85" />
    <circle cx="60.5" cy="43" r="2.2" fill="#FFFFFF" opacity="0.85" />
  {:else if kind === 'angry'}
    <!-- Solid #111111 inward-slanted angry wedges + determined brow lines (zero white overlay) -->
    <path
      d="M27 36 L44 42 L44 52 C44 55, 27 55, 27 49 Z"
      fill="#111111"
    />
    <path
      d="M73 36 L56 42 L56 52 C56 55, 73 55, 73 49 Z"
      fill="#111111"
    />
  {:else if kind === 'focused'}
    <path
      d="M27 40 L44 44 L44 50 L27 50 Z"
      fill="#111111"
    />
    <path
      d="M73 40 L56 44 L56 50 L73 50 Z"
      fill="#111111"
    />
  {:else if kind === 'sad'}
    <!-- Droopy outward-tilted sad arcs in #111111 -->
    <path
      d="M27 51 C29 44, 38 39, 44 42 C45 50, 39 55, 29 53 Z"
      fill="#111111"
    />
    <path
      d="M73 51 C71 44, 62 39, 56 42 C55 50, 61 55, 71 53 Z"
      fill="#111111"
    />
  {:else if kind === 'worried'}
    <path
      d="M27 48 C29 42, 37 37, 43 40 L43 53 C43 56, 27 55, 27 48 Z"
      fill="#111111"
    />
    <path
      d="M73 49 C71 44, 63 40, 57 42 L57 52 C57 55, 73 54, 73 49 Z"
      fill="#111111"
    />
  {:else if kind === 'surprised'}
    <ellipse cx="35.5" cy="46" rx="9" ry="13.5" fill="#141210" />
    <ellipse cx="64.5" cy="46" rx="9" ry="13.5" fill="#141210" />
    <circle cx="32.5" cy="40.5" r="3" fill="#FFFFFF" opacity="0.88" />
    <circle cx="61.5" cy="40.5" r="3" fill="#FFFFFF" opacity="0.88" />
  {:else if kind === 'scared'}
    <ellipse cx="35.5" cy="47" rx="8.5" ry="14" fill="#111111" />
    <ellipse cx="64.5" cy="47" rx="8.5" ry="14" fill="#111111" />
  {:else if kind === 'annoyed'}
    <path d="M27 46 L44 46 A8.5 7 0 0 1 27 46 Z" fill="#111111" />
    <path d="M56 45 L73 45 A8.5 8 0 0 1 56 45 Z" fill="#111111" />
  {:else if kind === 'unimpressed'}
    <path d="M27 45 L44 45 L44 51 C44 55, 27 55, 27 51 Z" fill="#111111" />
    <path d="M56 43 L73 43 L73 50 C73 54, 56 54, 56 50 Z" fill="#111111" />
  {:else if kind === 'curious'}
    <rect x="28" y="42" width="14" height="9" rx="4.5" fill="#141210" />
    <ellipse cx="64.5" cy="45" rx="7.5" ry="12" fill="#141210" />
    <circle cx="62" cy="40" r="2.4" fill="#FFFFFF" opacity="0.88" />
  {:else if kind === 'nervous'}
    <ellipse cx="35" cy="48" rx="6.5" ry="9" fill="#111111" />
    <ellipse cx="65" cy="44" rx="7.5" ry="11.5" fill="#111111" />
  {:else if kind === 'wink'}
    <rect x="29" y="37" width="13" height="17" rx="6" fill="#141210" />
    <circle cx="33.5" cy="42" r="2.5" fill="#FFFFFF" opacity="0.88" />
    <path
      d="M56 49 C57 39, 72 39, 73 49"
      stroke="#141210"
      stroke-width="6"
      stroke-linecap="round"
    />
  {:else}
    <!-- Neutral / idle rounded rectangles matching Pipo's signature eye blocks -->
    <rect x="29" y="37" width="12.5" height="17" rx="6" fill="#141210" />
    <rect x="58.5" y="37" width="12.5" height="17" rx="6" fill="#141210" />
    <circle cx="33.2" cy="42" r="2.3" fill="#FFFFFF" opacity="0.85" />
    <circle cx="62.7" cy="42" r="2.3" fill="#FFFFFF" opacity="0.85" />
  {/if}
</svg>
