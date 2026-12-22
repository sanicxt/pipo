<script lang="ts">
  import Slider from './Slider.svelte';

  type AccentColor = 'butter' | 'blossom' | 'mint' | 'sky';

  interface Props {
    label: string;
    description?: string;
    valueText: string;
    value: number;
    min: number;
    max: number;
    step?: number;
    color?: AccentColor;
    disabled?: boolean;
    oninput?: (value: number) => void;
    onchange?: (value: number) => void;
  }

  let {
    label,
    description,
    valueText,
    value = $bindable(0),
    min,
    max,
    step = 1,
    color = 'butter',
    disabled = false,
    oninput,
    onchange,
  }: Props = $props();
</script>

<div class="space-y-1">
  <div class="flex items-baseline justify-between gap-3">
    <div class="min-w-0">
      <span class="type-body font-medium text-ink">{label}</span>
      {#if description}
        <p class="type-small text-ink-muted">{description}</p>
      {/if}
    </div>
    <span class="type-numeric shrink-0 {disabled ? 'text-ink-muted/60' : 'text-ink'}">
      {valueText}
    </span>
  </div>
  <Slider
    {label}
    {color}
    {min}
    {max}
    {step}
    {disabled}
    bind:value
    {oninput}
    {onchange}
  />
</div>

