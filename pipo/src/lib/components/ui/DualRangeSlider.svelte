<script lang="ts">
  import { Slider as BitsSlider } from 'bits-ui';

  type AccentColor = 'butter' | 'blossom' | 'mint' | 'sky';

  interface Props {
    valueMin: number;
    valueMax: number;
    min?: number;
    max?: number;
    step?: number;
    disabled?: boolean;
    label?: string;
    color?: AccentColor;
    onchange?: (min: number, max: number) => void;
  }

  let {
    valueMin = $bindable(2),
    valueMax = $bindable(5),
    min = 1,
    max = 10,
    step = 1,
    disabled = false,
    label = 'Range',
    color = 'butter',
    onchange,
  }: Props = $props();

  const fillMap: Record<AccentColor, string> = {
    butter: 'bg-(--pipo-slider-butter)',
    blossom: 'bg-(--pipo-slider-blossom)',
    mint: 'bg-(--pipo-slider-mint)',
    sky: 'bg-(--pipo-slider-sky)',
  };

  function handleValueChange(next: number[]) {
    if (next.length < 2) return;
    valueMin = Math.min(next[0], next[1]);
    valueMax = Math.max(next[0], next[1]);
  }

  function handleValueCommit(next: number[]) {
    if (next.length < 2) return;
    const lo = Math.min(next[0], next[1]);
    const hi = Math.max(next[0], next[1]);
    valueMin = lo;
    valueMax = hi;
    onchange?.(lo, hi);
  }
</script>

<BitsSlider.Root
  type="multiple"
  value={[valueMin, valueMax]}
  {min}
  {max}
  {step}
  {disabled}
  onValueChange={handleValueChange}
  onValueCommit={handleValueCommit}
  aria-label={label}
  class="relative flex w-full touch-none select-none items-center py-3 {disabled
    ? 'opacity-45 cursor-not-allowed'
    : 'cursor-pointer'}"
>
  <span class="relative h-1.5 w-full grow overflow-hidden rounded-full bg-track">
    <BitsSlider.Range class="absolute h-full rounded-full {fillMap[color]}" />
  </span>
  <BitsSlider.Thumb
    index={0}
    aria-label="{label} minimum"
    class="block h-5 w-5 rounded-full bg-(--pipo-slider-thumb) ring-2 ring-card shadow-xs transition-transform active:scale-110 focus-visible:outline-none focus-visible:ring-4 focus-visible:ring-ink/20"
  />
  <BitsSlider.Thumb
    index={1}
    aria-label="{label} maximum"
    class="block h-5 w-5 rounded-full bg-(--pipo-slider-thumb) ring-2 ring-card shadow-xs transition-transform active:scale-110 focus-visible:outline-none focus-visible:ring-4 focus-visible:ring-ink/20"
  />
</BitsSlider.Root>
