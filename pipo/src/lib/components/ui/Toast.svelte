<script lang="ts">
  import CheckCircle2 from 'lucide-svelte/icons/check-circle-2';
  import AlertCircle from 'lucide-svelte/icons/alert-circle';
  import Info from 'lucide-svelte/icons/info';
  import { fade } from 'svelte/transition';
  import { toastState } from '$lib/toast.svelte';
  import { pop } from '$lib/motion';
</script>

{#if toastState.message}
  <div
    aria-live="polite"
    class="pointer-events-none fixed inset-x-0 bottom-[calc(6.25rem+env(safe-area-inset-bottom))] md:bottom-6 md:inset-x-auto md:right-6 z-50 flex justify-center md:justify-end px-4 md:px-0"
  >
    {#key toastState.id}
    <div
      in:pop
      out:fade|global={{ duration: 160 }}
      class="inline-flex items-center gap-2 rounded-full px-4 py-2.5 type-small font-medium shadow-(--pipo-shadow-lg) border {toastState.tone ===
      'error'
        ? 'bg-err-soft text-err border-err/30'
        : 'bg-ink text-paper border-ink/10'}"
    >
      {#if toastState.tone === 'success'}
        <CheckCircle2 class="w-4 h-4 shrink-0 text-mint-strong" strokeWidth={2.25} aria-hidden="true" />
      {:else if toastState.tone === 'error'}
        <AlertCircle class="w-4 h-4 shrink-0" strokeWidth={2} aria-hidden="true" />
      {:else}
        <Info class="w-4 h-4 shrink-0 text-paper/75" strokeWidth={2} aria-hidden="true" />
      {/if}
      <span>{toastState.message}</span>
    </div>
    {/key}
  </div>
{/if}
