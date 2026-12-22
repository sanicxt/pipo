<script lang="ts">
  import type { Snippet } from 'svelte';
  import ChevronRight from 'lucide-svelte/icons/chevron-right';

  interface Props {
    label?: string;
    actionLabel?: string;
    onaction?: () => void;
    tone?: 'card' | 'inset';
    class?: string;
    children: Snippet;
  }

  let {
    label,
    actionLabel,
    onaction,
    tone = 'card',
    class: className = '',
    children,
  }: Props = $props();
</script>

<section class="space-y-2.5 {className}">
  {#if label || actionLabel}
    <div class="flex items-center justify-between gap-3 min-h-6">
      {#if label}
        <h2 class="type-section text-ink">{label}</h2>
      {:else}
        <span></span>
      {/if}
      {#if actionLabel && onaction}
        <button type="button" onclick={onaction} class="pipo-underline-link shrink-0">
          <span>{actionLabel}</span>
          <ChevronRight class="w-3.5 h-3.5" strokeWidth={2} aria-hidden="true" />
        </button>
      {/if}
    </div>
  {/if}
  <div
    class="rounded-[28px] overflow-hidden divide-y divide-edge/70 {tone === 'inset'
      ? 'bg-subtle'
      : 'bg-card shadow-(--pipo-shadow)'}"
  >
    {@render children()}
  </div>
</section>

