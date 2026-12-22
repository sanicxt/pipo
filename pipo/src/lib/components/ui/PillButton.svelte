<script lang="ts">
  import type { Snippet } from 'svelte';
  import ArrowRight from 'lucide-svelte/icons/arrow-right';

  type Accent = 'butter' | 'blossom' | 'mint' | 'sky';

  interface Props {
    variant?: 'primary' | 'secondary' | 'subtle' | 'danger';
    // 'pastel': the button sits on a light accent card, where lime would
    // wash out, so the primary turns plum instead.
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
    butter: 'bg-butter text-[#2B171B]',
    blossom: 'bg-blossom text-[#2B171B]',
    mint: 'bg-mint text-[#2B171B]',
    sky: 'bg-sky text-[#2B171B]',
  };

  let sizeClass = $derived(
    size === 'sm' ? 'min-h-[38px] text-[14px] leading-5' : 'min-h-[52px] text-[16px] leading-5',
  );
  let padClass = $derived(size === 'sm' ? 'px-4' : 'px-6');
  let widthClass = $derived(fullWidth ? 'w-full' : '');
  const base =
    'pipo-pressable inline-flex items-center gap-2 rounded-full font-bold disabled:opacity-40 disabled:cursor-not-allowed';

  let primaryFill = $derived(
    surface === 'pastel' ? 'bg-[#2B171B] text-[#FBF4EC]' : 'bg-lime text-lime-ink',
  );
  let primaryDot = $derived(
    surface === 'pastel' ? dotMap[accent] : 'bg-[#2B171B] text-lime',
  );
</script>

{#if variant === 'primary'}
  <button
    {type}
    {disabled}
    {onclick}
    class="{base} justify-between {primaryFill} {sizeClass} {arrow
      ? size === 'sm'
        ? 'pl-4 pr-1.5'
        : 'pl-6 pr-2.5'
      : `${padClass} justify-center`} {widthClass} {className}"
  >
    <span class="flex-1 text-center {arrow && size === 'md' ? 'pl-2' : ''}">
      {@render children()}
    </span>
    {#if arrow}
      <span
        class="{size === 'sm' ? 'h-6 w-6' : 'h-8 w-8'} shrink-0 rounded-full flex items-center justify-center {primaryDot}"
        aria-hidden="true"
      >
        <ArrowRight class={size === 'sm' ? 'w-3.5 h-3.5' : 'w-4 h-4'} strokeWidth={2.25} />
      </span>
    {/if}
  </button>
{:else if variant === 'secondary'}
  <button
    {type}
    {disabled}
    {onclick}
    class="{base} justify-center bg-card text-ink shadow-(--pipo-shadow) hover:bg-subtle {sizeClass} {padClass} {widthClass} {className}"
  >
    {@render children()}
  </button>
{:else if variant === 'danger'}
  <button
    {type}
    {disabled}
    {onclick}
    class="{base} justify-center bg-err-soft text-err {sizeClass} {padClass} {widthClass} {className}"
  >
    {@render children()}
  </button>
{:else}
  <button
    {type}
    {disabled}
    {onclick}
    class="{base} justify-center bg-subtle text-ink hover:bg-track {sizeClass} {padClass} {widthClass} {className}"
  >
    {@render children()}
  </button>
{/if}
