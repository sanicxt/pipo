<script lang="ts">
  import Info from 'lucide-svelte/icons/info';
  import AlertCircle from 'lucide-svelte/icons/alert-circle';
  import CheckCircle2 from 'lucide-svelte/icons/check-circle-2';
  import BluetoothOff from 'lucide-svelte/icons/bluetooth-off';

  type Tone = 'offline' | 'info' | 'warning' | 'error' | 'success';

  interface Props {
    tone?: Tone;
    message: string;
    class?: string;
  }

  let { tone = 'offline', message, class: className = '' }: Props = $props();

  const styleMap: Record<Tone, string> = {
    offline: 'bg-subtle text-ink border border-edge',
    info: 'bg-sky-soft text-ink border border-sky/40',
    warning: 'bg-butter-soft text-ink border border-butter/70',
    error: 'bg-err-soft text-err border border-err/25',
    success: 'bg-mint-soft text-ink border border-mint/60',
  };
</script>

<div
  role={tone === 'error' ? 'alert' : 'status'}
  class="flex items-center gap-2.5 rounded-[14px] px-3.5 py-2.5 type-small font-medium {styleMap[tone]} {className}"
>
  {#if tone === 'offline'}
    <BluetoothOff class="w-4 h-4 shrink-0 text-ink-muted" strokeWidth={1.75} aria-hidden="true" />
  {:else if tone === 'error'}
    <AlertCircle class="w-4 h-4 shrink-0" strokeWidth={1.75} aria-hidden="true" />
  {:else if tone === 'success'}
    <CheckCircle2 class="w-4 h-4 shrink-0 text-mint-strong" strokeWidth={1.75} aria-hidden="true" />
  {:else}
    <Info class="w-4 h-4 shrink-0 text-ink-muted" strokeWidth={1.75} aria-hidden="true" />
  {/if}
  <span class="min-w-0 flex-1">{message}</span>
</div>

