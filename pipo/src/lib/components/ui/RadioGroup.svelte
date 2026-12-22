<script lang="ts">
  interface Option<T extends string | number> {
    value: T;
    label: string;
    description?: string;
  }

  interface Props<T extends string | number> {
    value: T;
    options: Option<T>[];
    disabled?: boolean;
    label: string;
    layout?: 'row' | 'col';
    onchange?: (value: T) => void;
  }

  let {
    value = $bindable(),
    options,
    disabled = false,
    label,
    layout = 'row',
    onchange,
  }: Props<string | number> = $props();

  function select(next: string | number) {
    if (disabled || value === next) return;
    value = next;
    onchange?.(next);
  }
</script>

<div
  role="radiogroup"
  aria-label={label}
  class={layout === 'row' ? 'flex flex-wrap gap-4' : 'flex flex-col gap-2'}
>
  {#each options as opt (opt.value)}
    {@const selected = value === opt.value}
    <button
      type="button"
      role="radio"
      aria-checked={selected}
      {disabled}
      onclick={() => select(opt.value)}
      class="pipo-pressable inline-flex items-center gap-2.5 min-h-[44px] py-1 text-left disabled:opacity-45 disabled:cursor-not-allowed"
    >
      <span
        class="h-5 w-5 shrink-0 rounded-full border-[1.5px] border-ink flex items-center justify-center"
        aria-hidden="true"
      >
        {#if selected}
          <span class="h-2.5 w-2.5 rounded-full bg-ink"></span>
        {/if}
      </span>
      <span>
        <span class="type-body text-ink">{opt.label}</span>
        {#if opt.description}
          <span class="block type-small text-ink-muted">{opt.description}</span>
        {/if}
      </span>
    </button>
  {/each}
</div>
