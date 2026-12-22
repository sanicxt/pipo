<script lang="ts">
  import FileCode from 'lucide-svelte/icons/file-code';
  import CheckCircle2 from 'lucide-svelte/icons/check-circle-2';
  import AlertCircle from 'lucide-svelte/icons/alert-circle';
  import Sheet from '$lib/components/ui/Sheet.svelte';
  import Card from '$lib/components/ui/Card.svelte';
  import PillButton from '$lib/components/ui/PillButton.svelte';
  import StatusBanner from '$lib/components/ui/StatusBanner.svelte';
  import { bleState, logActivity, sendOTA } from '$lib/ble.svelte';
  import { isTauriRuntime } from '$lib/platform';
  import { showToast } from '$lib/toast.svelte';

  interface Props {
    open: boolean;
  }

  let { open = $bindable(false) }: Props = $props();

  let fileInput: HTMLInputElement | undefined = $state();
  let selectedName = $state('');
  let selectedBytes: ArrayBuffer | null = $state(null);
  let progress = $state(0);
  let statusMsg = $state('');
  let done = $state(false);
  let failed = $state(false);

  async function pickFirmware() {
    if (bleState.otaRunning) return;
    if (isTauriRuntime()) {
      try {
        const { open: openDialog } = await import('@tauri-apps/plugin-dialog');
        const { readFile } = await import('@tauri-apps/plugin-fs');
        const chosen = await openDialog({
          multiple: false,
          directory: false,
          filters: [{ name: 'Firmware binary', extensions: ['bin'] }],
        });
        if (!chosen || Array.isArray(chosen)) return;
        const bytes = await readFile(chosen);
        const copy = new Uint8Array(bytes.byteLength);
        copy.set(bytes);
        selectedBytes = copy.buffer;
        selectedName = chosen.split(/[\\/]/).pop() || 'firmware.bin';
        progress = 0;
        statusMsg = `Ready: ${selectedName} (${(copy.byteLength / 1024).toFixed(1)} KB)`;
        done = false;
        failed = false;
      } catch (err: unknown) {
        statusMsg = err instanceof Error ? err.message : 'Could not read firmware file';
        failed = true;
      }
      return;
    }
    fileInput?.click();
  }

  async function onBrowserFileChange(e: Event) {
    const f = (e.target as HTMLInputElement).files?.[0] ?? null;
    if (!f) return;
    selectedBytes = await f.arrayBuffer();
    selectedName = f.name;
    progress = 0;
    statusMsg = `Ready: ${f.name} (${(f.size / 1024).toFixed(1)} KB)`;
    done = false;
    failed = false;
  }

  async function startUpdate() {
    if (!selectedBytes || bleState.otaRunning) return;
    done = false;
    failed = false;
    progress = 0;
    statusMsg = 'Starting update…';

    const ok = await sendOTA(selectedBytes, (pct, msg) => {
      progress = pct;
      statusMsg = msg;
    });

    done = ok;
    failed = !ok;
    if (ok) {
      logActivity('Firmware updated', 'device');
      showToast('Firmware updated');
    }
  }
</script>

<Sheet
  bind:open
  title="Firmware update"
  description="Flash a new build over Bluetooth. Keep this window open until Pipo reboots."
  dismissible={!bleState.otaRunning}
  offlineNotice={!bleState.connected}
>
  <input
    bind:this={fileInput}
    type="file"
    accept=".bin"
    class="hidden"
    onchange={onBrowserFileChange}
  />

  <button
    type="button"
    onclick={pickFirmware}
    disabled={!bleState.connected || bleState.otaRunning}
    class="pipo-pressable w-full rounded-[20px] border border-dashed border-sky/60 bg-sky-soft p-6 flex flex-col items-center justify-center gap-2 text-center disabled:opacity-45"
  >
    <FileCode class="w-7 h-7 text-ink" strokeWidth={1.5} aria-hidden="true" />
    <span class="type-body font-medium text-ink">
      {selectedName || 'Choose firmware (.bin)'}
    </span>
    <span class="type-small text-ink-muted">
      Select <code class="font-mono text-xs">build/leor_idf.bin</code> from ESP-IDF output
    </span>
  </button>

  {#if bleState.otaRunning || done || failed || statusMsg}
    <Card class="space-y-3">
      {#if bleState.otaRunning || done || failed}
        <div class="h-2 w-full overflow-hidden rounded-full bg-track">
          <div
            class="h-full transition-all duration-200 {done
              ? 'bg-mint-strong'
              : failed
                ? 'bg-err'
                : 'bg-sky'}"
            style="width: {progress}%"
          ></div>
        </div>
      {/if}
      <div class="flex items-center justify-between gap-3 type-small">
        <span class="flex items-center gap-2 text-ink">
          {#if done}
            <CheckCircle2 class="w-4 h-4 text-mint-strong shrink-0" strokeWidth={1.75} aria-hidden="true" />
          {:else if failed}
            <AlertCircle class="w-4 h-4 text-err shrink-0" strokeWidth={1.75} aria-hidden="true" />
          {/if}
          <span>{statusMsg}</span>
        </span>
        {#if bleState.otaRunning || done}
          <span class="type-numeric text-ink-muted">{progress}%</span>
        {/if}
      </div>
    </Card>
  {/if}

  <PillButton
    fullWidth
    accent="sky"
    disabled={!selectedBytes || !bleState.connected || !bleState.otaAvailable || bleState.otaRunning}
    onclick={startUpdate}
  >
    {#if bleState.otaRunning}
      Pipo is updating…
    {:else if done}
      Firmware updated
    {:else}
      Update firmware
    {/if}
  </PillButton>

  {#if bleState.connected && !bleState.otaAvailable}
    <StatusBanner tone="error" message="OTA service is unavailable on this firmware." />
  {/if}
</Sheet>
