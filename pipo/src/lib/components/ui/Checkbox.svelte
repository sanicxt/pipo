<script lang="ts">
  import Check from 'lucide-svelte/icons/check';

  interface Props {
    checked: boolean;
    disabled?: boolean;
    label: string;
    description?: string;
    onchange?: (checked: boolean) => void;
  }

  let {
    checked = $bindable(false),
    disabled = false,
    label,
    description,
    onchange,
  }: Props = $props();

  function toggle() {
    if (disabled) return;
    checked = !checked;
    onchange?.(checked);
  }
</script>

<button
  type="button"
  role="checkbox"
  aria-checked={checked}
  {disabled}
  onclick={toggle}
  class="pipo-pressable flex items-center gap-3 text-left min-h-[44px] py-1.5 disabled:opacity-45 disabled:cursor-not-allowed"
>
  <span
    class="h-5 w-5 shrink-0 rounded-[6px] border-[1.5px] border-ink flex items-center justify-center transition-colors {checked
      ? 'bg-ink text-paper'
      : 'bg-transparent text-transparent'}"
    aria-hidden="true"
  >
    <Check class="w-3.5 h-3.5" strokeWidth={2.5} />
  </span>
  <span class="min-w-0">
    <span class="block type-body text-ink">{label}</span>
    {#if description}
      <span class="block type-small text-ink-muted">{description}</span>
    {/if}
  </span>
</button>
