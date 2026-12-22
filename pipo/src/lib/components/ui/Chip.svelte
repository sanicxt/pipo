<script lang="ts">
  import type { Snippet } from 'svelte';

  type Tone = 'butter' | 'blossom' | 'mint' | 'sky' | 'neutral';

  interface Props {
    tone?: Tone;
    active?: boolean;
    pressed?: boolean;
    size?: 'sm' | 'md';
    disabled?: boolean;
    onclick?: () => void;
    class?: string;
    children: Snippet;
  }

  let {
    tone = 'butter',
    active = false,
    pressed,
    size = 'md',
    disabled = false,
    onclick,
    class: className = '',
    children,
  }: Props = $props();

  const fillMap: Record<Tone, string> = {
    butter: 'bg-butter text-[#141210] border-transparent font-semibold',
    blossom: 'bg-blossom text-[#141210] border-transparent font-semibold',
    mint: 'bg-mint text-[#141210] border-transparent font-semibold',
    sky: 'bg-sky text-[#141210] border-transparent font-semibold',
    neutral: 'bg-subtle text-ink border-edge font-medium',
  };

  let sizeClass = $derived(
    size === 'sm' ? 'h-7 px-2.5 text-[12px]' : 'h-8 px-3.5 text-[13px]',
  );

  let styleClass = $derived(
    active || !onclick
      ? fillMap[tone]
      : 'bg-card text-ink border-edge font-medium hover:border-ink/35',
  );
</script>

{#if onclick}
  <button
    type="button"
    {disabled}
    aria-pressed={pressed ?? active}
    {onclick}
    class="pipo-pressable shrink-0 {sizeClass} rounded-full border leading-none inline-flex items-center gap-1.5 whitespace-nowrap disabled:opacity-40 disabled:cursor-not-allowed {styleClass} {className}"
  >
    {@render children()}
  </button>
{:else}
  <span
    class="shrink-0 {sizeClass} rounded-full border leading-none inline-flex items-center gap-1.5 whitespace-nowrap {fillMap[tone]} {className}"
  >
    {@render children()}
  </span>
{/if}
