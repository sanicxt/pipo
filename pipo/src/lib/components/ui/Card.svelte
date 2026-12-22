<script lang="ts">
  import { getContext, type Snippet } from 'svelte';
  import ChevronRight from 'lucide-svelte/icons/chevron-right';

  type CardTone = 'card' | 'inset' | 'butter' | 'blossom' | 'mint' | 'sky';

  interface Props {
    label?: string;
    title?: string;
    description?: string;
    actionLabel?: string;
    onaction?: () => void;
    tone?: CardTone;
    padded?: boolean;
    class?: string;
    children: Snippet;
  }

  let {
    label,
    title,
    description,
    actionLabel,
    onaction,
    tone = 'card',
    padded = true,
    class: className = '',
    children,
  }: Props = $props();

  const inSheet = getContext<boolean>('pipo-in-sheet') ?? false;

  let resolvedTone = $derived<CardTone>(tone === 'card' && inSheet ? 'inset' : tone);

  const surfaceMap: Record<CardTone, string> = {
    card: 'bg-card text-ink border border-edge/80 shadow-(--pipo-shadow)',
    inset: 'bg-subtle/70 text-ink border border-edge/80',
    butter: 'bg-butter text-[#141210] border border-[#141210]/8',
    blossom: 'bg-blossom text-[#141210] border border-[#141210]/8',
    mint: 'bg-mint text-[#141210] border border-[#141210]/8',
    sky: 'bg-sky text-[#141210] border border-[#141210]/8',
  };

  let isPastel = $derived(
    resolvedTone === 'butter' ||
      resolvedTone === 'blossom' ||
      resolvedTone === 'mint' ||
      resolvedTone === 'sky',
  );
</script>

<section
  class="rounded-[24px] {padded ? 'p-4 md:p-5' : ''} {surfaceMap[resolvedTone]} {className}"
>
  {#if label || actionLabel}
    <div
      class="flex items-center justify-between gap-3 {padded
        ? title || description
          ? 'mb-1'
          : 'mb-3'
        : 'px-4 pt-4 pb-1'}"
    >
      {#if label}
        <h2 class="type-label {isPastel ? 'text-[#141210]/70' : 'text-ink-muted'}">
          {label}
        </h2>
      {:else}
        <span></span>
      {/if}
      {#if actionLabel && onaction}
        <button
          type="button"
          onclick={onaction}
          class="pipo-underline-link shrink-0 {isPastel ? 'text-[#141210]/80 hover:text-[#141210]' : ''}"
        >
          <span>{actionLabel}</span>
          <ChevronRight class="w-3.5 h-3.5" strokeWidth={2} aria-hidden="true" />
        </button>
      {/if}
    </div>
  {/if}
  {#if title || description}
    <div class="{padded ? 'mb-3' : 'px-4 pb-2'}">
      {#if title}
        <h3 class="type-title {isPastel ? 'text-[#141210]' : 'text-ink'}">{title}</h3>
      {/if}
      {#if description}
        <p class="type-small mt-0.5 {isPastel ? 'text-[#141210]/75' : 'text-ink-muted'}">
          {description}
        </p>
      {/if}
    </div>
  {/if}
  {@render children()}
</section>
