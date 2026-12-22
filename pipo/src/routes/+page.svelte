<script lang="ts">
  import { onMount } from 'svelte';
  import { base } from '$app/paths';
  import Plus from 'lucide-svelte/icons/plus';
  import OledMirror from '$lib/components/OledMirror.svelte';
  import Blob from '$lib/components/Blob.svelte';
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
  const btUnsupported = isBluetoothUnsupported();
  const btIssue = btUnsupported ? getBluetoothSupportIssue() : null;

  // Signature wake-up moment on connect (~700ms)
  let wasConnected = false;
  let wakingMoment = $state(false);

  let isDark = $derived(themePref === 'dark' || (themePref === 'system' && systemDark));
  let isCompactStrip = $derived(
    !isDesktop && (activeTab === 'clock' || activeTab === 'device'),
  );

  const tabBlobColor: Record<TabId, string> = {
    face: 'var(--color-butter)',
    moves: 'var(--color-blossom)',
    clock: 'var(--color-mint)',
    device: 'var(--color-sky)',
  };

  let heroLine = $derived.by(() => {
    if (bleState.otaRunning) return 'Updating Pipo…';
    if (!bleState.connected) return "Let's find Pipo.";
    if (bleState.clockEnabled) return 'Pipo is dreaming.';
    return 'Pipo is awake.';
  });

  function cap(s: string): string {
    return s ? s.charAt(0).toUpperCase() + s.slice(1) : s;
  }

  let stripSummary = $derived(
    bleState.connected
      ? `${bleState.connectedDevice?.name || 'Pipo'} · Connected · ${cap(bleState.currentExpression)}`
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

<div class="h-dvh w-full bg-paper text-ink flex flex-col overflow-hidden">
  <!-- Clean opaque top bar -->
  <header
    class="shrink-0 z-30 bg-paper border-b border-edge/70"
    style="padding-top: env(safe-area-inset-top);"
  >
    <div class="mx-auto max-w-[1180px] px-4 md:px-6 h-16 flex items-center justify-between gap-3">
      <div class="flex items-center gap-2.5 min-w-0">
        <img src="{base}/logo.svg" alt="" class="h-8 w-8 shrink-0" />
        <span class="type-title font-bold text-ink">Pipo</span>
      </div>

      <div class="hidden md:flex items-center justify-center">
        <TopNav bind:activeTab disabled={bleState.otaRunning} onchange={handleTabChange} />
      </div>

      <div class="flex items-center gap-2 shrink-0">
        {#if bleState.connected || bleState.otaRunning}
          <PillButton
            variant="secondary"
            size="sm"
            disabled={bleState.otaRunning}
            onclick={() => void handleDisconnect()}
          >
            {bleState.otaRunning ? 'Updating…' : 'Disconnect'}
          </PillButton>
        {:else if activeTab !== 'face'}
          <PillButton
            variant="secondary"
            size="sm"
            disabled={bleState.connecting}
            onclick={() => (scanOpen = true)}
          >
            Find Pipo
          </PillButton>
        {/if}
      </div>
    </div>
  </header>

  <!-- Main workspace -->
  {#if !bleState.connected && activeTab === 'face'}
    <!-- Disconnected hero Butter card -->
    <main
      bind:this={mainScrollEl}
      class="flex-1 min-h-0 overflow-y-auto px-4 md:px-6 flex items-center justify-center py-6"
    >
      <div class="w-full max-w-[420px]">
        <Card tone="butter" class="p-6 md:p-8 space-y-6">
          <div class="flex justify-center pt-2 pb-1">
            <Blob
              shape={0}
              color="#FFFFFF"
              expression={bleState.connecting ? 'curious' : 'sleepy'}
              size={108}
              class="transition-transform duration-500 {wakingMoment ? 'translate-x-4 opacity-0' : ''}"
            />
          </div>

          <div class="space-y-1.5 text-left">
            <h1 class="type-hero text-[#141210]">Let's find Pipo.</h1>
            <p class="type-small text-[#141210]/75">
              Tap Pipo's head to wake its Bluetooth.
            </p>
          </div>

          {#if btIssue}
            <StatusBanner tone="info" surface="pastel" message={btIssue.message} />
          {:else if bleState.adapterState === 'Off'}
            <StatusBanner
              tone="error"
              surface="pastel"
              message="Bluetooth is off. Turn it on to find Pipo."
            />
          {:else if bleState.connectError}
            <StatusBanner tone="error" surface="pastel" message={bleState.connectError} />
          {/if}

          <PillButton
            fullWidth
            surface="pastel"
            accent="butter"
            disabled={bleState.connecting}
            onclick={() => (scanOpen = true)}
          >
            {btUnsupported ? 'More options' : bleState.connecting ? 'Connecting…' : 'Find Pipo'}
          </PillButton>
        </Card>
      </div>
    </main>
  {:else if isDesktop}
    <!-- Desktop 2-column studio layout: sticky live mirror + chips on left, scrollable controls on right -->
    <div class="flex-1 min-h-0 flex md:mx-auto md:w-full md:max-w-[1180px] md:px-6 md:pt-5 md:gap-10">
      <div class="w-[400px] shrink-0 space-y-4">
        <div class="flex items-center gap-3">
          <Blob
            shape={0}
            color={tabBlobColor[activeTab]}
            expression={bleState.connected ? (bleState.clockEnabled ? 'sleepy' : bleState.currentExpression) : 'sleepy'}
            size={42}
          />
          <div class="space-y-0.5 min-w-0">
            <h1 class="type-hero text-ink leading-tight">{heroLine}</h1>
            <p class="inline-flex items-center gap-2 type-small text-ink-muted">
              {#if bleState.connected}
                <span class="h-2 w-2 rounded-full bg-mint-strong shrink-0" aria-hidden="true"></span>
                <span>Connected · {bleState.connectedDevice?.name || 'Pipo'}</span>
              {:else if bleState.connecting}
                <span class="h-2 w-2 rounded-full bg-butter ring-1 ring-edge shrink-0" aria-hidden="true"></span>
                <span>Connecting…</span>
              {:else}
                <span class="h-2 w-2 rounded-full bg-track shrink-0" aria-hidden="true"></span>
                <span>Disconnected</span>
              {/if}
            </p>
          </div>
        </div>

        <div class="space-y-1.5">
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
            size="full"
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
          {#if bleState.connected}
            <p class="text-[12px] leading-4 text-ink-muted px-1">
              Drag to look · Double-tap to blink · Hold for all expressions
            </p>
          {/if}
        </div>

        <div class="flex flex-wrap items-center gap-2">
          {#each bleState.recentExpressions as expr (expr)}
            <Chip
              tone="butter"
              active={bleState.currentExpression === expr}
              pressed={bleState.currentExpression === expr}
              onclick={() => tapQuickExpression(expr)}
            >
              {cap(expr)}
            </Chip>
          {/each}
          <Chip tone="neutral" onclick={() => (expressionPickerOpen = true)}>
            <Plus class="w-3.5 h-3.5" strokeWidth={2} aria-hidden="true" />
            <span>All</span>
          </Chip>
        </div>
      </div>

      <main
        bind:this={mainScrollEl}
        class="flex-1 min-h-0 overflow-y-auto overscroll-y-contain pr-1 pb-10 max-w-[680px]"
      >
        {#if activeTab === 'face'}
          <FaceTab bind:expressionPickerOpen />
        {:else if activeTab === 'moves'}
          <MovesTab />
        {:else if activeTab === 'clock'}
          <ClockTab />
        {:else}
          <DeviceTab {themePref} onThemeChange={handleThemeChange} />
        {/if}
      </main>
    </div>
  {:else}
    <!-- Phone (< 768px) layout -->
    <div class="flex-1 min-h-0 flex flex-col">
      {#if isCompactStrip}
        <div class="shrink-0 bg-paper px-4 pt-2 pb-1">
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
            size="strip"
            stripLabel={stripSummary}
            onStripClick={() => {
              activeTab = 'face';
              handleTabChange();
            }}
          />
        </div>
      {/if}

      <main
        bind:this={mainScrollEl}
        class="flex-1 min-h-0 overflow-y-auto overscroll-y-contain px-4 pt-2 pb-8 space-y-3.5"
      >
        {#if activeTab === 'face'}
          <div class="flex items-center gap-3">
            <Blob
              shape={0}
              color="var(--color-butter)"
              expression={bleState.connected ? (bleState.clockEnabled ? 'sleepy' : bleState.currentExpression) : 'sleepy'}
              size={40}
            />
            <div class="space-y-0.5 min-w-0">
              <h1 class="type-hero text-ink leading-tight">{heroLine}</h1>
              <p class="inline-flex items-center gap-2 type-small text-ink-muted">
                {#if bleState.connected}
                  <span class="h-2 w-2 rounded-full bg-mint-strong shrink-0" aria-hidden="true"></span>
                  <span>Connected · {bleState.connectedDevice?.name || 'Pipo'}</span>
                {:else if bleState.connecting}
                  <span class="h-2 w-2 rounded-full bg-butter ring-1 ring-edge shrink-0" aria-hidden="true"></span>
                  <span>Connecting…</span>
                {:else}
                  <span class="h-2 w-2 rounded-full bg-track shrink-0" aria-hidden="true"></span>
                  <span>Disconnected</span>
                {/if}
              </p>
            </div>
          </div>

          <div class="sticky top-0 z-20 bg-paper pb-1 -mx-4 px-4">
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
              size="full"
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
          </div>

          <div class="flex items-center gap-2 overflow-x-auto pb-0.5 pipo-no-scrollbar">
            {#each bleState.recentExpressions as expr (expr)}
              <Chip
                tone="butter"
                active={bleState.currentExpression === expr}
                pressed={bleState.currentExpression === expr}
                onclick={() => tapQuickExpression(expr)}
              >
                {cap(expr)}
              </Chip>
            {/each}
            <Chip tone="neutral" onclick={() => (expressionPickerOpen = true)}>
              <Plus class="w-3.5 h-3.5" strokeWidth={2} aria-hidden="true" />
              <span>All</span>
            </Chip>
          </div>

          <FaceTab bind:expressionPickerOpen />
        {:else if activeTab === 'moves'}
          <div class="flex items-center gap-2.5">
            <Blob shape={1} color="var(--color-blossom)" expression={bleState.currentExpression} size={32} />
            <h1 class="type-hero text-ink">Moves</h1>
          </div>

          <div class="pb-1">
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
          </div>

          <MovesTab />
        {:else if activeTab === 'clock'}
          <div class="flex items-center gap-2.5">
            <Blob shape={2} color="var(--color-mint)" expression={bleState.clockEnabled ? 'sleepy' : 'happy'} size={32} />
            <h1 class="type-hero text-ink">Clock</h1>
          </div>
          <ClockTab />
        {:else}
          <div class="flex items-center gap-2.5">
            <Blob shape={3} color="var(--color-sky)" expression={bleState.currentExpression} size={32} />
            <h1 class="type-hero text-ink">Device</h1>
          </div>
          <DeviceTab {themePref} onThemeChange={handleThemeChange} />
        {/if}
      </main>
    </div>
  {/if}

  {#if !isDesktop}
    <TabBar bind:activeTab disabled={bleState.otaRunning} onchange={handleTabChange} />
  {/if}
</div>

<Toast />
<ScanSheet bind:open={scanOpen} />
