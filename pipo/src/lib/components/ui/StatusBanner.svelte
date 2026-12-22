<script lang="ts">
  import Info from 'lucide-svelte/icons/info';
  import AlertCircle from 'lucide-svelte/icons/alert-circle';
  import CheckCircle2 from 'lucide-svelte/icons/check-circle-2';
  import BluetoothOff from 'lucide-svelte/icons/bluetooth-off';

  type Tone = 'offline' | 'info' | 'warning' | 'error' | 'success';
  type Surface = 'default' | 'pastel';

  interface Props {
    tone?: Tone;
    surface?: Surface;
    message: string;
    class?: string;
  }

  let { tone = 'offline', surface = 'default', message, class: className = '' }: Props = $props();

  const defaultStyleMap: Record<Tone, string> = {
    offline: 'bg-subtle text-ink border border-edge',
    info: 'bg-sky-soft text-ink border border-sky/40',
    warning: 'bg-butter-soft text-ink border border-butter/70',
    error: 'bg-err-soft text-err border border-err/25',
    success: 'bg-mint-soft text-ink border border-mint/60',
  };

  const pastelStyleMap: Record<Tone, string> = {
    offline: 'bg-[#141210]/8 text-[#141210] border border-[#141210]/15',
    info: 'bg-[#141210]/8 text-[#141210] border border-[#141210]/15',
    warning: 'bg-[#141210]/10 text-[#141210] border border-[#141210]/18',
    error: 'bg-[#FDECEC] text-[#A62328] border border-[#D93D42]/30',
    success: 'bg-[#DCF2E9] text-[#14533C] border border-[#37A879]/35',
  };

  let resolvedStyle = $derived(
    surface === 'pastel' ? pastelStyleMap[tone] : defaultStyleMap[tone],
  );
  let iconClass = $derived(
    surface === 'pastel'
      ? tone === 'error'
        ? 'text-[#A62328]'
        : tone === 'success'
          ? 'text-[#1E7A56]'
          : 'text-[#141210]/80'
      : tone === 'error'
        ? ''
        : tone === 'success'
          ? 'text-mint-strong'
          : 'text-ink-muted',
  );
</script>

<div
  role={tone === 'error' ? 'alert' : 'status'}
  class="flex items-start gap-2.5 rounded-[14px] px-3.5 py-2.5 type-small font-medium {resolvedStyle} {className}"
>
  {#if tone === 'offline'}
    <BluetoothOff class="w-4 h-4 shrink-0 mt-0.5 {iconClass}" strokeWidth={1.75} aria-hidden="true" />
  {:else if tone === 'error'}
    <AlertCircle class="w-4 h-4 shrink-0 mt-0.5 {iconClass}" strokeWidth={1.75} aria-hidden="true" />
  {:else if tone === 'success'}
    <CheckCircle2 class="w-4 h-4 shrink-0 mt-0.5 {iconClass}" strokeWidth={1.75} aria-hidden="true" />
  {:else}
    <Info class="w-4 h-4 shrink-0 mt-0.5 {iconClass}" strokeWidth={1.75} aria-hidden="true" />
  {/if}
  <span class="min-w-0 flex-1">{message}</span>
</div>
