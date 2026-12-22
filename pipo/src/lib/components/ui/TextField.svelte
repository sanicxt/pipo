<script lang="ts">
  interface Props {
    value: string;
    type?: 'text' | 'password';
    placeholder?: string;
    label?: string;
    maxlength?: number;
    disabled?: boolean;
    id?: string;
    oninput?: (value: string) => void;
  }

  let {
    value = $bindable(''),
    type = 'text',
    placeholder = '',
    label,
    maxlength,
    disabled = false,
    id,
    oninput,
  }: Props = $props();
</script>

<div class="space-y-1.5">
  {#if label}
    <label for={id} class="block type-small text-ink-muted">{label}</label>
  {/if}
  <input
    {id}
    {type}
    {placeholder}
    {maxlength}
    {disabled}
    bind:value
    oninput={() => oninput?.(value)}
    class="w-full h-12 rounded-[16px] border border-edge bg-subtle px-3.5 type-body text-ink placeholder:text-ink-muted/60 focus:outline-2 focus:outline-ink disabled:opacity-45"
  />
</div>
