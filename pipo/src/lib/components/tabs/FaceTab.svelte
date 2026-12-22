<script lang="ts">
  import Wind from 'lucide-svelte/icons/wind';
  import Shuffle from 'lucide-svelte/icons/shuffle';
  import Card from '$lib/components/ui/Card.svelte';
  import SettingsGroup from '$lib/components/ui/SettingsGroup.svelte';
  import SettingsRow from '$lib/components/ui/SettingsRow.svelte';
  import SliderRow from '$lib/components/ui/SliderRow.svelte';
  import Tile from '$lib/components/ui/Tile.svelte';
  import Chip from '$lib/components/ui/Chip.svelte';
  import Toggle from '$lib/components/ui/Toggle.svelte';
  import DualRangeSlider from '$lib/components/ui/DualRangeSlider.svelte';
  import PillButton from '$lib/components/ui/PillButton.svelte';
  import ActivityList from '$lib/components/ui/ActivityList.svelte';
  import Sheet from '$lib/components/ui/Sheet.svelte';
  import {
    bleState,
    sendCommand,
    setBreathingEnabled,
    setBreathingIntensity,
    setBreathingSpeed,
    setShuffleEnabled,
    setShuffleExprMin,
    setShuffleExprMax,
    setShuffleNeutralMin,
    setShuffleNeutralMax,
  } from '$lib/ble.svelte';
  import { triggerHaptic } from '$lib/platform';
  import { faceSvgPath } from '$lib/oled-renderer';
  import { showToast } from '$lib/toast.svelte';

  interface Props {
    expressionPickerOpen: boolean;
  }

  let { expressionPickerOpen = $bindable(false) }: Props = $props();

  let breathingSheetOpen = $state(false);
  let shuffleSheetOpen = $state(false);
  let mouthAnimDuration = $state(1000);
  let exprCategory = $state<'all' | 'warm' | 'calm' | 'playful' | 'intense'>('all');

  const expressionMeta: Array<{ id: string; cat: 'warm' | 'calm' | 'playful' | 'intense' }> = [
    { id: 'happy', cat: 'warm' },
    { id: 'joy', cat: 'warm' },
    { id: 'love', cat: 'warm' },
    { id: 'glee', cat: 'warm' },
    { id: 'sparkle', cat: 'warm' },
    { id: 'uwu', cat: 'warm' },
    { id: 'awe', cat: 'warm' },
    { id: 'neutral', cat: 'calm' },
    { id: 'idle', cat: 'calm' },
    { id: 'serene', cat: 'calm' },
    { id: 'sleepy', cat: 'calm' },
    { id: 'focused', cat: 'calm' },
    { id: 'blank', cat: 'calm' },
    { id: 'unimpressed', cat: 'calm' },
    { id: 'curious', cat: 'playful' },
    { id: 'surprised', cat: 'playful' },
    { id: 'confused', cat: 'playful' },
    { id: 'squeeze', cat: 'playful' },
    { id: 'xd', cat: 'playful' },
    { id: 'skeptic', cat: 'playful' },
    { id: 'suspicious', cat: 'playful' },
    { id: 'squint', cat: 'playful' },
    { id: 'sad', cat: 'intense' },
    { id: 'angry', cat: 'intense' },
    { id: 'furious', cat: 'intense' },
    { id: 'frustrated', cat: 'intense' },
    { id: 'annoyed', cat: 'intense' },
    { id: 'worried', cat: 'intense' },
    { id: 'nervous', cat: 'intense' },
    { id: 'scared', cat: 'intense' },
    { id: 'knocked', cat: 'intense' },
  ];

  const categories: Array<{ id: typeof exprCategory; label: string }> = [
    { id: 'all', label: 'All' },
    { id: 'warm', label: 'Warm' },
    { id: 'calm', label: 'Calm' },
    { id: 'playful', label: 'Playful' },
    { id: 'intense', label: 'Intense' },
  ];

  let filteredExpressions = $derived(
    exprCategory === 'all'
      ? expressionMeta
      : expressionMeta.filter((item) => item.cat === exprCategory),
  );

  const mouthTypes = [
    { id: 'smile', label: 'Smile' },
    { id: 'frown', label: 'Frown' },
    { id: 'open', label: 'Open' },
    { id: 'ooo', label: 'Ooh' },
    { id: 'flat', label: 'Flat' },
    { id: 'uwum', label: 'Uwu' },
    { id: 'xdm', label: 'XD' },
    { id: 'smirk', label: 'Smirk' },
    { id: 'zigzag', label: 'Zigzag' },
    { id: 'bigo', label: 'Big O' },
  ];

  const mouthAnims = [
    { id: 'talk', label: 'Talk' },
    { id: 'chew', label: 'Chew' },
    { id: 'wobble', label: 'Wobble' },
  ];

  // Small glyphs in the engine's own style: rounded-square eyes, closed eyes as bars.
  const actions = [
    { cmd: 'blink', label: 'Blink', glyph: 'blink' },
    { cmd: 'wink', label: 'Wink L', glyph: 'winkl' },
    { cmd: 'winkr', label: 'Wink R', glyph: 'winkr' },
    { cmd: 'laugh', label: 'Laugh', glyph: 'laugh' },
    { cmd: 'cry', label: 'Cry', glyph: 'cry' },
  ] as const;

  // Each mouth icon is the engine's own mouth outline, framed on its bounding box.
  const mouthIcons = Object.fromEntries(
    mouthTypes.map((m) => {
      const d = faceSvgPath('neutral', m.id).mouth;
      const nums = (d.match(/-?\d+(?:\.\d+)?/g) ?? []).map(Number);
      const xs = nums.filter((_, i) => i % 2 === 0);
      const ys = nums.filter((_, i) => i % 2 === 1);
      const cx = (Math.min(...xs) + Math.max(...xs)) / 2;
      const cy = (Math.min(...ys) + Math.max(...ys)) / 2;
      return [m.id, { d, viewBox: `${cx - 13} ${cy - 8} 26 16` }];
    }),
  );

  function cap(s: string): string {
    if (!s) return s;
    if (s.toLowerCase() === 'xd') return 'XD';
    return s.charAt(0).toUpperCase() + s.slice(1);
  }

  async function pickExpression(expr: string) {
    void triggerHaptic('light');
    if (bleState.connected) {
      await sendCommand(expr);
    } else {
      bleState.currentExpression = expr;
    }
    expressionPickerOpen = false;
  }

  async function triggerAction(cmd: string) {
    void triggerHaptic('light');
    await sendCommand(cmd);
  }

  async function pickMouth(mouth: string) {
    void triggerHaptic('light');
    if (bleState.connected) {
      await sendCommand(mouth);
    } else {
      bleState.currentMouth = mouth;
    }
  }

  async function triggerMouthAnim(id: string) {
    void triggerHaptic('light');
    await sendCommand(`${id} ${mouthAnimDuration}`);
  }

  async function toggleBreathing(next: boolean) {
    setBreathingEnabled(next);
    if (bleState.connected) {
      await sendCommand(`br=${next ? 1 : 0}`);
      showToast(next ? 'Breathing on' : 'Breathing off', 'info');
    }
  }

  async function toggleShuffle(next: boolean) {
    setShuffleEnabled(next);
    if (bleState.connected) {
      await sendCommand(`shuffle:${next ? 'on' : 'off'}`);
      showToast(next ? 'Shuffle moods on' : 'Shuffle moods off', 'info');
    }
  }
</script>

<div class="space-y-6">
  <Card label="Quick actions">
    <div class="grid grid-cols-5 gap-2">
      {#each actions as act (act.cmd)}
        <button
          type="button"
          disabled={!bleState.connected}
          onclick={() => triggerAction(act.cmd)}
          class="pipo-pressable group flex flex-col items-center gap-1.5 disabled:opacity-40"
        >
          <span
            class="grid h-12 w-12 place-items-center rounded-full bg-butter text-[#2B171B] transition-colors group-hover:bg-butter/80"
            aria-hidden="true"
          >
            <svg viewBox="0 0 24 24" class="h-6 w-6" fill="currentColor">
              {#if act.glyph === 'laugh'}
                <path d="M4 13 L7.5 8.5 L11 13 M13 13 L16.5 8.5 L20 13" fill="none" stroke="currentColor" stroke-width="2.4" stroke-linecap="round" stroke-linejoin="round" />
              {:else}
                {#if act.glyph === 'blink' || act.glyph === 'winkl'}
                  <rect x="4" y="10.5" width="7" height="2.6" rx="1.3" />
                {:else}
                  <rect x="4" y="7" width="7" height="9" rx="2.2" />
                {/if}
                {#if act.glyph === 'blink' || act.glyph === 'winkr'}
                  <rect x="13" y="10.5" width="7" height="2.6" rx="1.3" />
                {:else}
                  <rect x="13" y="7" width="7" height="9" rx="2.2" />
                {/if}
                {#if act.glyph === 'cry'}
                  <path d="M7.5 17.5 C6.3 19.2 6 19.8 6 20.4 a1.5 1.5 0 0 0 3 0 c0-.6-.3-1.2-1.5-2.9z" />
                {/if}
              {/if}
            </svg>
          </span>
          <span class="text-[12px] leading-4 font-bold text-ink">{act.label}</span>
        </button>
      {/each}
    </div>
  </Card>

  <Card label="Mouth" class="space-y-5">
    <div class="grid grid-cols-5 gap-2" role="group" aria-label="Mouth shape">
      {#each mouthTypes as m (m.id)}
        <button
          type="button"
          aria-pressed={bleState.currentMouth === m.id}
          onclick={() => pickMouth(m.id)}
          class="pipo-pressable flex flex-col items-center gap-1.5 rounded-[16px] py-2.5 transition-colors {bleState.currentMouth === m.id
            ? 'bg-plum text-plum-ink'
            : 'bg-subtle text-ink hover:bg-edge/60'}"
        >
          <svg viewBox={mouthIcons[m.id].viewBox} class="h-5 w-8" fill="currentColor" aria-hidden="true">
            <path d={mouthIcons[m.id].d} />
          </svg>
          <span class="text-[12px] leading-4 font-bold">{m.label}</span>
        </button>
      {/each}
    </div>

    <div class="space-y-3">
      <div class="flex items-center justify-between">
        <h3 class="type-body font-bold text-ink">Animate</h3>
      </div>
      <div class="grid grid-cols-3 gap-2">
        {#each mouthAnims as anim (anim.id)}
          <PillButton
            variant="subtle"
            size="sm"
            fullWidth
            disabled={!bleState.connected}
            onclick={() => triggerMouthAnim(anim.id)}
          >
            {anim.label}
          </PillButton>
        {/each}
      </div>
      <SliderRow
        label="Animation length"
        valueText={`${(mouthAnimDuration / 1000).toFixed(1)} s`}
        color="butter"
        min={500}
        max={5000}
        step={250}
        disabled={!bleState.connected}
        bind:value={mouthAnimDuration}
      />
    </div>
  </Card>

  <!-- Idle motion rows with inline toggles + tap-through tuning sheets -->
  <SettingsGroup label="Idle motion">
    <SettingsRow
      title="Breathing"
      description={bleState.breathingEnabled
        ? `${Math.round(bleState.breathingIntensity * 100)}% depth · ${(1 / Math.max(0.1, bleState.breathingSpeed)).toFixed(1)} s cycle`
        : 'Off'}
      accent="butter"
      onclick={() => (breathingSheetOpen = true)}
    >
      {#snippet leading()}
        <Wind class="w-[18px] h-[18px]" strokeWidth={2.2} />
      {/snippet}
      {#snippet trailing()}
        <Toggle
          checked={bleState.breathingEnabled}
          disabled={!bleState.connected}
          label="Breathing"
          onchange={toggleBreathing}
        />
      {/snippet}
    </SettingsRow>

    <SettingsRow
      title="Shuffle moods"
      description={bleState.shuffleEnabled
        ? `Hold ${bleState.shuffleExprMin}–${bleState.shuffleExprMax} s · Rest ${bleState.shuffleNeutralMin}–${bleState.shuffleNeutralMax} s`
        : 'Off'}
      accent="butter"
      onclick={() => (shuffleSheetOpen = true)}
    >
      {#snippet leading()}
        <Shuffle class="w-[18px] h-[18px]" strokeWidth={2.2} />
      {/snippet}
      {#snippet trailing()}
        <Toggle
          checked={bleState.shuffleEnabled}
          disabled={!bleState.connected}
          label="Shuffle moods"
          onchange={toggleShuffle}
        />
      {/snippet}
    </SettingsRow>
  </SettingsGroup>

  <ActivityList entries={bleState.activityLog} title="Activity" limit={4} />
</div>

<!-- All expressions sheet (60% snap + clear mirror backdrop so preview stays visible) -->
<Sheet
  bind:open={expressionPickerOpen}
  title="All expressions"
  description={bleState.connected
    ? 'Tap an expression to show it on Pipo right away.'
    : 'Tap to preview locally. Connect to send live.'}
  previewMirror={true}
  wideDesktop={true}
>
  <div class="flex items-center gap-2 overflow-x-auto pb-1 pipo-no-scrollbar">
    {#each categories as cat (cat.id)}
      <Chip
        tone="butter"
        size="sm"
        active={exprCategory === cat.id}
        onclick={() => (exprCategory = cat.id)}
      >
        {cat.label}
      </Chip>
    {/each}
  </div>

  <div class="grid grid-cols-3 md:grid-cols-4 gap-2.5 pb-2">
    {#each filteredExpressions as item (item.id)}
      <Tile
        title={cap(item.id)}
        expression={item.id}
        compact={true}
        selected={bleState.currentExpression === item.id}
        onclick={() => pickExpression(item.id)}
      />
    {/each}
  </div>
</Sheet>

<!-- Breathing sheet -->
<Sheet
  bind:open={breathingSheetOpen}
  title="Breathing"
  description="Subtle living motion while Pipo rests."
  offlineNotice={!bleState.connected}
>
  <Card class="space-y-4">
    <div class="flex items-center justify-between gap-4">
      <div>
        <div class="type-body font-medium text-ink">Enable breathing</div>
        <div class="type-small text-ink-muted">Gently pulse eye height when idle</div>
      </div>
      <Toggle
        checked={bleState.breathingEnabled}
        disabled={!bleState.connected}
        label="Breathing"
        onchange={toggleBreathing}
      />
    </div>

    <div class="pt-3 border-t border-edge/80 space-y-4">
      <SliderRow
        label="Depth"
        valueText={`${Math.round(bleState.breathingIntensity * 100)}%`}
        color="butter"
        min={0.02}
        max={0.2}
        step={0.01}
        disabled={!bleState.connected || !bleState.breathingEnabled}
        value={bleState.breathingIntensity}
        oninput={(v) => setBreathingIntensity(v)}
        onchange={(v) => void sendCommand(`bri=${v.toFixed(2)}`)}
      />

      <div class="pt-3 border-t border-edge/80">
        <SliderRow
          label="Pace"
          valueText={`${(1 / Math.max(0.1, bleState.breathingSpeed)).toFixed(1)} s`}
          color="butter"
          min={0.1}
          max={1.0}
          step={0.05}
          disabled={!bleState.connected || !bleState.breathingEnabled}
          value={bleState.breathingSpeed}
          oninput={(v) => setBreathingSpeed(v)}
          onchange={(v) => void sendCommand(`brs=${v.toFixed(2)}`)}
        />
      </div>
    </div>
  </Card>
</Sheet>

<!-- Shuffle sheet -->
<Sheet
  bind:open={shuffleSheetOpen}
  title="Shuffle moods"
  description="Cycle through expressions automatically."
  offlineNotice={!bleState.connected}
>
  <Card class="space-y-4">
    <div class="flex items-center justify-between gap-4">
      <div>
        <div class="type-body font-medium text-ink">Enable shuffle</div>
        <div class="type-small text-ink-muted">Switch moods while Pipo is idle</div>
      </div>
      <Toggle
        checked={bleState.shuffleEnabled}
        disabled={!bleState.connected}
        label="Shuffle moods"
        onchange={toggleShuffle}
      />
    </div>

    <div class="pt-3 border-t border-edge/80 space-y-1">
      <div class="flex items-baseline justify-between gap-3">
        <span class="type-body font-medium text-ink">Hold each mood</span>
        <span class="type-numeric text-ink">
          {bleState.shuffleExprMin}–{bleState.shuffleExprMax} s
        </span>
      </div>
      <DualRangeSlider
        label="Hold each mood"
        color="butter"
        min={1}
        max={15}
        step={1}
        disabled={!bleState.connected || !bleState.shuffleEnabled}
        valueMin={bleState.shuffleExprMin}
        valueMax={bleState.shuffleExprMax}
        onchange={(lo, hi) => {
          setShuffleExprMin(lo);
          setShuffleExprMax(hi);
          void sendCommand(`shuffle:expr=${lo}-${hi}`);
        }}
      />
    </div>

    <div class="pt-3 border-t border-edge/80 space-y-1">
      <div class="flex items-baseline justify-between gap-3">
        <span class="type-body font-medium text-ink">Rest between moods</span>
        <span class="type-numeric text-ink">
          {bleState.shuffleNeutralMin}–{bleState.shuffleNeutralMax} s
        </span>
      </div>
      <DualRangeSlider
        label="Rest between moods"
        color="butter"
        min={1}
        max={15}
        step={1}
        disabled={!bleState.connected || !bleState.shuffleEnabled}
        valueMin={bleState.shuffleNeutralMin}
        valueMax={bleState.shuffleNeutralMax}
        onchange={(lo, hi) => {
          setShuffleNeutralMin(lo);
          setShuffleNeutralMax(hi);
          void sendCommand(`shuffle:neutral=${lo}-${hi}`);
        }}
      />
    </div>
  </Card>
</Sheet>
