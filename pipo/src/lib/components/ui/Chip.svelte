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
    butter: 'bg-butter text-[#2B171B] border-transparent font-bold',
    blossom: 'bg-blossom text-[#2B171B] border-transparent font-bold',
    mint: 'bg-mint text-[#2B171B] border-transparent font-bold',
    sky: 'bg-sky text-[#2B171B] border-transparent font-bold',
    neutral: 'bg-subtle text-ink border-transparent font-bold',
  };

  let sizeClass = $derived(
    size === 'sm' ? 'h-8 px-3 text-[13px]' : 'h-9 px-4 text-[14px]',
  );

  let styleClass = $derived(
    active || !onclick
      ? fillMap[tone]
      : 'bg-card text-ink border-transparent font-semibold shadow-(--pipo-shadow) hover:bg-subtle',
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
