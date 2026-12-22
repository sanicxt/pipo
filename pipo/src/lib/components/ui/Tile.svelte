<script lang="ts">
  import type { Snippet } from 'svelte';
  import ChevronRight from 'lucide-svelte/icons/chevron-right';
  import Check from 'lucide-svelte/icons/check';
  import PipoBot from '$lib/components/PipoBot.svelte';

  interface Props {
    title: string;
    subtitle?: string;
    expression?: string;
    selected?: boolean;
    compact?: boolean;
    disabled?: boolean;
    onclick?: () => void;
    badge?: Snippet;
    class?: string;
  }

  let {
    title,
    subtitle,
    expression = 'neutral',
    selected = false,
    compact = false,
    disabled = false,
    onclick,
    badge,
    class: className = '',
  }: Props = $props();

</script>

<button
  type="button"
  {disabled}
  {onclick}
  aria-current={selected ? 'true' : undefined}
  class="pipo-pressable relative w-full flex flex-col justify-between text-left disabled:opacity-45 disabled:cursor-not-allowed {selected
    ? 'bg-plum text-plum-ink shadow-(--pipo-shadow-lg)'
    : 'bg-card text-ink shadow-(--pipo-shadow)'} {compact
    ? 'rounded-[20px] p-2.5 min-h-[100px]'
    : 'rounded-[24px] p-4 min-h-[140px]'} {className}"
>
  <!-- The face Pipo makes for this expression, drawn with the engine's own shapes. -->
  <div class="relative w-full">
    <PipoBot variant="screen" {expression} blink={false} class="w-full h-auto" />
    {#if badge}
      <div class="absolute -top-1 -right-1">{@render badge()}</div>
    {:else if compact && selected}
      <span
        class="absolute -top-1 -right-1 h-6 w-6 rounded-full bg-lime text-lime-ink flex items-center justify-center"
        aria-hidden="true"
      >
        <Check class="w-3.5 h-3.5" strokeWidth={2.5} />
      </span>
    {/if}
  </div>

  <div class="mt-2 flex items-end justify-between gap-1.5 w-full">
    <div class="min-w-0 flex-1">
      <div
        class="{compact
          ? 'text-[13px] leading-[17px]'
          : 'text-[17px] leading-[22px]'} font-extrabold truncate"
      >
        {title}
      </div>
      {#if subtitle && !compact}
        <div class="type-small line-clamp-2 mt-0.5 {selected ? 'text-plum-ink/70' : 'text-ink-muted'}">{subtitle}</div>
      {/if}
    </div>
    {#if !compact}
      <span
        class="h-8 w-8 shrink-0 rounded-full flex items-center justify-center {selected
          ? 'bg-lime text-lime-ink'
          : 'bg-subtle text-ink'}"
        aria-hidden="true"
      >
        {#if selected}
          <Check class="w-4 h-4" strokeWidth={2.25} />
        {:else}
          <ChevronRight class="w-4 h-4" strokeWidth={2.2} />
        {/if}
      </span>
    {/if}
  </div>
</button>
