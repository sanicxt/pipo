<script lang="ts">
  import { Slider as BitsSlider } from 'bits-ui';

  type AccentColor = 'butter' | 'blossom' | 'mint' | 'sky';

  interface Props {
    value: number;
    min: number;
    max: number;
    step?: number;
    disabled?: boolean;
    label: string;
    color?: AccentColor;
    oninput?: (value: number) => void;
    onchange?: (value: number) => void;
  }

  let {
    value = $bindable(0),
    min,
    max,
    step = 1,
    disabled = false,
    label,
    color = 'butter',
    oninput,
    onchange,
  }: Props = $props();

  const fillMap: Record<AccentColor, string> = {
    butter: 'bg-(--pipo-slider-butter)',
    blossom: 'bg-(--pipo-slider-blossom)',
    mint: 'bg-(--pipo-slider-mint)',
    sky: 'bg-(--pipo-slider-sky)',
  };

  function handleValueChange(next: number) {
    value = next;
    oninput?.(next);
  }

  function handleValueCommit(next: number) {
    value = next;
    onchange?.(next);
  }
</script>

<BitsSlider.Root
  type="single"
  {value}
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
    class="block h-5 w-5 rounded-full bg-(--pipo-slider-thumb) ring-2 ring-card shadow-xs transition-transform active:scale-110 focus-visible:outline-none focus-visible:ring-4 focus-visible:ring-ink/20"
  />
</BitsSlider.Root>
