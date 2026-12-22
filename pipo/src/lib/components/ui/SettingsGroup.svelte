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

<section class="space-y-1.5 {className}">
  {#if label || actionLabel}
    <div class="flex items-center justify-between gap-3 px-1">
      {#if label}
        <h2 class="type-label text-ink-muted">{label}</h2>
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
    class="rounded-[24px] overflow-hidden divide-y divide-edge/80 border border-edge/80 {tone ===
    'inset'
      ? 'bg-subtle/70'
      : 'bg-card shadow-(--pipo-shadow)'}"
  >
    {@render children()}
  </div>
</section>

