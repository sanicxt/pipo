<script lang="ts">
  import Bluetooth from 'lucide-svelte/icons/bluetooth';
  import BluetoothOff from 'lucide-svelte/icons/bluetooth-off';
  import RefreshCw from 'lucide-svelte/icons/refresh-cw';
  import ShieldAlert from 'lucide-svelte/icons/shield-alert';
  import ChevronRight from 'lucide-svelte/icons/chevron-right';
  import Sheet from '$lib/components/ui/Sheet.svelte';
  import Card from '$lib/components/ui/Card.svelte';
  import SettingsGroup from '$lib/components/ui/SettingsGroup.svelte';
  import PillButton from '$lib/components/ui/PillButton.svelte';
  import StatusBanner from '$lib/components/ui/StatusBanner.svelte';
  import Blob from '$lib/components/Blob.svelte';
  import {
    bleState,
    connectToDevice,
    enableBluetoothAdapter,
    requestBlePermissions,
    startScanning,
    stopScanning,
  } from '$lib/ble.svelte';
  import { isBluetoothUnsupported, isWebBluetoothTransport } from '$lib/ble-transport';
  import { showToast } from '$lib/toast.svelte';

  interface Props {
    open: boolean;
  }

  let { open = $bindable(false) }: Props = $props();
  let hasScanned = $state(false);
  const webBt = isWebBluetoothTransport();
  const btUnsupported = isBluetoothUnsupported();

  $effect(() => {
    if (open) {
      if (!webBt && !btUnsupported) {
        hasScanned = true;
        void startScanning(8000);
      }
    } else {
      void stopScanning();
    }
  });

  function openDemoMode() {
    if (typeof window === 'undefined') return;
    const url = new URL(window.location.href);
    url.searchParams.set('mock', '1');
    window.location.href = url.toString();
  }

  async function handleWebBtPick() {
    hasScanned = true;
    await startScanning(8000);
    if (bleState.scanResults.length > 0 && !bleState.connecting) {
      const dev = bleState.scanResults[0];
      await handleConnect(dev.address, dev.name);
    }
  }

  async function handleConnect(address: string, name: string) {
    const ok = await connectToDevice(address, name);
    if (ok) {
      open = false;
      showToast(`Connected to ${name}`);
    }
  }

  async function handleGrantPermission() {
    const ok = await requestBlePermissions();
    if (ok) {
      await startScanning(8000);
    }
  }

  async function handleTurnOnBluetooth() {
    await enableBluetoothAdapter();
    if (bleState.adapterState === 'On') {
      await startScanning(8000);
    }
  }

  function signalInfo(rssi: number): { bars: 1 | 2 | 3; label: string } {
    if (rssi >= -60) return { bars: 3, label: 'Close' };
    if (rssi >= -75) return { bars: 2, label: 'Near' };
    return { bars: 1, label: 'Far' };
  }
</script>

<Sheet
  bind:open
  title="Find Pipo"
  description="Tap Pipo's head to wake its Bluetooth if it doesn't appear."
>
  {#if btUnsupported}
    <Card tone="butter" class="text-center flex flex-col items-center gap-3 py-6">
      <Blob shape={1} color="#FFFFFF" expression="confused" size={72} />
      <div class="space-y-1">
        <p class="type-body font-medium text-[#141210]">Bluetooth isn't available here</p>
        <p class="type-small text-[#141210]/75">
          Firefox and Safari don't support Web Bluetooth. Open Pipo in Chrome or Edge, or download the Linux or Android app.
        </p>
      </div>
      <PillButton surface="pastel" accent="butter" onclick={openDemoMode}>
        Preview demo mode
      </PillButton>
    </Card>
  {:else if bleState.permissionDenied}
    <Card tone="butter" class="space-y-4">
      <div class="flex items-start gap-3">
        <ShieldAlert class="w-5 h-5 text-[#141210] shrink-0 mt-0.5" strokeWidth={1.75} aria-hidden="true" />
        <div class="space-y-1">
          <p class="type-body font-medium text-[#141210]">Bluetooth permission needed</p>
          <p class="type-small text-[#141210]/75">
            Allow nearby Bluetooth access so we can find Pipo.
          </p>
        </div>
      </div>
      <PillButton fullWidth surface="pastel" accent="butter" onclick={handleGrantPermission}>
        Allow Bluetooth
      </PillButton>
    </Card>
  {:else if bleState.adapterState === 'Off'}
    <Card tone="butter" class="space-y-4">
      <div class="flex items-start gap-3">
        <BluetoothOff class="w-5 h-5 text-err shrink-0 mt-0.5" strokeWidth={1.75} aria-hidden="true" />
        <div class="space-y-1">
          <p class="type-body font-medium text-[#141210]">Bluetooth is off</p>
          <p class="type-small text-[#141210]/75">
            Bluetooth is off. Turn it on to find Pipo.
          </p>
        </div>
      </div>
      <PillButton fullWidth surface="pastel" accent="butter" onclick={handleTurnOnBluetooth}>
        Turn on Bluetooth
      </PillButton>
    </Card>
  {:else if webBt}
    <Card tone="butter" class="text-center flex flex-col items-center gap-3 py-6">
      <Blob shape={0} color="#FFFFFF" expression="happy" size={72} />
      <div class="space-y-1">
        <p class="type-body font-medium text-[#141210]">Connect over Web Bluetooth</p>
        <p class="type-small text-[#141210]/75">
          Your browser will ask you to pick your Pipo from a device list.
        </p>
      </div>
      <PillButton
        surface="pastel"
        accent="butter"
        disabled={bleState.scanning || bleState.connecting}
        onclick={handleWebBtPick}
      >
        {bleState.connecting ? 'Connecting…' : 'Choose Pipo'}
      </PillButton>
    </Card>
  {:else}
    <div class="flex items-center justify-between gap-3 min-h-[38px]">
      <div class="flex items-center gap-2 type-small text-ink-muted">
        {#if bleState.scanning}
          <RefreshCw class="w-4 h-4 animate-spin text-ink" strokeWidth={1.75} aria-hidden="true" />
          <span>Scanning nearby…</span>
        {:else}
          <Bluetooth class="w-4 h-4 text-ink" strokeWidth={1.75} aria-hidden="true" />
          <span>{bleState.scanResults.length} found</span>
        {/if}
      </div>
      {#if !bleState.scanning}
        <PillButton
          variant="secondary"
          size="sm"
          disabled={bleState.connecting}
          onclick={() => startScanning(8000)}
        >
          Rescan
        </PillButton>
      {/if}
    </div>

    {#if bleState.scanResults.length > 0}
      <SettingsGroup label="Nearby" tone="inset">
        {#each bleState.scanResults as dev (dev.address)}
          {@const sig = signalInfo(dev.rssi)}
          <button
            type="button"
            aria-label="{dev.name}, {sig.label} ({dev.rssi} dBm)"
            disabled={bleState.connecting}
            onclick={() => handleConnect(dev.address, dev.name)}
            class="pipo-pressable w-full min-h-[60px] px-4 py-3 flex items-center justify-between gap-3 text-left hover:bg-subtle/80 disabled:opacity-45"
          >
            <div class="flex items-center gap-3 min-w-0">
              <span
                class="h-9 w-9 shrink-0 rounded-[12px] bg-sky-soft text-ink flex items-center justify-center"
                aria-hidden="true"
              >
                <Bluetooth class="w-[18px] h-[18px]" strokeWidth={1.75} />
              </span>
              <div class="min-w-0">
                <div class="type-body font-medium text-ink truncate">{dev.name}</div>
                <div class="type-small text-ink-muted truncate">{dev.address}</div>
              </div>
            </div>
            <div class="flex items-center gap-2.5 shrink-0">
              <div class="flex items-center gap-1.5" aria-hidden="true">
                <span class="inline-flex items-end gap-[2px] h-3.5">
                  <span class="w-[3px] h-1.5 rounded-full {sig.bars >= 1 ? 'bg-ink' : 'bg-track'}"></span>
                  <span class="w-[3px] h-2.5 rounded-full {sig.bars >= 2 ? 'bg-ink' : 'bg-track'}"></span>
                  <span class="w-[3px] h-3.5 rounded-full {sig.bars >= 3 ? 'bg-ink' : 'bg-track'}"></span>
                </span>
                <span class="type-small text-ink-muted">{sig.label}</span>
              </div>
              <ChevronRight class="w-4 h-4 text-ink-muted" strokeWidth={1.75} aria-hidden="true" />
            </div>
          </button>
        {/each}
      </SettingsGroup>
    {:else if !bleState.scanning && hasScanned}
      <Card tone="butter" class="text-center flex flex-col items-center gap-3 py-6">
        <Blob shape={1} color="#FFFFFF" expression="worried" size={72} />
        <p class="type-body text-[#141210]">
          Couldn't reach Pipo. Move closer and try again.
        </p>
        <PillButton surface="pastel" accent="butter" onclick={() => startScanning(8000)}>
          Try again
        </PillButton>
      </Card>
    {/if}

    {#if bleState.lastSavedDevice && !bleState.connected}
      <SettingsGroup label="Last paired" tone="inset">
        <button
          type="button"
          disabled={bleState.connecting}
          onclick={() =>
            handleConnect(bleState.lastSavedDevice!.address, bleState.lastSavedDevice!.name)}
          class="pipo-pressable w-full min-h-[60px] px-4 py-3 flex items-center justify-between gap-3 text-left hover:bg-subtle/80 disabled:opacity-45"
        >
          <div class="min-w-0">
            <div class="type-body font-medium text-ink truncate">{bleState.lastSavedDevice.name}</div>
            <div class="type-small text-ink-muted truncate">{bleState.lastSavedDevice.address}</div>
          </div>
          <span class="rounded-full bg-butter px-3.5 py-1.5 text-[13px] font-semibold text-[#141210]">
            Reconnect
          </span>
        </button>
      </SettingsGroup>
    {/if}
  {/if}

  {#if bleState.connectError && !btUnsupported}
    <StatusBanner tone="error" message={bleState.connectError} />
  {/if}
</Sheet>
