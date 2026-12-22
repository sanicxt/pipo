<script lang="ts">
  import ChevronDown from 'lucide-svelte/icons/chevron-down';

  interface Option {
    value: string | number;
    label: string;
  }

  interface Props {
    value: string | number;
    options: Option[];
    label?: string;
    disabled?: boolean;
    id?: string;
    onchange?: (value: string) => void;
  }

  let {
    value = $bindable(),
    options,
    label,
    disabled = false,
    id,
    onchange,
  }: Props = $props();
</script>

<div class="space-y-1.5">
  {#if label}
    <label for={id} class="block type-small text-ink-muted">{label}</label>
  {/if}
  <div class="relative">
    <select
      {id}
      {disabled}
      value={String(value)}
      onchange={(e) => {
        const raw = e.currentTarget.value;
        value = typeof value === 'number' ? Number(raw) : raw;
        onchange?.(raw);
      }}
      class="w-full h-12 appearance-none rounded-[16px] border border-edge bg-subtle pl-3.5 pr-10 type-body text-ink focus:outline-2 focus:outline-ink disabled:opacity-45"
    >
      {#each options as opt (opt.value)}
        <option value={String(opt.value)}>{opt.label}</option>
      {/each}
    </select>
    <ChevronDown
      class="pointer-events-none absolute right-3.5 top-1/2 -translate-y-1/2 w-4 h-4 text-ink-muted"
      strokeWidth={2.2}
      aria-hidden="true"
    />
  </div>
</div>
