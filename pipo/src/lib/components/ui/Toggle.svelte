<script lang="ts">
  import { Switch as BitsSwitch } from 'bits-ui';
  import { triggerHaptic } from '$lib/platform';

  interface Props {
    checked: boolean;
    disabled?: boolean;
    label: string;
    onchange?: (checked: boolean) => void;
  }

  let { checked = $bindable(false), disabled = false, label, onchange }: Props = $props();

  function handleChange(next: boolean) {
    checked = next;
    void triggerHaptic('selection');
    onchange?.(next);
  }
</script>

<BitsSwitch.Root
  {checked}
  {disabled}
  onCheckedChange={handleChange}
  aria-label={label}
  class="peer inline-flex h-[30px] w-[52px] shrink-0 cursor-pointer items-center rounded-full p-[3px] transition-colors duration-200 focus-visible:outline-2 focus-visible:outline-ink disabled:cursor-not-allowed disabled:opacity-45 {checked
    ? 'bg-mint-strong'
    : 'bg-track'}"
>
  <BitsSwitch.Thumb
    class="pointer-events-none block h-6 w-6 rounded-full bg-white shadow-xs transition-transform duration-300 ease-(--pipo-ease-spring) {checked
      ? 'translate-x-[22px]'
      : 'translate-x-0'}"
  />
</BitsSwitch.Root>
