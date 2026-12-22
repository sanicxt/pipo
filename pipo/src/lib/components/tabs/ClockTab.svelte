<script lang="ts">
  import { onMount } from 'svelte';
  import Check from 'lucide-svelte/icons/check';
  import Clock from 'lucide-svelte/icons/clock';
  import Moon from 'lucide-svelte/icons/moon';
  import Card from '$lib/components/ui/Card.svelte';
  import SettingsGroup from '$lib/components/ui/SettingsGroup.svelte';
  import SettingsRow from '$lib/components/ui/SettingsRow.svelte';
  import SegmentedControl from '$lib/components/ui/SegmentedControl.svelte';
  import PillButton from '$lib/components/ui/PillButton.svelte';
  import Toggle from '$lib/components/ui/Toggle.svelte';
  import {
    bleState,
    sendCommand,
    setClockEnabled,
    setClock24Hour,
    setSettingsSt,
  } from '$lib/ble.svelte';
  import { isMobilePlatform } from '$lib/platform';
  import { showToast } from '$lib/toast.svelte';

  let now = $state(new Date());
  let syncing = $state(false);
  let sleeping = $state(false);
  let isMobile = $derived(isMobilePlatform());

  // One control for one number: the presets are the whole auto-sleep setting.
  // A value set elsewhere (e.g. the old 0-120 slider) gets its own option.
  const basePresets = [0, 5, 15, 30, 60];
  let sleepPresets = $derived(
    (basePresets.includes(bleState.settings.st)
      ? basePresets
      : [...basePresets, bleState.settings.st].sort((a, b) => a - b)
    ).map((value) => ({ value, label: value === 0 ? 'Off' : `${value} min` })),
  );

  let canDeepSleep = $derived.by(() => {
    const props = bleState.hardware.props;
    if (!props) return true;
    return props.touch_pin >= 0 && props.power_rail_pin >= 0;
  });

  function pad2(v: number): string {
    return String(v).padStart(2, '0');
  }

  function formatTime(date: Date, use24: boolean): { time: string; period: string } {
    let hh = date.getHours();
    const mm = date.getMinutes();
    let period = '';
    if (!use24) {
      period = hh >= 12 ? 'PM' : 'AM';
      hh = hh % 12 || 12;
    }
    return {
      time: `${use24 ? pad2(hh) : hh}:${pad2(mm)}`,
      period,
    };
  }

  function formatDeviceClock(totalSec: number, use24: boolean): string {
    const sec = ((totalSec % 86400) + 86400) % 86400;
    let hh = Math.floor(sec / 3600);
    const mm = Math.floor((sec % 3600) / 60);
    let period = '';
    if (!use24) {
      period = hh >= 12 ? ' PM' : ' AM';
      hh = hh % 12 || 12;
    }
    return `${use24 ? pad2(hh) : hh}:${pad2(mm)}${period}`;
  }

  let driftMinutes = $derived.by(() => {
    if (!bleState.connected) return null;
    const localSec = now.getHours() * 3600 + now.getMinutes() * 60 + now.getSeconds();
    const devSec = ((bleState.clockSeconds % 86400) + 86400) % 86400;
    let diff = Math.abs(localSec - devSec);
    if (diff > 43200) diff = 86400 - diff;
    return Math.round(diff / 60);
  });

  async function toggleClock(next: boolean) {
    setClockEnabled(next);
    if (bleState.connected) {
      await sendCommand(next ? 'clock:on' : 'clock:off');
      showToast(next ? 'Clock shown on OLED' : 'Clock hidden', 'info');
    }
  }

  async function setFormat(use24: boolean) {
    setClock24Hour(use24);
    if (bleState.connected) {
      await sendCommand(`clock:fmt=${use24 ? '24' : '12'}`);
      showToast(use24 ? '24-hour format' : '12-hour format', 'info');
    }
  }

  async function setSleepPreset(minutes: number) {
    setSettingsSt(minutes);
    if (bleState.connected) {
      await sendCommand(`set:st=${minutes}`);
      showToast(minutes === 0 ? 'Sleep timer off' : `Sleep after ${minutes} min`, 'info');
    }
  }

  async function sleepNow() {
    if (!bleState.connected || sleeping) return;
    if (!canDeepSleep) {
      showToast('Deep sleep needs a touch pin and power rail', 'error');
      return;
    }
    sleeping = true;
    try {
      await sendCommand('sleep:now');
      await new Promise((r) => setTimeout(r, 120));
      if (bleState.lastStatus === 'sleep:unavailable') {
        showToast('Deep sleep is unavailable on this board', 'error');
      } else {
        showToast('Pipo is going to sleep', 'info');
      }
    } finally {
      sleeping = false;
    }
  }

  async function syncNow() {
    if (!bleState.connected) return;
    syncing = true;
    try {
      await sendCommand(`clock:sync=${Date.now()},${new Date().getTimezoneOffset()}`);
      showToast('Clock synced');
    } finally {
      syncing = false;
    }
  }

  onMount(() => {
    const id = setInterval(() => {
      now = new Date();
    }, 1000);
    return () => clearInterval(id);
  });

  let formatted = $derived(formatTime(now, bleState.clock24Hour));
  let seconds = $derived(pad2(now.getSeconds()));
  let formatValue = $derived(bleState.clock24Hour ? '24' : '12');
</script>

<div class="space-y-6">
  <Card tone="plum" class="space-y-5">
    <div class="flex items-start justify-between gap-3">
      <div>
        <div class="flex items-baseline gap-1">
          <span class="type-numeric-xl text-plum-ink">{formatted.time}</span>
          <span class="type-numeric text-plum-ink/45">:{seconds}</span>
          {#if formatted.period}
            <span class="type-numeric text-plum-ink/70 ml-1">{formatted.period}</span>
          {/if}
        </div>
        <p class="type-small text-plum-ink/70 mt-1">
          {#if bleState.connected}
            {isMobile ? 'This phone' : 'This device'} {formatted.time}{formatted.period ? ` ${formatted.period}` : ''} · Pipo {formatDeviceClock(bleState.clockSeconds, bleState.clock24Hour)}
          {:else}
            Disconnected · Connect to sync Pipo's clock
          {/if}
        </p>
      </div>

      {#if driftMinutes !== null}
        <span class="inline-flex items-center gap-1 rounded-full px-3 py-1.5 text-[12px] font-bold shrink-0 {driftMinutes <= 1
          ? 'bg-lime text-lime-ink'
          : 'bg-butter text-[#2B171B]'}">
          {#if driftMinutes <= 1}
            <Check class="w-3.5 h-3.5" strokeWidth={2.5} aria-hidden="true" />
            <span>In sync</span>
          {:else}
            <Clock class="w-3.5 h-3.5" strokeWidth={2.25} aria-hidden="true" />
            <span>{driftMinutes} min off</span>
          {/if}
        </span>
      {/if}
    </div>

    <PillButton
      fullWidth
      disabled={!bleState.connected || syncing}
      onclick={syncNow}
    >
      {syncing ? 'Syncing…' : 'Sync now'}
    </PillButton>
  </Card>

  <SettingsGroup label="Display">
    <SettingsRow
      title="Show clock on OLED"
      description="Display time while Pipo rests"
    >
      {#snippet trailing()}
        <Toggle
          checked={bleState.clockEnabled}
          disabled={!bleState.connected}
          label="Show clock on OLED"
          onchange={toggleClock}
        />
      {/snippet}
    </SettingsRow>

    <div class="px-5 py-4 space-y-3">
      <div class="type-body font-bold text-ink">Time format</div>
      <SegmentedControl
        label="Time format"
        accent="mint"
        value={formatValue}
        disabled={!bleState.connected}
        options={[
          { value: '12', label: '12-hour' },
          { value: '24', label: '24-hour' },
        ]}
        onchange={(next) => void setFormat(next === '24')}
      />
    </div>
  </SettingsGroup>

  <Card label="Sleep" class="space-y-4">
    <div class="space-y-3">
      <div class="min-w-0">
        <div class="type-body font-bold text-ink">Auto-sleep</div>
        <div class="type-small text-ink-muted">
          Deep sleep after this long without activity, to save battery. Tap Pipo's head to wake.
        </div>
      </div>

      <SegmentedControl
        label="Auto-sleep after"
        accent="mint"
        size="sm"
        value={bleState.settings.st}
        options={sleepPresets}
        disabled={!bleState.connected || !canDeepSleep}
        onchange={(v) => void setSleepPreset(Number(v))}
      />
    </div>

    <div>
      <PillButton
        variant="subtle"
        fullWidth
        disabled={!bleState.connected || sleeping || !canDeepSleep}
        onclick={() => void sleepNow()}
      >
        <Moon class="w-4 h-4" strokeWidth={2.2} aria-hidden="true" />
        <span>{sleeping ? 'Putting Pipo to sleep…' : 'Sleep now'}</span>
      </PillButton>
      {#if bleState.connected && !canDeepSleep}
        <p class="type-small text-ink-muted mt-2">
          Deep sleep requires a touch wake pin and switched power rail on this board.
        </p>
      {/if}
    </div>
  </Card>
</div>
