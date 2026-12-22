<script lang="ts">
  import ChevronDown from 'lucide-svelte/icons/chevron-down';
  import ChevronRight from 'lucide-svelte/icons/chevron-right';
  import Blob from '$lib/components/Blob.svelte';
  import Card from '$lib/components/ui/Card.svelte';
  import SettingsGroup from '$lib/components/ui/SettingsGroup.svelte';
  import SettingsRow from '$lib/components/ui/SettingsRow.svelte';
  import SliderRow from '$lib/components/ui/SliderRow.svelte';
  import Chip from '$lib/components/ui/Chip.svelte';
  import Toggle from '$lib/components/ui/Toggle.svelte';
  import PillButton from '$lib/components/ui/PillButton.svelte';
  import ActivityList from '$lib/components/ui/ActivityList.svelte';
  import Sheet from '$lib/components/ui/Sheet.svelte';
  import {
    bleState,
    sendCommand,
    logActivity,
    setGestureMatching,
    setGestureInverted,
    setGestureReactionTime,
    setGestureConfidence,
    setGestureCooldown,
    setGestureShakeThreshold,
    setGesturePatThreshold,
    setGestureSwipeThreshold,
    setGestureTouchThreshold,
    setGesturePickupTiltDeg,
    gestureSupported,
    gestureBadge,
    startCalibration,
    abortCalibration,
    pollCalibrationStatus,
    resetCalibrationState,
  } from '$lib/ble.svelte';
  import { showToast } from '$lib/toast.svelte';

  const expressions = [
    'happy', 'sad', 'angry', 'love',
    'surprised', 'confused', 'sleepy', 'curious',
    'nervous', 'knocked', 'glee', 'worried',
    'focused', 'annoyed', 'skeptic', 'frustrated',
    'unimpressed', 'suspicious', 'squint', 'furious',
    'scared', 'awe', 'joy', 'serene', 'squeeze', 'blank', 'sparkle',
    'blink', 'wink', 'uwu', 'xd', 'neutral',
  ];

  const gestureSlots = [
    { name: 'pat', label: 'Pat', description: 'Tap the head', calTip: 'Rest a finger on the touch sensor, then tap the top repeatedly.' },
    { name: 'shake', label: 'Shake', description: 'Shake side to side', calTip: 'Hold Pipo still, then shake side to side.' },
    { name: 'swipe', label: 'Swipe', description: 'Horizontal nudge', calTip: 'Rest a finger on the touch sensor, then nudge horizontally.' },
    { name: 'pickup', label: 'Pick up', description: 'Lift or tilt upward', calTip: 'Leave Pipo on the desk, then lift and tilt it upward.' },
  ];

  let activeGestureName = $state<string | null>(null);
  let gestureSheetOpen = $state(false);
  let advancedOpen = $state(false);
  let pollInterval: ReturnType<typeof setInterval> | null = null;

  function openGestureSheet(name: string) {
    activeGestureName = name;
    gestureSheetOpen = true;
  }

  let mappings = $derived.by(() => {
    return gestureSlots.map((slot, idx) => {
      const found = bleState.gestureMappings.find((m) => m.name === slot.name);
      return {
        ...slot,
        index: idx,
        action: found?.action ?? '',
      };
    });
  });

  let activeSlot = $derived(
    gestureSlots.find((s) => s.name === activeGestureName) ?? null,
  );

  let activeMapping = $derived(
    mappings.find((m) => m.name === activeGestureName) ?? null,
  );

  let isCalibrating = $derived(
    bleState.calPhase === 'wait' || bleState.calPhase === 'capturing',
  );

  let calPercent = $derived.by(() => {
    if (bleState.calPhase === 'wait') return 12;
    if (bleState.calPhase === 'capturing') {
      return 12 + Math.min(88, (bleState.calCaptureMs / 3000) * 88);
    }
    if (bleState.calPhase === 'complete') return 100;
    return 0;
  });

  function cap(s: string): string {
    if (!s) return 'None';
    if (s.toLowerCase() === 'xd') return 'XD';
    return s.charAt(0).toUpperCase() + s.slice(1);
  }

  function stopPolling() {
    if (pollInterval) {
      clearInterval(pollInterval);
      pollInterval = null;
    }
  }

  function startPolling() {
    stopPolling();
    pollInterval = setInterval(async () => {
      if (typeof document !== 'undefined' && document.hidden) return;
      if (
        bleState.connected &&
        (bleState.calPhase === 'wait' || bleState.calPhase === 'capturing')
      ) {
        await pollCalibrationStatus();
      } else {
        stopPolling();
      }
    }, 150);
  }

  $effect(() => {
    if (bleState.calPhase === 'complete') {
      logActivity(`Calibrated ${cap(bleState.calGesture)}`, 'moves');
    }
    if (
      bleState.connected &&
      (bleState.calPhase === 'wait' || bleState.calPhase === 'capturing')
    ) {
      startPolling();
    } else {
      stopPolling();
    }
    return () => stopPolling();
  });

  async function toggleMatching(next: boolean) {
    setGestureMatching(next);
    if (bleState.connected) {
      await sendCommand(`gm=${next ? 1 : 0}`);
      showToast(next ? 'Gestures on' : 'Gestures off', 'info');
    }
  }

  async function toggleInverted(next: boolean) {
    setGestureInverted(next);
    if (bleState.connected) {
      await sendCommand(`ginv=${next ? 1 : 0}`);
      showToast(next ? 'Inverted mount on' : 'Inverted mount off', 'info');
    }
  }

  const GESTURE_INDEX: Record<string, number> = { pat: 0, shake: 1, swipe: 2, pickup: 3 };

  async function assignReaction(gestureName: string, action: string) {
    if (!bleState.connected) return;
    const slotLabel = gestureSlots.find((s) => s.name === gestureName)?.label ?? cap(gestureName);
    const existing = bleState.gestureMappings.find((m) => m.name === gestureName);
    if (existing) {
      bleState.gestureMappings = bleState.gestureMappings.map((m) =>
        m.name === gestureName ? { ...m, action } : m,
      );
    } else {
      bleState.gestureMappings = [...bleState.gestureMappings, { name: gestureName, action }];
    }
    const idx = GESTURE_INDEX[gestureName] ?? 0;
    await sendCommand(`ga=${idx}:${action}`);
    await new Promise((r) => setTimeout(r, 80));
    await sendCommand('s:');
    showToast(`${slotLabel} → ${action ? cap(action) : 'None'}`);
  }

  function calPhaseLabel(phase: string): string {
    switch (phase) {
      case 'wait':
        return 'Waiting for movement…';
      case 'capturing':
        return 'Capturing…';
      case 'complete':
        return 'Calibration complete';
      case 'timeout':
        return 'No movement detected';
      default:
        return 'Ready';
    }
  }
</script>

<div class="space-y-4">
  <!-- Clean 2x2 Gesture reaction cards (no double badge/blob clutter) -->
  <section class="space-y-1.5">
    <h2 class="type-label text-ink-muted px-1">Reactions</h2>
    <div class="grid grid-cols-2 gap-3">
      {#each mappings as slot (slot.name)}
        {@const supported = gestureSupported(slot.name)}
        {@const badgeText = gestureBadge(slot.name)}
        <button
          type="button"
          disabled={!supported}
          onclick={() => openGestureSheet(slot.name)}
          class="pipo-pressable rounded-[22px] bg-card border border-edge/80 shadow-(--pipo-shadow) p-3.5 text-left flex flex-col justify-between gap-3 hover:border-ink/25 disabled:opacity-45 disabled:cursor-not-allowed"
        >
          <div class="flex items-start justify-between gap-2 w-full">
            <Blob
              shape={(slot.index % 4) as 0 | 1 | 2 | 3}
              color="var(--color-blossom)"
              expression={slot.action || 'neutral'}
              size={44}
            />
            <ChevronRight class="w-4 h-4 text-ink-muted/75 mt-1 shrink-0" strokeWidth={1.75} aria-hidden="true" />
          </div>

          <div class="min-w-0 w-full space-y-0.5">
            <div class="text-[15px] leading-5 font-semibold text-ink truncate">{slot.label}</div>
            <div class="type-small truncate {slot.action ? 'text-ink font-medium' : 'text-ink-muted'}">
              {#if badgeText}
                {badgeText}
              {:else if slot.action}
                → {cap(slot.action)}
              {:else}
                Tap to assign
              {/if}
            </div>
            <div class="text-[12px] leading-4 text-ink-muted truncate">{slot.description}</div>
          </div>
        </button>
      {/each}
    </div>
  </section>

  <!-- Primary detection toggles -->
  <SettingsGroup label="Detection">
    <SettingsRow
      title="React to gestures"
      description="Pat, shake, swipe and pick up"
    >
      {#snippet trailing()}
        <Toggle
          checked={bleState.gestureMatching}
          disabled={!bleState.connected}
          label="React to gestures"
          onchange={toggleMatching}
        />
      {/snippet}
    </SettingsRow>

    <SettingsRow
      title="Inverted mount"
      description="Flip if mounted upside down"
    >
      {#snippet trailing()}
        <Toggle
          checked={bleState.gestureInverted}
          disabled={!bleState.connected}
          label="Inverted mount"
          onchange={toggleInverted}
        />
      {/snippet}
    </SettingsRow>
  </SettingsGroup>

  <!-- Sensitivity tuning with collapsible Advanced thresholds -->
  <Card label="Sensitivity" class="space-y-4">
    <SliderRow
      label="Confidence"
      description="Minimum match score before reacting"
      valueText={`${bleState.gestureConfidence}%`}
      color="blossom"
      min={20}
      max={95}
      step={5}
      disabled={!bleState.connected}
      value={bleState.gestureConfidence}
      oninput={(v) => setGestureConfidence(v)}
      onchange={(v) => void sendCommand(`gcf=${v}`)}
    />

    <div class="pt-3 border-t border-edge/80">
      <SliderRow
        label="Reaction time"
        valueText={`${(bleState.gestureReactionTime / 1000).toFixed(1)} s`}
        color="blossom"
        min={500}
        max={5000}
        step={250}
        disabled={!bleState.connected}
        value={bleState.gestureReactionTime}
        oninput={(v) => setGestureReactionTime(v)}
        onchange={(v) => void sendCommand(`grt=${v}`)}
      />
    </div>

    <div class="pt-3 border-t border-edge/80">
      <SliderRow
        label="Cooldown"
        valueText={`${(bleState.gestureCooldown / 1000).toFixed(1)} s`}
        color="blossom"
        min={500}
        max={5000}
        step={250}
        disabled={!bleState.connected}
        value={bleState.gestureCooldown}
        oninput={(v) => setGestureCooldown(v)}
        onchange={(v) => void sendCommand(`gcd=${v}`)}
      />
    </div>

    <div class="pt-2 border-t border-edge/80">
      <button
        type="button"
        aria-expanded={advancedOpen}
        onclick={() => (advancedOpen = !advancedOpen)}
        class="pipo-pressable w-full py-1.5 flex items-center justify-between gap-2 text-left"
      >
        <span class="type-small font-medium text-ink">Advanced thresholds</span>
        <ChevronDown
          class="w-4 h-4 text-ink-muted transition-transform {advancedOpen ? 'rotate-180' : ''}"
          strokeWidth={1.75}
          aria-hidden="true"
        />
      </button>

      {#if advancedOpen}
        <div class="pt-3 grid grid-cols-1 md:grid-cols-2 gap-4">
          <SliderRow
            label="Shake threshold"
            valueText={String(bleState.gestureShakeThreshold)}
            color="blossom"
            min={50}
            max={400}
            step={10}
            disabled={!bleState.connected}
            value={bleState.gestureShakeThreshold}
            oninput={(v) => setGestureShakeThreshold(v)}
            onchange={(v) => void sendCommand(`gst=${v}`)}
          />

          <SliderRow
            label="Pat threshold"
            valueText={bleState.gesturePatThreshold.toFixed(2)}
            color="blossom"
            min={0.1}
            max={1.0}
            step={0.02}
            disabled={!bleState.connected}
            value={bleState.gesturePatThreshold}
            oninput={(v) => setGesturePatThreshold(v)}
            onchange={(v) => void sendCommand(`gpt=${v.toFixed(2)}`)}
          />

          <SliderRow
            label="Swipe threshold"
            valueText={bleState.gestureSwipeThreshold.toFixed(2)}
            color="blossom"
            min={0.1}
            max={1.0}
            step={0.02}
            disabled={!bleState.connected}
            value={bleState.gestureSwipeThreshold}
            oninput={(v) => setGestureSwipeThreshold(v)}
            onchange={(v) => void sendCommand(`gvt=${v.toFixed(2)}`)}
          />

          <SliderRow
            label="Touch delta"
            valueText={bleState.gestureTouchThreshold.toFixed(2)}
            color="blossom"
            min={0.02}
            max={0.25}
            step={0.01}
            disabled={!bleState.connected}
            value={bleState.gestureTouchThreshold}
            oninput={(v) => setGestureTouchThreshold(v)}
            onchange={(v) => void sendCommand(`gtt=${v.toFixed(2)}`)}
          />

          <div class="md:col-span-2">
            <SliderRow
              label="Pickup tilt"
              valueText={`${bleState.gesturePickupTiltDeg}°`}
              color="blossom"
              min={15}
              max={60}
              step={5}
              disabled={!bleState.connected}
              value={bleState.gesturePickupTiltDeg}
              oninput={(v) => setGesturePickupTiltDeg(v)}
              onchange={(v) => void sendCommand(`gtd=${v}`)}
            />
          </div>
        </div>
      {/if}
    </div>
  </Card>

  <ActivityList
    entries={bleState.activityLog}
    title="Gesture log"
    filter="moves"
    limit={5}
    emptyText="Pat, shake, or swipe Pipo to see gestures here."
  />
</div>

<!-- Combined Gesture picker + Calibration sheet -->
<Sheet
  bind:open={gestureSheetOpen}
  title={activeSlot ? activeSlot.label : 'Gesture'}
  description={activeSlot ? activeSlot.description : undefined}
  offlineNotice={!bleState.connected}
>
  {#if activeSlot && activeMapping}
    <Card label="Reaction expression">
      <div class="flex flex-wrap gap-2">
        <Chip
          tone="blossom"
          active={activeMapping.action === ''}
          disabled={!bleState.connected}
          onclick={() => assignReaction(activeMapping.name, '')}
        >
          None
        </Chip>
        {#each expressions as expr (expr)}
          <Chip
            tone="blossom"
            active={activeMapping.action === expr}
            disabled={!bleState.connected}
            onclick={() => assignReaction(activeMapping.name, expr)}
          >
            {cap(expr)}
          </Chip>
        {/each}
      </div>
    </Card>

    <Card label="Calibrate {activeSlot.label.toLowerCase()}" class="space-y-4">
      <p class="type-small text-ink-muted">{activeSlot.calTip}</p>

      {#if bleState.calGesture === activeSlot.name && bleState.calPhase !== 'idle'}
        <div class="space-y-2">
          <div class="flex items-center justify-between type-small">
            <span class="font-medium text-ink">{calPhaseLabel(bleState.calPhase)}</span>
            <span class="type-numeric text-ink-muted">
              {bleState.calPeak.toFixed(2)} · {bleState.calSamples} samples
            </span>
          </div>
          <div class="h-2 w-full overflow-hidden rounded-full bg-track">
            <div
              class="h-full transition-all duration-150 {bleState.calPhase === 'timeout'
                ? 'bg-err'
                : bleState.calPhase === 'complete'
                  ? 'bg-mint-strong'
                  : 'bg-blossom'}"
              style="width: {calPercent}%"
            ></div>
          </div>
          {#if bleState.calPhase === 'complete'}
            <p class="type-small text-ink font-medium">
              Threshold updated: {bleState.calOldThreshold.toFixed(2)} → {bleState.calNewThreshold.toFixed(2)}
            </p>
          {/if}
        </div>
      {/if}

      {#if isCalibrating}
        <PillButton variant="secondary" fullWidth onclick={abortCalibration}>
          Cancel
        </PillButton>
      {:else}
        <PillButton
          fullWidth
          accent="blossom"
          disabled={!bleState.connected || !gestureSupported(activeSlot.name)}
          onclick={() => {
            resetCalibrationState();
            void startCalibration(activeSlot.name);
          }}
        >
          Calibrate {activeSlot.label.toLowerCase()}
        </PillButton>
      {/if}
    </Card>
  {/if}
</Sheet>
