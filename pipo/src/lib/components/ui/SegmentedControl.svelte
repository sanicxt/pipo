<script lang="ts">
  type Accent = 'butter' | 'blossom' | 'mint' | 'sky' | 'neutral';

  interface Option<T extends string | number> {
    value: T;
    label: string;
  }

  interface Props<T extends string | number> {
    value: T;
    options: Option<T>[];
    label: string;
    accent?: Accent;
    disabled?: boolean;
    size?: 'sm' | 'md';
    onchange?: (value: T) => void;
  }

  let {
    value = $bindable(),
    options,
    label,
    accent = 'neutral',
    disabled = false,
    size = 'md',
    onchange,
  }: Props<string | number> = $props();

  const activeMap: Record<Accent, string> = {
    butter: 'bg-butter text-[#141210] font-semibold shadow-xs',
    blossom: 'bg-blossom text-[#141210] font-semibold shadow-xs',
    mint: 'bg-mint text-[#141210] font-semibold shadow-xs',
    sky: 'bg-sky text-[#141210] font-semibold shadow-xs',
    neutral: 'bg-card text-ink font-semibold shadow-xs',
  };

  let gridCols = $derived(
    options.length === 2 ? 'grid-cols-2' : options.length === 3 ? 'grid-cols-3' : 'grid-cols-4',
  );

  function select(next: string | number) {
    if (disabled || value === next) return;
    value = next;
    onchange?.(next);
  }
</script>

<div
  role="radiogroup"
  aria-label={label}
  class="grid {gridCols} rounded-full bg-subtle border border-edge/80 p-1 gap-1 w-full {disabled
    ? 'opacity-50'
    : ''}"
>
  {#each options as opt (opt.value)}
    {@const selected = value === opt.value}
    <button
      type="button"
      role="radio"
      aria-checked={selected}
      {disabled}
      onclick={() => select(opt.value)}
      class="pipo-pressable {size === 'sm'
        ? 'min-h-[34px] px-2.5 text-[13px]'
        : 'min-h-[38px] px-3 text-[14px]'} rounded-full leading-none font-medium transition-colors truncate disabled:cursor-not-allowed {selected
        ? activeMap[accent]
        : 'text-ink-muted hover:text-ink'}"
    >
      {opt.label}
    </button>
  {/each}
</div>

