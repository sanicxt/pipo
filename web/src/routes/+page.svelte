<script lang="ts">
  import { fly, slide } from "svelte/transition";
  import { onMount } from "svelte";
  import MasterBackground from "$lib/components/MasterBackground.svelte";
  import AnimatedTabs from "$lib/components/AnimatedTabs.svelte";
  
  import Wifi from "lucide-svelte/icons/wifi";
  import Moon from "lucide-svelte/icons/moon";
  import Sun from "lucide-svelte/icons/sun";

  // Components
  import ExpressionGrid from "$lib/components/ExpressionGrid.svelte";
  import MouthControls from "$lib/components/MouthControls.svelte";
  import ActionButtons from "$lib/components/ActionButtons.svelte";
  import LookPad from "$lib/components/LookPad.svelte";
  import ShufflePanel from "$lib/components/ShufflePanel.svelte";
  import AppearanceSettings from "$lib/components/AppearanceSettings.svelte";
  import DisplaySettings from "$lib/components/DisplaySettings.svelte";
  import GestureManager from "$lib/components/GestureManager.svelte";
  import GestureSettings from "$lib/components/GestureSettings.svelte";
  import GestureCalibration from "$lib/components/GestureCalibration.svelte";
  import PowerSettings from "$lib/components/PowerSettings.svelte";
  import BreathingControl from "$lib/components/BreathingControl.svelte";
  import ClockSettings from "$lib/components/ClockSettings.svelte";
  import NotificationSettings from "$lib/components/NotificationSettings.svelte";
  import HardwareStatusPanel from "$lib/components/HardwareStatusPanel.svelte";
  import WifiSettings from "$lib/components/WifiSettings.svelte";
  import Alert from "$lib/components/Alert.svelte";
  import OtaPanel from "$lib/components/OtaPanel.svelte";
  
  import {
    getConnected,
    getConnecting,
    getConnectError,
    getOtaRunning,
    getLastStatus,
    getLastGesture,
    connect,
    disconnect,
    bleState,
  } from "$lib/ble.svelte";

  let activeTab = $state("home");
  let isDarkMode = $state(false);
  let settingsActive = $state('appearance');

  function settingsToggle(id: string) {
    settingsActive = settingsActive === id ? '' : id;
  }

  onMount(() => {
    // Default to the light cream look. Dark is opt-in via the toggle, persisted
    // in localStorage; the OS color scheme is intentionally ignored.
    const saved = localStorage.getItem("pipo-theme");
    isDarkMode = saved === "dark";
    document.documentElement.classList.toggle("dark", isDarkMode);
    document.documentElement.classList.toggle("light", !isDarkMode);
  });

  function toggleDarkMode() {
    isDarkMode = !isDarkMode;
    document.documentElement.classList.toggle("dark", isDarkMode);
    document.documentElement.classList.toggle("light", !isDarkMode);
    localStorage.setItem("pipo-theme", isDarkMode ? "dark" : "light");
  }

  async function handleConnect() {
    // Never allow disconnect while an OTA flash is in progress.
    if (getOtaRunning()) return;
    if (getConnected()) {
      await disconnect();
    } else {
      bleState.connectError = '';
      await connect();
    }
  }

  // Warn before refresh/close while OTA flashing is in progress, so the
  // user can't accidentally abort a firmware update mid-transfer.
  onMount(() => {
    const onBeforeUnload = (e: BeforeUnloadEvent) => {
      if (getOtaRunning()) {
        e.preventDefault();
        e.returnValue = 'Firmware update in progress. Leave the page?';
      }
    };
    window.addEventListener('beforeunload', onBeforeUnload);
    return () => window.removeEventListener('beforeunload', onBeforeUnload);
  });
</script>

<svelte:head>
  <title>Pipo OS</title>
</svelte:head>

<div class="min-h-screen bg-paper text-ink font-sans selection:bg-bento-pink overflow-x-hidden">
  <MasterBackground />

  <main class="relative z-10 min-h-screen overflow-y-auto pb-32">
    <div class="p-4 md:p-8 max-w-7xl mx-auto relative">
      {#if getOtaRunning() && activeTab !== "ota"}
        <div class="absolute inset-0 z-30 bg-paper/80 backdrop-blur-sm rounded-3xl flex items-center justify-center">
          <div class="text-center space-y-3 p-8">
            <svg class="w-12 h-12 mx-auto animate-spin text-bento-blue" fill="none" viewBox="0 0 24 24">
              <circle class="opacity-25" cx="12" cy="12" r="10" stroke="currentColor" stroke-width="4"/>
              <path class="opacity-75" fill="currentColor" d="M4 12a8 8 0 018-8v8z"/>
            </svg>
            <p class="font-display text-lg uppercase">Flashing Firmware</p>
            <p class="text-sm font-bold opacity-70">Keep this page open until the device reboots</p>
          </div>
        </div>
      {/if}
      
      <!-- Top Bento Header -->
      <header class="bento-card bg-bento-pink p-4 sm:p-5 mb-8 flex flex-col sm:flex-row justify-between items-start sm:items-center gap-4">
        <div class="flex items-center gap-3 sm:gap-4 w-full sm:w-auto">
          <div class="w-12 h-12 sm:w-14 sm:h-14 shrink-0 bg-bento-peach border-2 border-bento-border rounded-2xl flex items-center justify-center shadow-[2px_2px_0px_0px_var(--color-bento-border)]">
             <!-- Simplified smiling robot avatar -->
             <svg class="w-7 h-7 sm:w-8 sm:h-8 text-ink" viewBox="0 0 24 24">
                <!-- Antennae -->
                <path d="M6 6V4 M18 6V4" stroke="currentColor" stroke-width="2" stroke-linecap="round" />
                <!-- Head -->
                <rect x="3" y="6" width="18" height="12" rx="3" fill="var(--color-paper)" stroke="currentColor" stroke-width="2" />
                <!-- Eyes -->
                <circle cx="8" cy="11.5" r="1.5" fill="currentColor" />
                <circle cx="16" cy="11.5" r="1.5" fill="currentColor" />
                <!-- Smile -->
                <path d="M10 14.5 Q12 16 14 14.5" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" />
             </svg>
          </div>
          <div>
            <h1 class="font-display text-2xl sm:text-3xl uppercase tracking-tight leading-none mb-1">Pipo OS</h1>
            <div class="flex items-center gap-2">
              {#if getConnected()}
                <span class="w-2.5 h-2.5 sm:w-3 sm:h-3 bg-bento-green border-2 border-bento-border rounded-full animate-pulse-scale"></span>
                <span class="text-xs sm:text-sm font-bold">Connected</span>
              {:else if getConnecting()}
                <span class="w-2.5 h-2.5 sm:w-3 sm:h-3 border-2 border-bento-border rounded-full animate-spin border-t-transparent"></span>
                <span class="text-xs sm:text-sm font-bold">Connecting…</span>
              {:else}
                <span class="w-2.5 h-2.5 sm:w-3 sm:h-3 bg-bento-pink border-2 border-bento-border rounded-full"></span>
                <span class="text-xs sm:text-sm font-bold opacity-70">Disconnected</span>
              {/if}
            </div>
          </div>
        </div>

        <div class="flex items-center gap-3 w-full sm:w-auto">
            {#if getConnected() && getLastGesture()}
                <div class="hidden sm:flex bg-bento-yellow border-2 border-bento-border px-3 py-1 rounded-full">
                    <span class="font-bold text-sm">Gaze: {getLastGesture()}</span>
                </div>
            {/if}
            <button onclick={toggleDarkMode} class="bento-button rounded-xl bg-paper w-11 h-11 sm:w-12 sm:h-12 flex items-center justify-center text-ink shrink-0" aria-label="Toggle Dark Mode">
                {#if isDarkMode}
                    <Sun class="w-5 h-5" />
                {:else}
                    <Moon class="w-5 h-5" />
                {/if}
            </button>
            <button onclick={handleConnect} disabled={getConnecting() || getOtaRunning()} class="bento-button rounded-xl bg-bento-peach px-4 sm:px-6 h-11 sm:h-12 flex items-center justify-center gap-2 text-ink flex-1 sm:flex-none disabled:opacity-50 disabled:cursor-not-allowed">
                {#if getConnecting()}
                    <span class="w-4 h-4 sm:w-5 sm:h-5 border-2 border-ink border-t-transparent rounded-full animate-spin"></span>
                    <span class="font-bold text-sm sm:text-base uppercase tracking-wide">Connecting…</span>
                {:else if getOtaRunning()}
                    <span class="w-4 h-4 sm:w-5 sm:h-5 border-2 border-ink border-t-transparent rounded-full animate-spin"></span>
                    <span class="font-bold text-sm sm:text-base uppercase tracking-wide">Flashing…</span>
                {:else}
                    <Wifi class="w-4 h-4 sm:w-5 sm:h-5" />
                    <span class="font-bold text-sm sm:text-base uppercase tracking-wide">{getConnected() ? 'Connected' : 'Connect'}</span>
                {/if}
            </button>
        </div>
      </header>

      {#if activeTab === "home"}
        <div in:fly={{ y: 20, duration: 300 }} class="grid grid-cols-1 md:grid-cols-2 lg:grid-cols-4 gap-6">
          
          <!-- Expressions (Spans 2 columns) -->
          <div class="bento-card bg-bento-pink p-6 lg:col-span-2">
             <div class="mb-4 border-b-2 border-bento-border pb-2">
                <h2 class="font-display text-xl uppercase">Expressions</h2>
                <p class="text-sm font-bold opacity-80">Tap to trigger</p>
             </div>
             <!-- The nested component will be updated next to remove its inner backgrounds -->
             <ExpressionGrid />
          </div>

          <!-- Quick Actions -->
          <div class="bento-card bg-bento-yellow p-6 md:col-span-1">
             <div class="mb-4 border-b-2 border-bento-border pb-2">
                 <h2 class="font-display text-xl uppercase">Quick Actions</h2>
                 <p class="text-sm font-bold opacity-80">Overrides</p>
             </div>
             <ActionButtons />
          </div>

          <!-- Gaze Control -->
          <div class="bento-card bg-bento-green p-6 md:col-span-1 lg:row-span-2 flex flex-col">
             <div class="mb-4 border-b-2 border-bento-border pb-2">
                 <h2 class="font-display text-xl uppercase">Gaze Control</h2>
                 <p class="text-sm font-bold opacity-80">Drag to look</p>
             </div>
             <div class="flex-1 flex items-center justify-center">
                 <LookPad />
             </div>
          </div>

          <!-- Mouth Control Array -->
          <div class="bento-card bg-bento-blue p-6 lg:col-span-3">
             <div class="mb-4 border-b-2 border-bento-border pb-2">
                 <h2 class="font-display text-xl uppercase">Mouth Control</h2>
                 <p class="text-sm font-bold opacity-80">Shape & Type</p>
             </div>
             <MouthControls />
          </div>

        </div>
      {:else if activeTab === "settings"}
        <div in:fly={{ y: 20, duration: 300 }} class="space-y-4">
          <!-- Appearance -->
          <button
            onclick={() => settingsToggle('appearance')}
            aria-expanded={settingsActive === 'appearance'}
            class="bento-card w-full flex items-center justify-between px-5 py-3 bg-paper hover:shadow-[2px_2px_0px_0px_var(--color-bento-border)] transition-all"
          >
            <div class="flex items-center gap-3">
              <span class="font-display text-sm uppercase tracking-widest">Appearance</span>
              {#if settingsActive !== 'appearance'}
                <span class="text-[10px] font-bold text-ink/30 uppercase">Shuffle · Eyes · Breathing</span>
              {/if}
            </div>
            <svg class="w-4 h-4 text-ink transition-transform duration-200 {settingsActive === 'appearance' ? 'rotate-180' : ''}" fill="none" stroke="currentColor" viewBox="0 0 24 24">
              <path stroke-linecap="round" stroke-linejoin="round" stroke-width="2" d="M19 9l-7 7-7-7" />
            </svg>
          </button>
          {#if settingsActive === 'appearance'}
            <div transition:slide={{ duration: 200 }} class="space-y-4">
              <div class="grid grid-cols-1 md:grid-cols-2 gap-4">
                <ShufflePanel />
                <BreathingControl />
              </div>
              <AppearanceSettings />
            </div>
          {/if}

          <!-- Display & System -->
          <button
            onclick={() => settingsToggle('system')}
            aria-expanded={settingsActive === 'system'}
            class="bento-card w-full flex items-center justify-between px-5 py-3 bg-paper hover:shadow-[2px_2px_0px_0px_var(--color-bento-border)] transition-all"
          >
            <div class="flex items-center gap-3">
              <span class="font-display text-sm uppercase tracking-widest">Display & System</span>
              {#if settingsActive !== 'system'}
                <span class="text-[10px] font-bold text-ink/30 uppercase">OLED · Clock · Power</span>
              {/if}
            </div>
            <svg class="w-4 h-4 text-ink transition-transform duration-200 {settingsActive === 'system' ? 'rotate-180' : ''}" fill="none" stroke="currentColor" viewBox="0 0 24 24">
              <path stroke-linecap="round" stroke-linejoin="round" stroke-width="2" d="M19 9l-7 7-7-7" />
            </svg>
          </button>
          {#if settingsActive === 'system'}
            <div transition:slide={{ duration: 200 }} class="space-y-4">
              <div class="grid grid-cols-1 md:grid-cols-2 gap-4">
                <DisplaySettings />
                <ClockSettings />
              </div>
              <PowerSettings />
              <NotificationSettings />
              <GestureSettings />
              <WifiSettings />
              <HardwareStatusPanel />
            </div>
          {/if}
        </div>
      {:else if activeTab === "gestures"}
        <div in:fly={{ y: 20, duration: 300 }} class="space-y-6">
          <GestureManager />
          <GestureCalibration />
        </div>
      {:else if activeTab === "ota"}
        <div in:fly={{ y: 20, duration: 300 }} class="max-w-2xl mx-auto">
          <OtaPanel />
        </div>
      {/if}

      <!-- Bottom Spacer -->
      <div class="h-32"></div>
    </div>
  </main>

  <!-- Navigation Tabs -->
  <div class="fixed bottom-8 left-1/2 -translate-x-1/2 z-50 pointer-events-none">
    <div class="pointer-events-auto">
      <AnimatedTabs
        bind:activeTab
        disabled={getOtaRunning()}
        tabs={[
          { id: "home", title: "Home" },
          { id: "settings", title: "Settings" },
          { id: "gestures", title: "Gestures" },
          { id: "ota", title: "Update" },
        ]}
      />
    </div>
  </div>
</div>

{#if getConnectError()}
  <div class="fixed bottom-4 right-4 z-50 max-w-[calc(100vw-2rem)] sm:max-w-sm" transition:slide="{{ duration: 200 }}">
    <Alert variant="error" ondismiss={() => bleState.connectError = ''}>
      <p class="text-sm font-bold text-ink break-words">{getConnectError()}</p>
    </Alert>
  </div>
{/if}
