<script lang="ts">
  import type { Snippet } from 'svelte';
  import ArrowRight from 'lucide-svelte/icons/arrow-right';

  type Accent = 'butter' | 'blossom' | 'mint' | 'sky';

  interface Props {
    variant?: 'primary' | 'secondary' | 'subtle' | 'danger';
    surface?: 'default' | 'pastel';
    accent?: Accent;
    size?: 'sm' | 'md';
    disabled?: boolean;
    type?: 'button' | 'submit';
    arrow?: boolean;
    fullWidth?: boolean;
    class?: string;
    onclick?: () => void;
    children: Snippet;
  }

  let {
    variant = 'primary',
    surface = 'default',
    accent = 'butter',
    size = 'md',
    disabled = false,
    type = 'button',
    arrow = true,
    fullWidth = false,
    class: className = '',
    onclick,
    children,
  }: Props = $props();

  const dotMap: Record<Accent, string> = {
    butter: 'bg-butter text-[#141210]',
    blossom: 'bg-blossom text-[#141210]',
    mint: 'bg-mint text-[#141210]',
    sky: 'bg-sky text-[#141210]',
  };

  let heightClass = $derived(size === 'sm' ? 'min-h-[38px] text-[14px] leading-5' : 'min-h-[50px] text-[15px] leading-5');
</script>

{#if variant === 'primary'}
  <button
    {type}
    {disabled}
    {onclick}
    class="pipo-pressable inline-flex items-center justify-between gap-2.5 rounded-full {surface ===
    'pastel'
      ? 'bg-[#141210] text-[#F5F1EC]'
      : 'bg-ink text-paper'} {heightClass} {size === 'sm'
      ? arrow
        ? 'pl-4 pr-1.5'
        : 'px-4'
      : arrow
        ? 'pl-6 pr-2.5'
        : 'px-6'} font-medium disabled:opacity-40 disabled:cursor-not-allowed {fullWidth
      ? 'w-full'
      : ''} {className}"
  >
    <span class="flex-1 text-center {arrow && size === 'md' ? 'pl-2' : ''}">
      {@render children()}
    </span>
    {#if arrow}
      <span
        class="{size === 'sm' ? 'h-6 w-6' : 'h-7 w-7'} shrink-0 rounded-full flex items-center justify-center {dotMap[accent]}"
        aria-hidden="true"
      >
        <ArrowRight class={size === 'sm' ? 'w-3.5 h-3.5' : 'w-4 h-4'} strokeWidth={2} />
      </span>
    {/if}
  </button>
{:else if variant === 'secondary'}
  <button
    {type}
    {disabled}
    {onclick}
    class="pipo-pressable inline-flex items-center justify-center gap-2 rounded-full border border-edge bg-card text-ink hover:border-ink/40 {size ===
    'sm'
      ? 'min-h-[38px] px-4 text-[14px] leading-5'
      : 'min-h-[46px] px-5 text-[15px] leading-5'} font-medium disabled:opacity-40 disabled:cursor-not-allowed {fullWidth
      ? 'w-full'
      : ''} {className}"
  >
    {@render children()}
  </button>
{:else if variant === 'danger'}
  <button
    {type}
    {disabled}
    {onclick}
    class="pipo-pressable inline-flex items-center justify-center gap-2 rounded-full border border-err/40 bg-err-soft text-err {size ===
    'sm'
      ? 'min-h-[38px] px-4 text-[14px] leading-5'
      : 'min-h-[46px] px-5 text-[15px] leading-5'} font-medium disabled:opacity-40 disabled:cursor-not-allowed {fullWidth
      ? 'w-full'
      : ''} {className}"
  >
    {@render children()}
  </button>
{:else}
  <button
    {type}
    {disabled}
    {onclick}
    class="pipo-pressable inline-flex items-center justify-center gap-2 rounded-full bg-subtle text-ink hover:bg-track {size ===
    'sm'
      ? 'min-h-[38px] px-4 text-[14px] leading-5'
      : 'min-h-[46px] px-5 text-[15px] leading-5'} font-medium disabled:opacity-40 disabled:cursor-not-allowed {fullWidth
      ? 'w-full'
      : ''} {className}"
  >
    {@render children()}
  </button>
{/if}
