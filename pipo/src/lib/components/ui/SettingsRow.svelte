<script lang="ts">
  import type { Snippet } from 'svelte';
  import ChevronRight from 'lucide-svelte/icons/chevron-right';

  type Accent = 'neutral' | 'butter' | 'blossom' | 'mint' | 'sky';

  interface Props {
    title: string;
    description?: string;
    value?: string;
    muted?: boolean;
    accent?: Accent;
    disabled?: boolean;
    numeric?: boolean;
    onclick?: () => void;
    leading?: Snippet;
    trailing?: Snippet;
  }

  let {
    title,
    description,
    value,
    muted = false,
    accent = 'neutral',
    disabled = false,
    numeric = false,
    onclick,
    leading,
    trailing,
  }: Props = $props();

  const iconWellMap: Record<Accent, string> = {
    neutral: 'bg-subtle text-ink',
    butter: 'bg-butter-soft text-ink',
    blossom: 'bg-blossom-soft text-ink',
    mint: 'bg-mint-soft text-ink',
    sky: 'bg-sky-soft text-ink',
  };
</script>

{#if onclick && !trailing}
  <button
    type="button"
    {disabled}
    {onclick}
    class="pipo-pressable w-full min-h-[58px] px-4 py-3 flex items-center justify-between gap-3 text-left hover:bg-subtle/45 transition-colors disabled:opacity-45 disabled:cursor-not-allowed"
  >
    <div class="flex items-center gap-3 min-w-0">
      {#if leading}
        <span
          class="h-9 w-9 shrink-0 rounded-[12px] flex items-center justify-center {iconWellMap[accent]}"
          aria-hidden="true"
        >
          {@render leading()}
        </span>
      {/if}
      <div class="min-w-0">
        <div class="type-body font-medium text-ink truncate">{title}</div>
        {#if description}
          <div class="type-small text-ink-muted line-clamp-2">{description}</div>
        {/if}
      </div>
    </div>
    <div class="flex items-center gap-2 shrink-0">
      {#if value}
        <span
          class="{numeric ? 'type-numeric' : 'type-small'} truncate max-w-[130px] {muted
            ? 'text-ink-muted/60'
            : 'text-ink-muted'}"
        >
          {value}
        </span>
      {/if}
      <ChevronRight class="w-4 h-4 text-ink-muted/80" strokeWidth={1.75} aria-hidden="true" />
    </div>
  </button>
{:else if onclick && trailing}
  <div class="w-full min-h-[58px] px-4 py-2.5 flex items-center justify-between gap-2">
    <button
      type="button"
      {disabled}
      {onclick}
      class="pipo-pressable flex-1 min-w-0 py-1 flex items-center gap-3 text-left disabled:opacity-45"
    >
      {#if leading}
        <span
          class="h-9 w-9 shrink-0 rounded-[12px] flex items-center justify-center {iconWellMap[accent]}"
          aria-hidden="true"
        >
          {@render leading()}
        </span>
      {/if}
      <div class="min-w-0 flex-1">
        <div class="type-body font-medium text-ink truncate">{title}</div>
        {#if description}
          <div class="type-small text-ink-muted truncate">{description}</div>
        {/if}
      </div>
      <ChevronRight class="w-4 h-4 text-ink-muted/70 shrink-0 mr-1" strokeWidth={1.75} aria-hidden="true" />
    </button>
    <div class="shrink-0 pl-2 border-l border-edge/70">
      {@render trailing()}
    </div>
  </div>
{:else}
  <div class="w-full min-h-[58px] px-4 py-3 flex items-center justify-between gap-3">
    <div class="flex items-center gap-3 min-w-0">
      {#if leading}
        <span
          class="h-9 w-9 shrink-0 rounded-[12px] flex items-center justify-center {iconWellMap[accent]}"
          aria-hidden="true"
        >
          {@render leading()}
        </span>
      {/if}
      <div class="min-w-0">
        <div class="type-body font-medium text-ink">{title}</div>
        {#if description}
          <div class="type-small text-ink-muted">{description}</div>
        {/if}
      </div>
    </div>
    {#if trailing}
      <div class="shrink-0">{@render trailing()}</div>
    {:else if value}
      <span class="{numeric ? 'type-numeric' : 'type-small'} shrink-0 {muted ? 'text-ink-muted/60' : 'text-ink-muted'}">
        {value}
      </span>
    {/if}
  </div>
{/if}

