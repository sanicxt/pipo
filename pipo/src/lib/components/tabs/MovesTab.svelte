<script lang="ts">
  import ChevronDown from 'lucide-svelte/icons/chevron-down';
  import ChevronRight from 'lucide-svelte/icons/chevron-right';
  import Hand from 'lucide-svelte/icons/hand';
  import FlipVertical from 'lucide-svelte/icons/flip-vertical-2';
  import { slide } from 'svelte/transition';
  import { cubicOut } from 'svelte/easing';
  import PipoBot from '$lib/components/PipoBot.svelte';
  import Card from '$lib/components/ui/Card.svelte';
  import SettingsGroup from '$lib/components/ui/SettingsGroup.svelte';
  import SettingsRow from '$lib/components/ui/SettingsRow.svelte';
  import SliderRow from '$lib/components/ui/SliderRow.svelte';
  import SegmentedControl from '$lib/components/ui/SegmentedControl.svelte';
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
    setSettingsTd,
  } from '$lib/ble.svelte';
  import { showToast } from '$lib/toast.svelte';
  import { rise, stagger } from '$lib/motion';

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

  type Preset = { value: number; label: string };

  // Presets cover the common cases; a value set elsewhere (older app, slider)
  // shows as an extra option instead of leaving nothing selected.
  function withCurrent(presets: Preset[], current: number, label: (v: number) => string): Preset[] {
    if (presets.some((p) => p.value === current)) return presets;
    return [...presets, { value: current, label: label(current) }].sort((a, b) => a.value - b.value);
  }

  const secs = (ms: number) => `${+(ms / 1000).toFixed(1)} s`;

  let sensitivityOptions = $derived(
    withCurrent(
      [
        { value: 85, label: 'Calm' },
        { value: 70, label: 'Balanced' },
        { value: 50, label: 'Eager' },
      ],
      bleState.gestureConfidence,
      (v) => `${v}%`,
    ),
  );
  let showForOptions = $derived(
    withCurrent([1000, 1500, 3000, 5000].map((v) => ({ value: v, label: secs(v) })), bleState.gestureReactionTime, secs),
  );
  let restOptions = $derived(
    withCurrent([500, 1000, 2000, 4000].map((v) => ({ value: v, label: secs(v) })), bleState.gestureCooldown, secs),
  );
  let holdOptions = $derived(
    withCurrent([1000, 2000, 3000, 5000].map((v) => ({ value: v, label: secs(v) })), bleState.settings.td, secs),
  );

  async function setConfidence(v: number) {
    setGestureConfidence(v);
    await sendCommand(`gcf=${v}`);
  }

  async function setShowFor(v: number) {
    setGestureReactionTime(v);
    await sendCommand(`grt=${v}`);
  }

  async function setRest(v: number) {
    setGestureCooldown(v);
    await sendCommand(`gcd=${v}`);
  }

  async function setHold(v: number) {
    setSettingsTd(v);
    await sendCommand(`set:td=${v}`);
  }

  // Bounce the card for a gesture Pipo just reported.
  let bumped = $state<string | null>(null);
  $effect(() => {
    // The effect also runs when the tab mounts; only animate a gesture that just happened.
    if (!bleState.lastGestureTs || Date.now() - bleState.lastGestureTs > 1000) return;
    const name = bleState.lastGesture.trim().toLowerCase();
    bumped = null;
    // Next frame, so the same gesture twice restarts the animation.
    const raf = requestAnimationFrame(() => (bumped = name));
    const t = setTimeout(() => (bumped = null), 750);
    return () => {
      cancelAnimationFrame(raf);
      clearTimeout(t);
    };
  });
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
      showToast(next ? 'Tilt reversed' : 'Tilt normal', 'info');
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

<div class="space-y-6">
  <!-- 2x2 gesture reaction tiles; a card bounces when Pipo reports its gesture -->
  <section class="space-y-2.5">
    <h2 class="type-section text-ink">Reactions</h2>
    <div class="grid grid-cols-2 gap-3">
      {#each mappings as slot, i (slot.name)}
        <button
          type="button"
          disabled={!gestureSupported(slot.name)}
          onclick={() => openGestureSheet(slot.name)}
          in:rise={{ delay: stagger(i, 50) }}
          class="pipo-pressable rounded-[24px] bg-card shadow-(--pipo-shadow) p-5 text-left flex flex-col justify-between gap-3 min-h-[150px] hover:bg-subtle disabled:opacity-45 disabled:cursor-not-allowed {bumped ===
          slot.name
            ? 'pipo-bump'
            : ''}"
        >
          <div class="flex items-start justify-between gap-2 w-full">
            <PipoBot variant="screen" expression={slot.action || 'neutral'} blink={false} size={72} />
            <ChevronRight class="w-4 h-4 text-ink-muted/75 mt-1 shrink-0" strokeWidth={2.2} aria-hidden="true" />
          </div>

          <div class="min-w-0 w-full space-y-0.5">
            <div class="text-[18px] leading-6 font-extrabold text-ink truncate">{slot.label}</div>
            <div class="text-[12px] leading-4 text-ink-muted truncate">{slot.description}</div>
            <div class="pt-1.5">
              <span
                class="inline-flex max-w-full h-7 items-center px-2.5 rounded-full text-[12px] font-bold truncate transition-colors duration-300 {slot.action &&
                !gestureBadge(slot.name)
                  ? 'bg-blossom text-[#2B171B]'
                  : 'bg-subtle text-ink-muted'}"
              >
                {#if gestureBadge(slot.name)}
                  {gestureBadge(slot.name)}
                {:else if slot.action}
                  → {cap(slot.action)}
                {:else}
                  Tap to assign
                {/if}
              </span>
            </div>
          </div>
        </button>
      {/each}
    </div>
  </section>

  <SettingsGroup label="Detection">
    <SettingsRow title="React to gestures" description="Pat, shake, swipe and pick up" accent="blossom">
      {#snippet leading()}
        <Hand class="w-[18px] h-[18px]" strokeWidth={2.2} />
      {/snippet}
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
      title="Reverse tilt"
      description="Only if Pipo looks up when you tilt it down"
      accent="blossom"
    >
      {#snippet leading()}
        <FlipVertical class="w-[18px] h-[18px]" strokeWidth={2.2} />
      {/snippet}
      {#snippet trailing()}
        <Toggle
          checked={bleState.gestureInverted}
          disabled={!bleState.connected}
          label="Reverse tilt"
          onchange={toggleInverted}
        />
      {/snippet}
    </SettingsRow>
  </SettingsGroup>

  <Card label="Sensitivity" class="space-y-4">
    <div class="space-y-3">
      <div>
        <div class="type-body font-bold text-ink">How easily Pipo reacts</div>
        <div class="type-small text-ink-muted">Eager reacts to lighter touches but may misfire.</div>
      </div>
      <SegmentedControl
        label="How easily Pipo reacts"
        accent="blossom"
        value={bleState.gestureConfidence}
        options={sensitivityOptions}
        disabled={!bleState.connected}
        onchange={(v) => void setConfidence(Number(v))}
      />
    </div>

    <div class="border-t border-edge/80">
      <button
        type="button"
        aria-expanded={advancedOpen}
        onclick={() => (advancedOpen = !advancedOpen)}
        class="pipo-pressable w-full pt-3.5 flex items-center justify-between gap-2 text-left"
      >
        <span class="type-body font-bold text-ink">Fine-tune</span>
        <ChevronDown
          class="w-4 h-4 text-ink-muted transition-transform duration-300 {advancedOpen ? 'rotate-180' : ''}"
          strokeWidth={2.2}
          aria-hidden="true"
        />
      </button>

      {#if advancedOpen}
        <div transition:slide={{ duration: 320, easing: cubicOut }}>
          <div class="pt-4 grid grid-cols-1 md:grid-cols-2 gap-4">
            <div class="md:col-span-2">
              <SliderRow
                label="Match confidence"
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
            </div>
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
        </div>
      {/if}
    </div>
  </Card>

  <Card label="Timing" class="space-y-5">
    <div class="space-y-3">
      <div>
        <div class="type-body font-bold text-ink">Show reaction for</div>
        <div class="type-small text-ink-muted">How long the reaction face stays up</div>
      </div>
      <SegmentedControl
        label="Show reaction for"
        accent="blossom"
        size="sm"
        value={bleState.gestureReactionTime}
        options={showForOptions}
        disabled={!bleState.connected}
        onchange={(v) => void setShowFor(Number(v))}
      />
    </div>
    <div class="space-y-3">
      <div>
        <div class="type-body font-bold text-ink">Rest between</div>
        <div class="type-small text-ink-muted">Pause before Pipo reacts again</div>
      </div>
      <SegmentedControl
        label="Rest between reactions"
        accent="blossom"
        size="sm"
        value={bleState.gestureCooldown}
        options={restOptions}
        disabled={!bleState.connected}
        onchange={(v) => void setRest(Number(v))}
      />
    </div>
  </Card>

  <Card label="Touch" class="space-y-3">
    <div>
      <div class="type-body font-bold text-ink">Hold to wake or sleep</div>
      <div class="type-small text-ink-muted">How long to hold Pipo's head</div>
    </div>
    <SegmentedControl
      label="Hold to wake or sleep"
      accent="blossom"
      size="sm"
      value={bleState.settings.td}
      options={holdOptions}
      disabled={!bleState.connected}
      onchange={(v) => void setHold(Number(v))}
    />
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
    <Card label="Reaction">
      <div class="grid grid-cols-4 gap-2">
        {#each ['', ...expressions] as expr (expr)}
          <button
            type="button"
            aria-pressed={activeMapping.action === expr}
            disabled={!bleState.connected}
            onclick={() => assignReaction(activeMapping.name, expr)}
            class="pipo-pressable flex flex-col items-center gap-1.5 rounded-[16px] p-1.5 pb-2 disabled:opacity-45 {activeMapping.action ===
            expr
              ? 'bg-plum text-plum-ink'
              : 'bg-card text-ink hover:bg-edge/50'}"
          >
            {#if expr}
              <PipoBot variant="screen" expression={expr} blink={false} class="w-full h-auto" />
            {:else}
              <span aria-hidden="true" class="grid w-full aspect-[132/70] place-items-center rounded-[10px] bg-[#0E1018] text-[#F6A8C6]/60 text-[11px] font-bold">
                Off
              </span>
            {/if}
            <span class="text-[11px] leading-4 font-bold truncate max-w-full">{expr ? cap(expr) : 'None'}</span>
          </button>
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
