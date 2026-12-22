<script lang="ts">
  import { getContext, type Snippet } from 'svelte';
  import ChevronRight from 'lucide-svelte/icons/chevron-right';

  type CardTone = 'card' | 'inset' | 'plum' | 'butter' | 'blossom' | 'mint' | 'sky';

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
    card: 'bg-card text-ink shadow-(--pipo-shadow)',
    inset: 'bg-subtle text-ink',
    plum: 'bg-plum text-plum-ink shadow-(--pipo-shadow-lg)',
    butter: 'bg-butter text-[#2B171B]',
    blossom: 'bg-blossom text-[#2B171B]',
    mint: 'bg-mint text-[#2B171B]',
    sky: 'bg-sky text-[#2B171B]',
  };

  let isPlum = $derived(resolvedTone === 'plum');

  let outsideHeading = $derived(!!label && !inSheet && resolvedTone === 'card');

  let isPastel = $derived(
    resolvedTone === 'butter' ||
      resolvedTone === 'blossom' ||
      resolvedTone === 'mint' ||
      resolvedTone === 'sky',
  );
</script>

{#snippet action(onDark: boolean)}
  {#if actionLabel && onaction}
    <button
      type="button"
      onclick={onaction}
      class="pipo-underline-link shrink-0 {onDark ? 'text-plum-ink/80 hover:text-plum-ink' : isPastel ? 'text-[#2B171B]/80 hover:text-[#2B171B]' : ''}"
    >
      <span>{actionLabel}</span>
      <ChevronRight class="w-3.5 h-3.5" strokeWidth={2} aria-hidden="true" />
    </button>
  {/if}
{/snippet}

{#snippet body()}
  <div class="rounded-[28px] {padded ? 'p-5' : ''} {surfaceMap[resolvedTone]} {className}">
    {#if !outsideHeading && (label || actionLabel)}
      <div
        class="flex items-center justify-between gap-3 {padded
          ? title || description
            ? 'mb-1'
            : 'mb-3'
          : 'px-5 pt-4 pb-1'}"
      >
        {#if label}
          <h2 class="type-label {isPlum ? 'text-plum-ink/70' : isPastel ? 'text-[#2B171B]/70' : 'text-ink-muted'}">
            {label}
          </h2>
        {:else}
          <span></span>
        {/if}
        {@render action(isPlum)}
      </div>
    {/if}
    {#if title || description}
      <div class={padded ? 'mb-4' : 'px-5 pb-2'}>
        {#if title}
          <h3 class="type-title {isPlum ? 'text-plum-ink' : isPastel ? 'text-[#2B171B]' : 'text-ink'}">{title}</h3>
        {/if}
        {#if description}
          <p class="type-small mt-0.5 {isPlum ? 'text-plum-ink/70' : isPastel ? 'text-[#2B171B]/75' : 'text-ink-muted'}">
            {description}
          </p>
        {/if}
      </div>
    {/if}
    {@render children()}
  </div>
{/snippet}

<!-- On a page a labelled card gets its title above it, like SettingsGroup, so every
     section reads the same. Inside sheets the label stays inside the card. -->
{#if outsideHeading}
  <section class="space-y-2.5">
    <div class="flex items-center justify-between gap-3 min-h-6">
      <h2 class="type-section text-ink">{label}</h2>
      {@render action(false)}
    </div>
    {@render body()}
  </section>
{:else}
  <section>{@render body()}</section>
{/if}
