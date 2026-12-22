<script lang="ts">
  import type { Snippet } from 'svelte';

  interface Props {
    label: string;
    disabled?: boolean;
    onclick?: () => void;
    class?: string;
    children: Snippet;
  }

  let { label, disabled = false, onclick, class: className = '', children }: Props = $props();
</script>

<button
  type="button"
  aria-label={label}
  {disabled}
  {onclick}
  class="pipo-pressable h-11 w-11 shrink-0 rounded-full border border-edge bg-card text-ink inline-flex items-center justify-center disabled:opacity-45 disabled:cursor-not-allowed {className}"
>
  {@render children()}
</button>
