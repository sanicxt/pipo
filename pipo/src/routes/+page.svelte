<script lang="ts">
  import { onMount } from 'svelte';
  import { base } from '$app/paths';
  import ChevronRight from 'lucide-svelte/icons/chevron-right';
  import Unplug from 'lucide-svelte/icons/unplug';
  import BatteryFull from 'lucide-svelte/icons/battery-full';
  import BatteryMedium from 'lucide-svelte/icons/battery-medium';
  import BatteryLow from 'lucide-svelte/icons/battery-low';
  import PlugZap from 'lucide-svelte/icons/plug-zap';
  import OledMirror from '$lib/components/OledMirror.svelte';
  import PipoBot from '$lib/components/PipoBot.svelte';
  import { rise, stagger } from '$lib/motion';
  import Card from '$lib/components/ui/Card.svelte';
  import Chip from '$lib/components/ui/Chip.svelte';
  import PillButton from '$lib/components/ui/PillButton.svelte';
  import StatusBanner from '$lib/components/ui/StatusBanner.svelte';
  import Toast from '$lib/components/ui/Toast.svelte';
  import TabBar, { type TabId } from '$lib/components/ui/TabBar.svelte';
  import TopNav from '$lib/components/ui/TopNav.svelte';
  import ScanSheet from '$lib/components/ScanSheet.svelte';
  import FaceTab from '$lib/components/tabs/FaceTab.svelte';
  import MovesTab from '$lib/components/tabs/MovesTab.svelte';
  import ClockTab from '$lib/components/tabs/ClockTab.svelte';
  import DeviceTab from '$lib/components/tabs/DeviceTab.svelte';
  import {
    bleState,
    autoReconnect,
    disconnect,
    resyncOnResume,
    sendCommand,
  } from '$lib/ble.svelte';
  import {
    getStoredValue,
    setStoredValue,
    THEME_KEY,
    type ThemePreference,
  } from '$lib/store';
  import { setSystemBarTheme, triggerHaptic } from '$lib/platform';
  import { initNotificationForwarding, refreshNotificationAccess } from '$lib/notifications.svelte';
  import { getBluetoothSupportIssue, isBluetoothUnsupported } from '$lib/ble-transport';
  import { showToast } from '$lib/toast.svelte';

  let activeTab = $state<TabId>('face');
  let scanOpen = $state(false);
  let expressionPickerOpen = $state(false);
  let themePref = $state<ThemePreference>('system');
  let systemDark = $state(false);
  let isDesktop = $state(false);
  let mainScrollEl = $state<HTMLElement | undefined>();
  let heroEl = $state<HTMLElement | undefined>();
  let heroInView = $state(true);
  let hour = $state(new Date().getHours());
  const btUnsupported = isBluetoothUnsupported();
  const btIssue = btUnsupported ? getBluetoothSupportIssue() : null;

  // Signature wake-up moment on connect (~700ms)
  let wasConnected = false;
  let wakingMoment = $state(false);

  let isDark = $derived(themePref === 'dark' || (themePref === 'system' && systemDark));

  const tabTitles: Record<TabId, string> = { face: 'Face', moves: 'Moves', clock: 'Clock', device: 'Device' };

  let greeting = $derived(
    hour < 5 ? 'Good night' : hour < 12 ? 'Good morning' : hour < 18 ? 'Good afternoon' : 'Good evening',
  );

  // Phones have no top tabs, so the header names the tab; the Face tab greets.
  let headerTitle = $derived(activeTab === 'face' || isDesktop ? greeting : tabTitles[activeTab]);

  let deviceName = $derived(bleState.connectedDevice?.name || bleState.bleDeviceName || 'Pipo');

  let heroLine = $derived.by(() => {
    if (bleState.otaRunning) return 'Updating Pipo…';
    if (bleState.clockEnabled) return 'Pipo is dreaming';
    return 'Pipo is feeling';
  });

  let mascotExpression = $derived(
    bleState.connected ? (bleState.clockEnabled ? 'sleepy' : bleState.currentExpression) : 'sleepy',
  );

  // Battery badge: only for boards that run from a cell and have a reading.
  let batteryPct = $derived(
    bleState.connected && bleState.battery.on && bleState.battery.pct >= 0 ? bleState.battery.pct : null,
  );
  let BatteryIcon = $derived(
    batteryPct === null || batteryPct >= 70 ? BatteryFull : batteryPct >= 25 ? BatteryMedium : BatteryLow,
  );
  let usbPowered = $derived(bleState.connected && bleState.hardware.props?.battery === 0);

  function cap(s: string): string {
    if (!s) return s;
    if (s.toLowerCase() === 'xd') return 'XD';
    return s.charAt(0).toUpperCase() + s.slice(1);
  }

  let stripSummary = $derived(
    bleState.connected
      ? `${deviceName} · ${cap(bleState.currentExpression)}`
      : 'Pipo · Disconnected',
  );

  $effect(() => {
    if (typeof document === 'undefined') return;
    document.documentElement.classList.toggle('dark', isDark);
    setSystemBarTheme(isDark);
  });

  $effect(() => {
    if (bleState.connected && !wasConnected) {
      wasConnected = true;
      const reduced =
        typeof window !== 'undefined' &&
        window.matchMedia('(prefers-reduced-motion: reduce)').matches;
      if (!reduced) {
        wakingMoment = true;
        const t = setTimeout(() => {
          wakingMoment = false;
        }, 700);
        return () => clearTimeout(t);
      }
    } else if (!bleState.connected) {
      wasConnected = false;
      wakingMoment = false;
    }
  });

  // On phones the Face hero scrolls away; pin a compact live mirror once it has.
  $effect(() => {
    if (!heroEl || !mainScrollEl) {
      heroInView = true;
      return;
    }
    const io = new IntersectionObserver(
      ([entry]) => {
        heroInView = entry.isIntersecting;
      },
      { root: mainScrollEl, threshold: 0.15 },
    );
    io.observe(heroEl);
    return () => io.disconnect();
  });

  async function handleThemeChange(pref: ThemePreference) {
    themePref = pref;
    await setStoredValue(THEME_KEY, pref);
  }

  async function handleDisconnect() {
    await disconnect();
    showToast('Disconnected', 'info');
  }

  function handleTabChange() {
    mainScrollEl?.scrollTo({ top: 0 });
  }

  function goToFace() {
    if (activeTab === 'face') {
      mainScrollEl?.scrollTo({ top: 0, behavior: 'smooth' });
    } else {
      activeTab = 'face';
      handleTabChange();
    }
  }

  async function tapQuickExpression(expr: string) {
    void triggerHaptic('light');
    if (bleState.connected) {
      await sendCommand(expr);
    } else {
      bleState.currentExpression = expr;
    }
  }

  onMount(() => {
    const mq = window.matchMedia('(prefers-color-scheme: dark)');
    systemDark = mq.matches;
    const onMqChange = (e: MediaQueryListEvent) => {
      systemDark = e.matches;
    };
    mq.addEventListener('change', onMqChange);

    const desktopMq = window.matchMedia('(min-width: 768px)');
    isDesktop = desktopMq.matches;
    const onDesktopChange = (e: MediaQueryListEvent) => {
      isDesktop = e.matches;
    };
    desktopMq.addEventListener('change', onDesktopChange);

    const hourTimer = setInterval(() => {
      hour = new Date().getHours();
    }, 60_000);

    void (async () => {
      const saved = await getStoredValue<ThemePreference>(THEME_KEY, 'system');
      if (saved === 'light' || saved === 'dark' || saved === 'system') {
        themePref = saved;
      }
      await initNotificationForwarding();
      await autoReconnect();
    })();

    return () => {
      mq.removeEventListener('change', onMqChange);
      desktopMq.removeEventListener('change', onDesktopChange);
      clearInterval(hourTimer);
    };
  });
</script>

<svelte:head>
  <title>Pipo</title>
</svelte:head>

<svelte:window
  onbeforeunload={(e) => {
    if (bleState.otaRunning) {
      e.preventDefault();
    }
  }}
/>

<svelte:document
  onvisibilitychange={() => {
    if (!document.hidden) {
      refreshNotificationAccess();
      void resyncOnResume();
    }
  }}
/>

{#snippet liveMirror(size: 'full' | 'strip', bot: boolean)}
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
    {size}
    {bot}
    stripLabel={stripSummary}
    onStripClick={goToFace}
    lastActionTrigger={bleState.lastActionTrigger}
    lastGesture={bleState.lastGesture}
    lastGestureTs={bleState.lastGestureTs}
    onLook={(cmd, x, y) => {
      bleState.currentLook = { x, y };
      void sendCommand(cmd);
    }}
    onBlink={() => {
      void sendCommand('blink');
    }}
    onLongPress={() => {
      expressionPickerOpen = true;
    }}
  />
{/snippet}

<!-- Plum hero: Pipo itself. The robot's screen is the live, touchable face. -->
{#snippet faceHero()}
  <div bind:this={heroEl} class="pipo-tab-in">
    <Card tone="plum" class="space-y-5">
      <div
        class="pt-2 transition-transform duration-500 {wakingMoment ? '-translate-y-1.5' : ''}"
      >
        {@render liveMirror('full', true)}
      </div>

      <div class="text-center">
        <p class="type-small font-bold text-plum-ink/65">{heroLine}</p>
        <!-- The mood name rolls in when it changes. -->
        {#key bleState.clockEnabled ? 'sleepy' : bleState.currentExpression}
          <p in:rise={{ y: 10, duration: 280 }} class="type-display text-plum-ink">
            {bleState.clockEnabled ? 'Sleepy' : cap(bleState.currentExpression)}
          </p>
        {/key}
        <p class="mt-1 text-[12px] leading-4 text-plum-ink/55">
          Drag to look · double-tap to blink · hold for all faces
        </p>
      </div>

      <div class="grid grid-cols-2 gap-2.5">
        <PillButton
          variant="secondary"
          class="text-[#2B171B]! bg-[#FFFDF9]! hover:bg-white!"
          disabled={!bleState.connected}
          onclick={() => void sendCommand('blink')}
        >
          Blink
        </PillButton>
        <PillButton arrow={false} onclick={() => (expressionPickerOpen = true)}>
          All faces
        </PillButton>
      </div>
    </Card>
  </div>
{/snippet}

<!-- Recent moods as equal tiles, each showing the face Pipo will make. -->
{#snippet moods()}
  <section class="space-y-2.5">
    <div class="flex items-center justify-between gap-3 min-h-6">
      <h2 class="type-section text-ink">Moods</h2>
      <button
        type="button"
        class="pipo-underline-link font-bold! text-ink!"
        onclick={() => (expressionPickerOpen = true)}
      >
        <span>See all</span>
        <ChevronRight class="w-3.5 h-3.5" strokeWidth={2.25} aria-hidden="true" />
      </button>
    </div>
    <div class="grid grid-cols-3 gap-2.5">
      {#each bleState.recentExpressions.slice(0, 6) as expr, i (expr)}
        <button
          in:rise={{ delay: stagger(i, 40) }}
          type="button"
          aria-pressed={bleState.currentExpression === expr}
          onclick={() => tapQuickExpression(expr)}
          class="pipo-pressable flex flex-col items-center gap-2 rounded-[20px] p-2.5 pb-2 shadow-(--pipo-shadow) transition-colors {bleState.currentExpression === expr
            ? 'bg-plum text-plum-ink'
            : 'bg-card text-ink hover:bg-subtle'}"
        >
          <PipoBot variant="screen" expression={expr} blink={false} class="w-full h-auto" />
          <span class="text-[13px] leading-4 font-bold truncate max-w-full">{cap(expr)}</span>
        </button>
      {/each}
    </div>
  </section>
{/snippet}

{#snippet tabContent()}
  {#key activeTab}
    <div class="pipo-tab-in">
      {#if activeTab === 'face'}
        <FaceTab bind:expressionPickerOpen />
      {:else if activeTab === 'moves'}
        <MovesTab />
      {:else if activeTab === 'clock'}
        <ClockTab />
      {:else}
        <DeviceTab {themePref} onThemeChange={handleThemeChange} />
      {/if}
    </div>
  {/key}
{/snippet}

<div class="h-dvh w-full bg-paper text-ink flex flex-col overflow-hidden">
  <header class="shrink-0 z-30 bg-paper" style="padding-top: env(safe-area-inset-top);">
    <div class="mx-auto max-w-[1180px] px-5 md:px-6 h-[72px] flex items-center justify-between gap-3">
      <div class="flex items-center gap-3 min-w-0">
        <img src="{base}/logo.svg" alt="" class="h-9 w-9 shrink-0" />
        <div class="min-w-0 leading-tight">
          <div class="type-title text-ink truncate">{headerTitle}</div>
          <div class="type-small text-ink-muted truncate">
            {#if bleState.otaRunning}
              Updating {deviceName}…
            {:else if bleState.connected}
              {deviceName}
            {:else if bleState.connecting}
              Connecting…
            {:else}
              Pipo is not connected
            {/if}
          </div>
        </div>
      </div>

      <div class="hidden md:flex items-center justify-center">
        <TopNav bind:activeTab disabled={bleState.otaRunning} onchange={handleTabChange} />
      </div>

      <div class="flex items-center gap-2 shrink-0">
        {#if batteryPct !== null}
          <span
            class="h-10 pl-3 pr-3.5 rounded-full bg-card shadow-(--pipo-shadow) inline-flex items-center gap-1.5 text-[14px] font-bold text-ink"
            title="Battery {batteryPct}%"
          >
            <BatteryIcon
              class="w-[18px] h-[18px] {batteryPct < 25 ? 'text-err' : 'text-mint-strong'}"
              strokeWidth={2}
              aria-hidden="true"
            />
            <span class="tabular-nums">{batteryPct}%</span>
            <span class="sr-only">battery</span>
          </span>
        {:else if usbPowered}
          <span
            class="h-10 px-3 rounded-full bg-card shadow-(--pipo-shadow) inline-flex items-center gap-1.5 text-[14px] font-bold text-ink"
            title="Powered over USB"
          >
            <PlugZap class="w-[18px] h-[18px] text-mint-strong" strokeWidth={2} aria-hidden="true" />
            <span>USB</span>
          </span>
        {/if}

        {#if bleState.otaRunning}
          <span class="h-10 px-4 rounded-full bg-card shadow-(--pipo-shadow) inline-flex items-center text-[14px] font-bold">
            Updating…
          </span>
        {:else if bleState.connected}
          <button
            type="button"
            onclick={() => void handleDisconnect()}
            aria-label="Disconnect from {deviceName}"
            title="Disconnect"
            class="pipo-pressable h-10 w-10 rounded-full bg-card shadow-(--pipo-shadow) inline-flex items-center justify-center text-ink hover:bg-subtle"
          >
            <Unplug class="w-[18px] h-[18px]" strokeWidth={2} aria-hidden="true" />
          </button>
        {:else if activeTab !== 'face'}
          <PillButton size="sm" arrow={false} disabled={bleState.connecting} onclick={() => (scanOpen = true)}>
            Find Pipo
          </PillButton>
        {/if}
      </div>
    </div>
  </header>

  {#if !bleState.connected && activeTab === 'face'}
    <!-- Disconnected: one plum card to find Pipo -->
    <main
      bind:this={mainScrollEl}
      class="flex-1 min-h-0 overflow-y-auto px-5 md:px-6 flex items-center justify-center pt-4 pb-32"
    >
      <div class="w-full max-w-[420px]">
        <Card tone="plum" class="px-6 pt-8 pb-6 space-y-6">
          <div class="flex justify-center">
            <PipoBot
              variant="head"
              expression={bleState.connecting ? 'curious' : 'sleepy'}
              size={200}
              label="Pipo, asleep"
              class="transition-transform duration-500 {wakingMoment ? 'scale-105' : ''}"
            />
          </div>
          <div class="space-y-1.5 text-center">
            <h1 class="type-display text-plum-ink">Let's find Pipo.</h1>
            <p class="type-small text-plum-ink/70">Tap Pipo's head to wake its Bluetooth.</p>
          </div>

          {#if btIssue}
            <StatusBanner tone="info" message={btIssue.message} />
          {:else if bleState.adapterState === 'Off'}
            <StatusBanner tone="error" message="Bluetooth is off. Turn it on to find Pipo." />
          {:else if bleState.connectError}
            <StatusBanner tone="error" message={bleState.connectError} />
          {/if}

          <PillButton fullWidth disabled={bleState.connecting} onclick={() => (scanOpen = true)}>
            {btUnsupported ? 'More options' : bleState.connecting ? 'Connecting…' : 'Find Pipo'}
          </PillButton>
        </Card>
      </div>
    </main>
  {:else if isDesktop}
    <!-- Desktop: live face on the left, the tab on the right -->
    <div class="flex-1 min-h-0 flex mx-auto w-full max-w-[1180px] px-6 pt-4 gap-10">
      <div class="w-[400px] shrink-0 space-y-6 overflow-y-auto pb-8 pipo-no-scrollbar">
        {@render faceHero()}
        {@render moods()}
      </div>

      <main
        bind:this={mainScrollEl}
        class="flex-1 min-h-0 overflow-y-auto overscroll-y-contain pr-1 pb-10 max-w-[680px] space-y-6"
      >
        {@render tabContent()}
      </main>
    </div>
  {:else}
    <!-- Phone -->
    <main
      bind:this={mainScrollEl}
      class="flex-1 min-h-0 overflow-y-auto overscroll-y-contain px-5 pb-32 space-y-6"
    >
      {#if activeTab === 'face'}
        <!-- Zero-height sticky slot: showing the strip never shifts the hero,
             so it cannot toggle itself back off. -->
        <div class="sticky top-0 z-20 h-0 -mx-5">
          {#if !heroInView}
            <div transition:rise={{ y: -10, duration: 220 }} class="px-5 pt-1 pb-2 bg-paper">
              {@render liveMirror('strip', true)}
            </div>
          {/if}
        </div>
        {@render faceHero()}
        {@render moods()}
      {:else}
        <div class="sticky top-0 z-20 -mx-5 px-5 pt-1 pb-2 bg-paper">
          {@render liveMirror('strip', true)}
        </div>
      {/if}
      {@render tabContent()}
    </main>
  {/if}

  {#if !isDesktop}
    <TabBar bind:activeTab disabled={bleState.otaRunning} onchange={handleTabChange} />
  {/if}
</div>

<Toast />
<ScanSheet bind:open={scanOpen} />
