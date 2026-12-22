<script lang="ts">
  import RefreshCw from 'lucide-svelte/icons/refresh-cw';
  import Eye from 'lucide-svelte/icons/eye';
  import EyeOff from 'lucide-svelte/icons/eye-off';
  import Monitor from 'lucide-svelte/icons/monitor';
  import Bell from 'lucide-svelte/icons/bell';
  import Bluetooth from 'lucide-svelte/icons/bluetooth';
  import Wifi from 'lucide-svelte/icons/wifi';
  import Download from 'lucide-svelte/icons/download';
  import CheckCircle2 from 'lucide-svelte/icons/check-circle-2';
  import MinusCircle from 'lucide-svelte/icons/minus-circle';
  import AlertCircle from 'lucide-svelte/icons/alert-circle';
  import BatteryCharging from 'lucide-svelte/icons/battery-charging';
  import OledMirror from '$lib/components/OledMirror.svelte';
  import Card from '$lib/components/ui/Card.svelte';
  import SettingsGroup from '$lib/components/ui/SettingsGroup.svelte';
  import SettingsRow from '$lib/components/ui/SettingsRow.svelte';
  import SegmentedControl from '$lib/components/ui/SegmentedControl.svelte';
  import SliderRow from '$lib/components/ui/SliderRow.svelte';
  import Chip from '$lib/components/ui/Chip.svelte';
  import Toggle from '$lib/components/ui/Toggle.svelte';
  import TextField from '$lib/components/ui/TextField.svelte';
  import PillButton from '$lib/components/ui/PillButton.svelte';
  import Sheet from '$lib/components/ui/Sheet.svelte';
  import StatusBanner from '$lib/components/ui/StatusBanner.svelte';
  import Blob from '$lib/components/Blob.svelte';
  import OtaSheet from '$lib/components/OtaSheet.svelte';
  import {
    bleState,
    sendCommand,
    setBleWindowMs,
    setSettingsEw,
    setSettingsEh,
    setSettingsEs,
    setSettingsEr,
    setSettingsMw,
    setSettingsBi,
    setSettingsGs,
    setSettingsOs,
    setSettingsSs,
    setSettingsTd,
    setSettingsTr,
    setSettingsDp,
    setSettingsEe,
    setSettingsCt,
    setSettingsNd,
    setWifiMode,
    saveWifiCredentials,
    sendWifiScan,
    fetchWifiCredentials,
  } from '$lib/ble.svelte';
  import type { ThemePreference } from '$lib/store';
  import { showToast } from '$lib/toast.svelte';
  import {
    hasAndroidNotificationBridge,
    openNotificationAccessSettings,
  } from '$lib/platform';
  import {
    notifState,
    refreshNotificationAccess,
    updateNotificationPref,
    sendTestMessage,
    sendTestCall,
    sendDismissCall,
  } from '$lib/notifications.svelte';

  interface Props {
    themePref: ThemePreference;
    onThemeChange: (pref: ThemePreference) => void;
  }

  let { themePref, onThemeChange }: Props = $props();

  let otaOpen = $state(false);
  let eyeSheetOpen = $state(false);
  let powerSheetOpen = $state(false);
  let wifiSheetOpen = $state(false);
  let displaySheetOpen = $state(false);
  let notifSheetOpen = $state(false);

  const eyePresets = [
    { name: 'Cute', ew: 30, eh: 35, es: 12, er: 15, mw: 18, bi: 4, gs: 5, os: 12, ss: 8 },
    { name: 'Sleepy', ew: 40, eh: 25, es: 8, er: 20, mw: 15, bi: 8, gs: 3, os: 6, ss: 4 },
    { name: 'Energetic', ew: 36, eh: 40, es: 10, er: 8, mw: 22, bi: 2, gs: 12, os: 18, ss: 14 },
    { name: 'Robotic', ew: 32, eh: 32, es: 14, er: 2, mw: 20, bi: 5, gs: 8, os: 15, ss: 10 },
  ];

  function matchesPreset(p: (typeof eyePresets)[0]): boolean {
    const s = bleState.settings;
    return (
      s.ew === p.ew &&
      s.eh === p.eh &&
      s.es === p.es &&
      s.er === p.er &&
      s.mw === p.mw
    );
  }

  async function applyEyePreset(p: (typeof eyePresets)[0]) {
    if (!bleState.connected) return;
    setSettingsEw(p.ew);
    setSettingsEh(p.eh);
    setSettingsEs(p.es);
    setSettingsEr(p.er);
    setSettingsMw(p.mw);
    setSettingsBi(p.bi);
    setSettingsGs(p.gs);
    setSettingsOs(p.os);
    setSettingsSs(p.ss);
    await sendCommand(`set:ew=${p.ew}`);
    await sendCommand(`set:eh=${p.eh}`);
    await sendCommand(`set:es=${p.es}`);
    await sendCommand(`set:er=${p.er}`);
    await sendCommand(`set:mw=${p.mw}`);
    await sendCommand(`set:bi=${p.bi}`);
    await sendCommand(`set:gs=${p.gs}`);
    await sendCommand(`set:os=${p.os}`);
    await sendCommand(`set:ss=${p.ss}`);
    showToast(`${p.name} eyes applied`);
  }

  async function resetEyeDefaults() {
    if (!bleState.connected) return;
    setSettingsEw(36);
    setSettingsEh(36);
    setSettingsEs(10);
    setSettingsEr(12);
    setSettingsMw(20);
    setSettingsBi(3);
    setSettingsGs(6);
    setSettingsOs(12);
    setSettingsSs(10);
    setSettingsTr(0);
    setSettingsDp(60);
    setSettingsEe(1);
    await sendCommand('reset');
    await sendCommand('set:ew=36,eh=36,es=10,er=12,mw=20,bi=3,gs=6,os=12,ss=10,tr=0,dp=60,ee=1');
    showToast('Eye shape reset', 'info');
  }

  let deviceName = $state('');
  let nameInitialized = false;
  let deviceNameSaving = $state(false);
  let rebooting = $state(false);
  let sleeping = $state(false);

  $effect(() => {
    if (bleState.connected && !nameInitialized) {
      void sendCommand('ble:name');
    }
    if (!bleState.connected) {
      nameInitialized = false;
    }
  });

  $effect(() => {
    if (bleState.bleDeviceName && !nameInitialized) {
      deviceName = bleState.bleDeviceName;
      nameInitialized = true;
    }
  });

  async function saveDeviceName() {
    if (!deviceName.trim() || !bleState.connected) return;
    deviceNameSaving = true;
    await sendCommand(`ble:name=${deviceName.trim()}`);
    bleState.bleDeviceName = deviceName.trim();
    deviceNameSaving = false;
    showToast('Device name saved');
  }

  async function sleepDevice() {
    if (!bleState.connected || sleeping) return;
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

  async function rebootDevice() {
    if (!bleState.connected) return;
    rebooting = true;
    await sendCommand('restart');
    showToast('Rebooting Pipo…', 'info');
    setTimeout(() => (rebooting = false), 3000);
  }

  let selectedSsid = $state('');
  let passInput = $state('');
  let showPass = $state(false);
  let wifiScanning = $state(false);
  let wifiSaving = $state(false);

  async function scanWifi() {
    wifiScanning = true;
    await sendWifiScan();
    setTimeout(() => (wifiScanning = false), 3000);
  }

  async function saveWifi() {
    if (!selectedSsid) return;
    wifiSaving = true;
    await saveWifiCredentials(selectedSsid, passInput);
    wifiSaving = false;
    showToast('WiFi saved');
  }

  async function revealPass() {
    showPass = !showPass;
    if (showPass) {
      await fetchWifiCredentials();
      setTimeout(() => {
        passInput = bleState.wifi.pass;
      }, 450);
    }
  }

  const transitionOptions = [
    { value: 0, label: 'Auto' },
    { value: 1, label: 'Morph' },
    { value: 2, label: 'Slide' },
    { value: 3, label: 'Turn' },
    { value: 4, label: 'Wipe' },
  ];

  const wifiModeDescriptions: Record<number, string> = {
    0: 'Keep the WiFi radio turned off.',
    1: 'Connect briefly to sync time over NTP.',
  };

  const hwItems = [
    { key: 'display', label: 'Display' },
    { key: 'gyro', label: 'Gyro' },
    { key: 'buzzer', label: 'Buzzer' },
    { key: 'touch', label: 'Touch' },
    { key: 'power', label: 'Power' },
    { key: 'battery', label: 'Battery' },
  ] as const;

  let boardProps = $derived(bleState.hardware.props);

  let batterySummary = $derived.by(() => {
    if (!bleState.connected) return 'Disconnected';
    if (!bleState.battery.on) return 'USB powered';
    if (bleState.battery.pct < 0) return 'No cell detected';
    return `${bleState.battery.pct}% · ${(bleState.battery.mv / 1000).toFixed(2)} V`;
  });

  let batteryWear = $derived.by(() => {
    if (!bleState.connected || !bleState.battery.on || bleState.battery.health < 0) return null;
    const h = bleState.battery.health;
    const c = bleState.battery.cycles;
    const badge =
      bleState.battery.cal === 0
        ? 'Learning'
        : h >= 80
          ? 'Good'
          : h >= 60
            ? 'Fair'
            : 'Worn';
    const badgeClass =
      bleState.battery.cal === 0
        ? 'bg-butter-soft text-ink border-butter/70'
        : h >= 80
          ? 'bg-mint-soft text-ink border-mint/60'
          : h >= 60
            ? 'bg-butter-soft text-ink border-butter/70'
            : 'bg-err-soft text-err border-err/25';
    return {
      health: h,
      cycles: c,
      summary: `${h}% health · ${c} ${c === 1 ? 'cycle' : 'cycles'}`,
      badge,
      badgeClass,
    };
  });

  async function refreshBattery() {
    if (!bleState.connected) return;
    await sendCommand('bat');
  }

  async function testDisplay() {
    if (!bleState.connected) return;
    await sendCommand('display:test');
    showToast('Display test sent');
  }

  function formatPin(pin: number): string {
    return pin < 0 ? 'None' : `GPIO ${pin}`;
  }

  function hwStatus(val: number): { label: string; kind: 'ok' | 'missing' | 'issue' } {
    if (val === 0) return { label: 'OK', kind: 'ok' };
    if (val === 1) return { label: 'Not fitted', kind: 'missing' };
    return { label: 'Check', kind: 'issue' };
  }
</script>

<div class="space-y-4">
  <!-- Group 1: Face and display -->
  <SettingsGroup label={bleState.connected ? 'Face and display' : 'Face and display · Last known'}>
    <SettingsRow
      title="Eye shape"
      description="Size, radius and blink timing"
      value={`${bleState.settings.ew} × ${bleState.settings.eh}`}
      numeric
      muted={!bleState.connected}
      accent="sky"
      onclick={() => (eyeSheetOpen = true)}
    >
      {#snippet leading()}
        <Eye class="w-[18px] h-[18px]" strokeWidth={1.75} />
      {/snippet}
    </SettingsRow>

    <SettingsRow
      title="Display"
      description="Brightness, orientation and panel test"
      value={`${Math.round((bleState.settings.ct / 255) * 100)}%`}
      numeric
      muted={!bleState.connected}
      accent="sky"
      onclick={() => (displaySheetOpen = true)}
    >
      {#snippet leading()}
        <Monitor class="w-[18px] h-[18px]" strokeWidth={1.75} />
      {/snippet}
    </SettingsRow>

    <SettingsRow
      title="Notifications"
      description={notifState.supported && !notifState.accessGranted
        ? 'Allow Android notification access'
        : 'Forward phone alerts to Pipo'}
      value={notifState.enabled
        ? `${(bleState.settings.nd / 1000).toFixed(0)} s`
        : 'Off'}
      numeric={notifState.enabled}
      muted={!bleState.connected && !notifState.enabled}
      accent="sky"
      onclick={() => {
        refreshNotificationAccess();
        notifSheetOpen = true;
      }}
    >
      {#snippet leading()}
        <Bell class="w-[18px] h-[18px]" strokeWidth={1.75} />
      {/snippet}
    </SettingsRow>
  </SettingsGroup>

  <!-- Group 2: Connection and power -->
  <SettingsGroup label={bleState.connected ? 'Connection and power' : 'Connection and power · Last known'}>
    <SettingsRow
      title="Bluetooth and power"
      description="Device name, touch hold and awake window"
      value={bleState.bleDeviceName || bleState.connectedDevice?.name || 'Pipo'}
      muted={!bleState.connected}
      accent="sky"
      onclick={() => (powerSheetOpen = true)}
    >
      {#snippet leading()}
        <Bluetooth class="w-[18px] h-[18px]" strokeWidth={1.75} />
      {/snippet}
    </SettingsRow>

    <SettingsRow
      title="WiFi"
      description="Network credentials and NTP time sync"
      value={bleState.wifi.ssid || 'Off'}
      muted={!bleState.connected}
      accent="sky"
      onclick={() => (wifiSheetOpen = true)}
    >
      {#snippet leading()}
        <Wifi class="w-[18px] h-[18px]" strokeWidth={1.75} />
      {/snippet}
    </SettingsRow>
  </SettingsGroup>

  <!-- Group 3: System -->
  <SettingsGroup label="System">
    <SettingsRow
      title="Firmware update"
      description={bleState.connected ? 'Flash .bin build over Bluetooth' : 'Connect to Pipo first'}
      accent="sky"
      disabled={!bleState.connected}
      onclick={() => (otaOpen = true)}
    >
      {#snippet leading()}
        <Download class="w-[18px] h-[18px]" strokeWidth={1.75} />
      {/snippet}
    </SettingsRow>
  </SettingsGroup>

  <!-- Hardware & battery status card -->
  <Card label="Hardware" class="space-y-4">
    {#if !bleState.connected}
      <p class="type-small text-ink-muted">Connect to Pipo to check its hardware and battery.</p>
    {:else}
      <div class="rounded-[16px] bg-subtle/80 border border-edge/80 px-3.5 py-2.5 space-y-2">
        <div class="flex items-center justify-between gap-3">
          <div class="flex items-center gap-2.5 min-w-0">
            <BatteryCharging class="w-4 h-4 text-mint-strong shrink-0" strokeWidth={2} aria-hidden="true" />
            <span class="type-small font-medium text-ink">Battery</span>
            <span class="type-small text-ink-muted truncate">{batterySummary}</span>
          </div>
          <button
            type="button"
            onclick={() => void refreshBattery()}
            class="pipo-pressable type-small font-medium text-ink-muted hover:text-ink shrink-0"
          >
            Refresh
          </button>
        </div>

        {#if batteryWear}
          <div class="pt-2 border-t border-edge/70 flex items-center justify-between gap-3">
            <div class="min-w-0">
              <span class="type-small text-ink-muted">{batteryWear.summary}</span>
            </div>
            <span
              class="h-6 px-2.5 rounded-full text-[11px] font-medium inline-flex items-center border shrink-0 {batteryWear.badgeClass}"
            >
              {batteryWear.badge}
            </span>
          </div>
        {/if}
      </div>

      <div class="flex flex-wrap gap-2">
        {#each hwItems as item (item.key)}
          {@const st = hwStatus(bleState.hardware[item.key])}
          <span
            class="h-8 px-3 rounded-full text-[12px] font-medium inline-flex items-center gap-1.5 border {st.kind ===
            'ok'
              ? 'bg-sky-soft text-ink border-sky/40'
              : st.kind === 'missing'
                ? 'bg-subtle text-ink-muted border-edge'
                : 'bg-butter-soft text-ink border-butter/70'}"
          >
            {#if st.kind === 'ok'}
              <CheckCircle2 class="w-3.5 h-3.5 text-mint-strong shrink-0" strokeWidth={2} aria-hidden="true" />
            {:else if st.kind === 'missing'}
              <MinusCircle class="w-3.5 h-3.5 text-ink-muted shrink-0" strokeWidth={2} aria-hidden="true" />
            {:else}
              <AlertCircle class="w-3.5 h-3.5 text-err shrink-0" strokeWidth={2} aria-hidden="true" />
            {/if}
            <span>{item.label}</span>
            <span class="opacity-70">{st.label}</span>
          </span>
        {/each}
      </div>

      {#if boardProps}
        <div class="pt-3 border-t border-edge/80 space-y-1.5">
          <div class="flex items-center justify-between gap-2">
            <span class="type-label text-ink-muted">Board profile (read-only)</span>
            <span class="type-small font-medium text-ink">{boardProps.board}</span>
          </div>
          <div class="grid grid-cols-2 gap-x-4 gap-y-1 text-[12px] leading-5 text-ink-muted">
            <div>Panel: <span class="text-ink">{boardProps.panel.toUpperCase()} {boardProps.addr}</span></div>
            <div>IMU: <span class="text-ink">{boardProps.imu}</span></div>
            <div>Touch: <span class="text-ink">{formatPin(boardProps.touch_pin)}</span></div>
            <div>Buzzer: <span class="text-ink">{formatPin(boardProps.buzzer_pin)}</span></div>
            <div>I2C: <span class="text-ink">SDA {boardProps.sda} · SCL {boardProps.scl}</span></div>
            <div>Power: <span class="text-ink">{boardProps.battery ? 'Battery' : 'USB'}</span></div>
          </div>
        </div>
      {/if}
    {/if}
  </Card>

  <!-- Group 4: Appearance & About -->
  <Card label="App" class="space-y-4">
    <div class="space-y-2.5">
      <div class="type-body font-medium text-ink">Theme</div>
      <SegmentedControl
        label="Theme"
        accent="sky"
        value={themePref}
        options={[
          { value: 'system', label: 'System' },
          { value: 'light', label: 'Light' },
          { value: 'dark', label: 'Dark' },
        ]}
        onchange={(v) => onThemeChange(v as ThemePreference)}
      />
    </div>

    <div class="pt-3 border-t border-edge/80 flex items-center justify-between gap-3">
      <div class="space-y-0.5">
        <div class="flex flex-wrap items-center gap-x-2.5 gap-y-0.5 type-small text-ink-muted">
          <span class="text-ink font-semibold">Pipo Control</span>
          <span>v0.1.0</span>
        </div>
        <p class="text-[12px] leading-4 text-ink-muted">Made for your desk buddy</p>
      </div>
      <Blob shape={2} color="var(--color-sky)" expression={bleState.currentExpression} size={52} />
    </div>
  </Card>
</div>

<!-- Eye shape sheet (with live mini OLED preview!) -->
<Sheet
  bind:open={eyeSheetOpen}
  title="Eye shape"
  description="Changes preview live on Pipo's face."
  offlineNotice={!bleState.connected}
>
  <OledMirror
    eyes={{
      w: bleState.settings.ew,
      h: bleState.settings.eh,
      spacing: bleState.settings.es,
      radius: bleState.settings.er,
    }}
    mouthWidth={bleState.settings.mw}
    mouth={bleState.currentMouth}
    look={bleState.currentLook}
    expression={bleState.currentExpression}
    breathing={{
      enabled: bleState.breathingEnabled,
      intensity: bleState.breathingIntensity,
      speed: bleState.breathingSpeed,
    }}
    depth={bleState.settings.dp}
    edgeMode={bleState.settings.ee}
    transitionStyle={bleState.settings.tr}
    power={bleState.connected}
    wokeAt={bleState.wokeAt}
    size="medium"
  />

  <div class="flex flex-wrap gap-2 justify-center">
    {#each eyePresets as p (p.name)}
      <Chip
        tone="sky"
        active={matchesPreset(p)}
        disabled={!bleState.connected}
        onclick={() => applyEyePreset(p)}
      >
        {p.name}
      </Chip>
    {/each}
  </div>

  <Card label="Shape" class="space-y-4">
    <SliderRow
      label="Eye width"
      valueText={`${bleState.settings.ew} px`}
      color="sky"
      min={10}
      max={60}
      disabled={!bleState.connected}
      value={bleState.settings.ew}
      oninput={(v) => setSettingsEw(v)}
      onchange={(v) => void sendCommand(`set:ew=${v}`)}
    />

    <div class="pt-3 border-t border-edge/80">
      <SliderRow
        label="Eye height"
        valueText={`${bleState.settings.eh} px`}
        color="sky"
        min={10}
        max={60}
        disabled={!bleState.connected}
        value={bleState.settings.eh}
        oninput={(v) => setSettingsEh(v)}
        onchange={(v) => void sendCommand(`set:eh=${v}`)}
      />
    </div>

    <div class="pt-3 border-t border-edge/80">
      <SliderRow
        label="Eye spacing"
        valueText={`${bleState.settings.es} px`}
        color="sky"
        min={0}
        max={40}
        disabled={!bleState.connected}
        value={bleState.settings.es}
        oninput={(v) => setSettingsEs(v)}
        onchange={(v) => void sendCommand(`set:es=${v}`)}
      />
    </div>

    <div class="pt-3 border-t border-edge/80">
      <SliderRow
        label="Corner radius"
        valueText={`${bleState.settings.er} px`}
        color="sky"
        min={0}
        max={30}
        disabled={!bleState.connected}
        value={bleState.settings.er}
        oninput={(v) => setSettingsEr(v)}
        onchange={(v) => void sendCommand(`set:er=${v}`)}
      />
    </div>

    <div class="pt-3 border-t border-edge/80">
      <SliderRow
        label="Mouth width"
        valueText={`${bleState.settings.mw} px`}
        color="sky"
        min={5}
        max={60}
        disabled={!bleState.connected}
        value={bleState.settings.mw}
        oninput={(v) => setSettingsMw(v)}
        onchange={(v) => void sendCommand(`set:mw=${v}`)}
      />
    </div>
  </Card>

  <Card label="Timing" class="space-y-4">
    <SliderRow
      label="Blink interval"
      valueText={`${bleState.settings.bi} s`}
      color="sky"
      min={1}
      max={10}
      disabled={!bleState.connected}
      value={bleState.settings.bi}
      oninput={(v) => setSettingsBi(v)}
      onchange={(v) => void sendCommand(`set:bi=${v}`)}
    />

    <div class="pt-3 border-t border-edge/80">
      <SliderRow
        label="Look speed"
        valueText={String(bleState.settings.gs)}
        color="sky"
        min={1}
        max={20}
        disabled={!bleState.connected}
        value={bleState.settings.gs}
        oninput={(v) => setSettingsGs(v)}
        onchange={(v) => void sendCommand(`set:gs=${v}`)}
      />
    </div>

    <div class="pt-3 border-t border-edge/80">
      <SliderRow
        label="Blink speed"
        valueText={String(bleState.settings.os)}
        color="sky"
        min={4}
        max={30}
        disabled={!bleState.connected}
        value={bleState.settings.os}
        oninput={(v) => setSettingsOs(v)}
        onchange={(v) => void sendCommand(`set:os=${v}`)}
      />
    </div>

    <div class="pt-3 border-t border-edge/80">
      <SliderRow
        label="Squish speed"
        valueText={String(bleState.settings.ss)}
        color="sky"
        min={2}
        max={20}
        disabled={!bleState.connected}
        value={bleState.settings.ss}
        oninput={(v) => setSettingsSs(v)}
        onchange={(v) => void sendCommand(`set:ss=${v}`)}
      />
    </div>
  </Card>

  <Card label="3D and transitions" class="space-y-4">
    <SliderRow
      label="3D depth"
      description="Head turn tilt and eye thickness"
      valueText={`${bleState.settings.dp}%`}
      color="sky"
      min={0}
      max={100}
      step={5}
      disabled={!bleState.connected}
      value={bleState.settings.dp}
      oninput={(v) => setSettingsDp(v)}
      onchange={(v) => void sendCommand(`set:dp=${v}`)}
    />

    <div class="pt-3 border-t border-edge/80 space-y-2">
      <div class="type-body font-medium text-ink">Transition style</div>
      <div class="flex flex-wrap gap-2">
        {#each transitionOptions as opt (opt.value)}
          <Chip
            tone="sky"
            size="sm"
            active={bleState.settings.tr === opt.value}
            disabled={!bleState.connected}
            onclick={() => {
              setSettingsTr(opt.value);
              void sendCommand(`set:tr=${opt.value}`);
            }}
          >
            {opt.label}
          </Chip>
        {/each}
      </div>
    </div>

    <div class="pt-3 border-t border-edge/80 space-y-2">
      <div class="type-body font-medium text-ink">Eye side edges</div>
      <SegmentedControl
        label="Eye side edges"
        accent="sky"
        value={bleState.settings.ee}
        disabled={!bleState.connected}
        options={[
          { value: 0, label: 'Off' },
          { value: 1, label: 'Dotted' },
          { value: 2, label: 'Solid' },
        ]}
        onchange={(v) => {
          const mode = Number(v);
          setSettingsEe(mode);
          void sendCommand(`set:ee=${mode}`);
        }}
      />
    </div>
  </Card>

  <PillButton
    variant="secondary"
    fullWidth
    disabled={!bleState.connected}
    onclick={resetEyeDefaults}
  >
    Reset to defaults
  </PillButton>
</Sheet>

<!-- Display sheet -->
<Sheet
  bind:open={displaySheetOpen}
  title="Display"
  offlineNotice={!bleState.connected}
>
  <Card label="Panel (fixed in firmware)" class="space-y-2">
    <div class="flex items-center justify-between gap-3 type-small">
      <span class="text-ink-muted">Controller</span>
      <span class="font-medium text-ink">
        {(boardProps?.panel ?? bleState.display.type).toUpperCase()} · {boardProps?.addr ?? bleState.display.addr}
      </span>
    </div>
    <div class="flex items-center justify-between gap-3 type-small">
      <span class="text-ink-muted">Resolution</span>
      <span class="font-medium text-ink">{boardProps ? `${boardProps.w} × ${boardProps.h}` : '128 × 64'}</span>
    </div>
  </Card>

  <Card label="Brightness and orientation" class="space-y-4">
    <SliderRow
      label="Brightness"
      valueText={`${Math.round((bleState.settings.ct / 255) * 100)}%`}
      color="sky"
      min={0}
      max={255}
      step={5}
      disabled={!bleState.connected}
      value={bleState.settings.ct}
      oninput={(v) => setSettingsCt(v)}
      onchange={(v) => void sendCommand(`display:contrast=${v}`)}
    />

    <div class="pt-3 border-t border-edge/80 flex items-center justify-between gap-4">
      <div>
        <div class="type-body font-medium text-ink">Lock screen orientation</div>
        <div class="type-small text-ink-muted">Keep face upright when tilted</div>
      </div>
      <Toggle
        checked={bleState.gestureInverted}
        disabled={!bleState.connected}
        label="Lock screen orientation"
        onchange={(v) => void sendCommand(`ginv=${v ? 1 : 0}`)}
      />
    </div>

    <PillButton
      variant="secondary"
      fullWidth
      disabled={!bleState.connected}
      onclick={() => void testDisplay()}
    >
      Test display
    </PillButton>
  </Card>
</Sheet>

<!-- Bluetooth and power sheet -->
<Sheet
  bind:open={powerSheetOpen}
  title="Bluetooth and power"
  offlineNotice={!bleState.connected}
>
  <Card label="Identity" class="space-y-3">
    <TextField
      id="ble-name-input"
      label="Device name"
      placeholder="Pipo"
      maxlength={24}
      disabled={!bleState.connected}
      bind:value={deviceName}
    />
    <PillButton
      fullWidth
      accent="sky"
      disabled={!bleState.connected || !deviceName.trim() || deviceNameSaving}
      onclick={saveDeviceName}
    >
      {deviceNameSaving ? 'Saving…' : 'Save name'}
    </PillButton>
  </Card>

  <Card label="Power and touch" class="space-y-4">
    <SliderRow
      label="Touch hold delay"
      description="How long to hold the touch button to wake or sleep"
      valueText={`${(bleState.settings.td / 1000).toFixed(1)} s`}
      color="sky"
      min={500}
      max={10000}
      step={250}
      disabled={!bleState.connected}
      value={bleState.settings.td}
      oninput={(v) => setSettingsTd(v)}
      onchange={(v) => void sendCommand(`set:td=${v}`)}
    />

    <div class="pt-3 border-t border-edge/80">
      <SliderRow
        label="BLE awake window"
        valueText={bleState.bleWindowMs === 0 ? 'Always on' : `${Math.round(bleState.bleWindowMs / 1000)} s`}
        color="sky"
        min={0}
        max={300000}
        step={15000}
        disabled={!bleState.connected}
        value={bleState.bleWindowMs}
        oninput={(v) => setBleWindowMs(v)}
        onchange={(v) => void sendCommand(`ble:win=${v}`)}
      />
    </div>

    <PillButton
      variant="secondary"
      fullWidth
      disabled={!bleState.connected || sleeping || (boardProps !== null && (boardProps.touch_pin < 0 || boardProps.power_rail_pin < 0))}
      onclick={sleepDevice}
    >
      {sleeping ? 'Putting Pipo to sleep…' : 'Sleep now'}
    </PillButton>

    <PillButton
      variant="danger"
      fullWidth
      disabled={!bleState.connected || rebooting}
      onclick={rebootDevice}
    >
      {rebooting ? 'Rebooting Pipo…' : 'Reboot Pipo'}
    </PillButton>
  </Card>
</Sheet>

<!-- WiFi sheet -->
<Sheet
  bind:open={wifiSheetOpen}
  title="WiFi"
  offlineNotice={!bleState.connected}
>
  <Card label="Network" class="space-y-4">
    <div class="flex items-center justify-between gap-3">
      <span class="type-small text-ink-muted truncate">
        {bleState.wifi.ssid ? `Saved: ${bleState.wifi.ssid}` : 'No network saved'}
      </span>
      <PillButton
        variant="secondary"
        size="sm"
        disabled={!bleState.connected || wifiScanning}
        onclick={scanWifi}
      >
        <RefreshCw class="w-4 h-4 {wifiScanning ? 'animate-spin' : ''}" strokeWidth={1.75} aria-hidden="true" />
        <span>{wifiScanning ? 'Scanning…' : 'Scan'}</span>
      </PillButton>
    </div>

    {#if bleState.wifiAps.length > 0}
      <div class="flex flex-wrap gap-2">
        {#each bleState.wifiAps as ap (ap.ssid)}
          <Chip
            tone="sky"
            active={selectedSsid === ap.ssid}
            onclick={() => (selectedSsid = ap.ssid)}
          >
            <Wifi class="w-3.5 h-3.5" strokeWidth={1.75} aria-hidden="true" />
            <span>{ap.ssid}</span>
          </Chip>
        {/each}
      </div>
    {/if}

    <TextField
      id="wifi-ssid-input"
      label="Network name (SSID)"
      placeholder="Enter SSID"
      disabled={!bleState.connected}
      bind:value={selectedSsid}
    />

    <div class="flex items-end gap-2">
      <div class="flex-1">
        <TextField
          id="wifi-pass-input"
          type={showPass ? 'text' : 'password'}
          label="Password"
          placeholder="WiFi password"
          disabled={!bleState.connected}
          bind:value={passInput}
        />
      </div>
      <button
        type="button"
        onclick={revealPass}
        disabled={!bleState.connected}
        aria-label={showPass ? 'Hide password' : 'Show password'}
        class="pipo-pressable h-12 w-12 shrink-0 rounded-[14px] border border-edge bg-card flex items-center justify-center text-ink-muted disabled:opacity-45"
      >
        {#if showPass}
          <EyeOff class="w-4 h-4" strokeWidth={1.75} />
        {:else}
          <Eye class="w-4 h-4" strokeWidth={1.75} />
        {/if}
      </button>
    </div>

    <PillButton
      fullWidth
      accent="sky"
      disabled={!bleState.connected || !selectedSsid || wifiSaving}
      onclick={saveWifi}
    >
      {wifiSaving ? 'Saving…' : 'Save WiFi'}
    </PillButton>
  </Card>

  <Card label="Mode" class="space-y-2.5">
    <SegmentedControl
      label="WiFi mode"
      accent="sky"
      value={bleState.settings.wifiMode}
      disabled={!bleState.connected}
      options={[
        { value: 0, label: 'Off' },
        { value: 1, label: 'NTP sync' },
      ]}
      onchange={(v) => setWifiMode(Number(v))}
    />
    <p class="type-small text-ink-muted">
      {wifiModeDescriptions[bleState.settings.wifiMode] ?? ''}
    </p>
  </Card>
</Sheet>

<!-- Notifications sheet -->
<Sheet
  bind:open={notifSheetOpen}
  title="Notifications"
  description="Forward Android messages, calls, and events to Pipo's OLED."
>
  {#if hasAndroidNotificationBridge()}
    <Card label="Android permission" class="space-y-3">
      <div class="flex items-center justify-between gap-3">
        <div class="min-w-0">
          <div class="type-body font-medium text-ink">Notification access</div>
          <div class="type-small text-ink-muted">
            {notifState.accessGranted
              ? 'Pipo can read alerts to mirror them.'
              : 'Enable Pipo notifications in Android settings.'}
          </div>
        </div>
        <span
          class="shrink-0 h-7 px-2.5 rounded-full text-[12px] font-medium inline-flex items-center gap-1.5 border {notifState.accessGranted
            ? 'bg-mint-soft text-ink border-mint/60'
            : 'bg-butter-soft text-ink border-butter/70'}"
        >
          {#if notifState.accessGranted}
            <CheckCircle2 class="w-3.5 h-3.5 text-mint-strong shrink-0" strokeWidth={2} aria-hidden="true" />
            <span>Allowed</span>
          {:else}
            <AlertCircle class="w-3.5 h-3.5 text-ink shrink-0" strokeWidth={2} aria-hidden="true" />
            <span>Needed</span>
          {/if}
        </span>
      </div>
      <PillButton
        variant={notifState.accessGranted ? 'secondary' : 'primary'}
        accent="sky"
        size="sm"
        fullWidth
        onclick={() => openNotificationAccessSettings()}
      >
        {notifState.accessGranted ? 'Open notification settings' : 'Allow notification access'}
      </PillButton>
    </Card>
  {:else}
    <StatusBanner
      tone="info"
      message="Notification sending and forwarding are only available in the Android app. You can still adjust display duration here."
    />
  {/if}

  <SettingsGroup label="Forward to Pipo" tone="inset">
    <SettingsRow
      title="Forward notifications"
      description={notifState.supported
        ? 'Send alerts automatically while connected'
        : 'Android app only'}
    >
      {#snippet trailing()}
        <Toggle
          checked={notifState.enabled}
          disabled={!notifState.supported}
          label="Forward notifications"
          onchange={(v) => void updateNotificationPref('enabled', v)}
        />
      {/snippet}
    </SettingsRow>

    <SettingsRow
      title="Messages and apps"
      description="WhatsApp, Discord, Telegram, email and more"
    >
      {#snippet trailing()}
        <Toggle
          checked={notifState.messages}
          disabled={!notifState.supported || !notifState.enabled}
          label="Messages and apps"
          onchange={(v) => void updateNotificationPref('messages', v)}
        />
      {/snippet}
    </SettingsRow>

    <SettingsRow
      title="Incoming calls"
      description="Stays on screen until answered or ended"
    >
      {#snippet trailing()}
        <Toggle
          checked={notifState.calls}
          disabled={!notifState.supported || !notifState.enabled}
          label="Incoming calls"
          onchange={(v) => void updateNotificationPref('calls', v)}
        />
      {/snippet}
    </SettingsRow>

    <SettingsRow
      title="Calendar events"
      description="Upcoming reminders and meetings"
    >
      {#snippet trailing()}
        <Toggle
          checked={notifState.calendar}
          disabled={!notifState.supported || !notifState.enabled}
          label="Calendar events"
          onchange={(v) => void updateNotificationPref('calendar', v)}
        />
      {/snippet}
    </SettingsRow>
  </SettingsGroup>

  <Card label="Timing">
    <SliderRow
      label="Display duration"
      description="How long messages and events stay on Pipo's OLED"
      valueText={`${(bleState.settings.nd / 1000).toFixed(0)} s`}
      color="sky"
      min={2000}
      max={15000}
      step={1000}
      disabled={!bleState.connected}
      value={bleState.settings.nd}
      oninput={(v) => setSettingsNd(v)}
      onchange={(v) => void sendCommand(`set:nd=${v}`)}
    />
  </Card>

  <Card label="Try it on Pipo" class="space-y-3">
    <p class="type-small text-ink-muted">
      {#if !notifState.supported}
        Sending notifications is only available in the Android app.
      {:else if bleState.connected}
        Preview how notifications look on Pipo right now.
      {:else}
        Connect to Pipo to send a test notification.
      {/if}
    </p>
    <div class="flex flex-wrap gap-2">
      <PillButton
        variant="primary"
        accent="sky"
        size="sm"
        disabled={!notifState.supported || !bleState.connected}
        onclick={() => void sendTestMessage()}
      >
        Test message
      </PillButton>
      <PillButton
        variant="secondary"
        size="sm"
        disabled={!notifState.supported || !bleState.connected}
        onclick={() => void sendTestCall()}
      >
        Test call
      </PillButton>
      <PillButton
        variant="subtle"
        size="sm"
        disabled={!notifState.supported || !bleState.connected}
        onclick={() => void sendDismissCall()}
      >
        End call
      </PillButton>
    </div>
    {#if notifState.lastForwarded}
      <p class="text-[12px] leading-4 text-ink-muted">Last sent: {notifState.lastForwarded}</p>
    {/if}
  </Card>
</Sheet>

<OtaSheet bind:open={otaOpen} />
