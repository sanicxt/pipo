<script lang="ts">
  import type { Snippet } from 'svelte';
  import ChevronRight from 'lucide-svelte/icons/chevron-right';
  import Check from 'lucide-svelte/icons/check';
  import Blob from '$lib/components/Blob.svelte';

  type PastelTone = 'butter' | 'blossom' | 'mint' | 'sky';

  interface Props {
    title: string;
    subtitle?: string;
    tone?: PastelTone;
    blobShape?: 0 | 1 | 2 | 3;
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
    tone = 'butter',
    blobShape = 0,
    expression = 'neutral',
    selected = false,
    compact = false,
    disabled = false,
    onclick,
    badge,
    class: className = '',
  }: Props = $props();

  const bgMap: Record<PastelTone, string> = {
    butter: 'bg-butter',
    blossom: 'bg-blossom',
    mint: 'bg-mint',
    sky: 'bg-sky',
  };
</script>

<button
  type="button"
  {disabled}
  {onclick}
  aria-current={selected ? 'true' : undefined}
  class="pipo-pressable relative w-full {bgMap[tone]} text-[#141210] border border-[#141210]/8 flex flex-col justify-between text-left disabled:opacity-45 disabled:cursor-not-allowed {compact
    ? 'rounded-[16px] p-2.5 min-h-[96px]'
    : 'rounded-[20px] p-4 min-h-[128px]'} {className}"
>
  <div class="flex items-start justify-between gap-1.5 w-full">
    <Blob shape={blobShape} color="rgba(255, 255, 255, 0.8)" {expression} size={compact ? 42 : 52} />
    {#if badge}
      {@render badge()}
    {:else if compact && selected}
      <span
        class="h-6 w-6 shrink-0 rounded-full bg-[#141210] text-butter flex items-center justify-center"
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
          : 'text-[16px] leading-[21px]'} font-semibold text-[#141210] truncate"
      >
        {title}
      </div>
      {#if subtitle && !compact}
        <div class="type-small text-[#141210]/75 line-clamp-2 mt-0.5">{subtitle}</div>
      {/if}
    </div>
    {#if !compact}
      <span
        class="h-7 w-7 shrink-0 rounded-full flex items-center justify-center {selected
          ? 'bg-[#141210] text-butter'
          : 'bg-white/85 text-[#141210]'}"
        aria-hidden="true"
      >
        {#if selected}
          <Check class="w-4 h-4" strokeWidth={2.25} />
        {:else}
          <ChevronRight class="w-4 h-4" strokeWidth={1.75} />
        {/if}
      </span>
    {/if}
  </div>
</button>
