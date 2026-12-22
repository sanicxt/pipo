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

  let index = $derived(options.findIndex((o) => o.value === value));
  let isNeutral = $derived(accent === 'neutral');

  function select(next: string | number) {
    if (disabled || value === next) return;
    value = next;
    onchange?.(next);
  }
</script>

<!-- One pill slides between options rather than each option repainting, so a
     change reads as movement. Gap and padding are 4px; the maths below relies on it. -->
<div
  role="radiogroup"
  aria-label={label}
  class="relative grid rounded-full bg-subtle p-1 gap-1 w-full {disabled ? 'opacity-50' : ''}"
  style="grid-template-columns: repeat({options.length}, minmax(0, 1fr));"
>
  {#if index >= 0}
    <span
      aria-hidden="true"
      class="pipo-seg-pill absolute top-1 bottom-1 left-1 rounded-full {isNeutral
        ? 'bg-card shadow-xs'
        : 'bg-plum shadow-(--pipo-shadow)'}"
      style="width: calc((100% - 8px - {(options.length - 1) * 4}px) / {options.length}); transform: translateX(calc({index} * (100% + 4px)));"
    ></span>
  {/if}
  {#each options as opt, i (opt.value)}
    <button
      type="button"
      role="radio"
      aria-checked={i === index}
      {disabled}
      onclick={() => select(opt.value)}
      class="pipo-pressable relative z-10 {size === 'sm'
        ? 'min-h-[34px] px-2 text-[13px]'
        : 'min-h-[40px] px-2.5 text-[14px]'} rounded-full leading-none whitespace-nowrap transition-colors duration-200 truncate disabled:cursor-not-allowed {i ===
      index
        ? isNeutral
          ? 'text-ink font-bold'
          : 'text-plum-ink font-bold'
        : 'text-ink-muted font-semibold hover:text-ink'}"
    >
      {opt.label}
    </button>
  {/each}
</div>

<style>
  .pipo-seg-pill {
    transition: transform 380ms var(--pipo-ease-spring), width 200ms ease;
  }
</style>
