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
    { id: 'uwum', label: 'Uwu mouth' },
    { id: 'xdm', label: 'XD mouth' },
    { id: 'smirk', label: 'Smirk' },
    { id: 'zigzag', label: 'Zigzag' },
    { id: 'bigo', label: 'Big O' },
  ];

  const mouthAnims = [
    { id: 'talk', label: 'Talk' },
    { id: 'chew', label: 'Chew' },
    { id: 'wobble', label: 'Wobble' },
  ];

  const actions = [
    { cmd: 'blink', label: 'Blink' },
    { cmd: 'wink', label: 'Wink left' },
    { cmd: 'winkr', label: 'Wink right' },
    { cmd: 'laugh', label: 'Laugh' },
    { cmd: 'cry', label: 'Cry' },
  ];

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

<div class="space-y-4">
  <!-- Direct 1-tap quick actions -->
  <Card label="Quick actions">
    <div class="flex items-center gap-2 overflow-x-auto pipo-no-scrollbar">
      {#each actions as act (act.cmd)}
        <PillButton
          variant="subtle"
          size="sm"
          disabled={!bleState.connected}
          onclick={() => triggerAction(act.cmd)}
          class="shrink-0 whitespace-nowrap"
        >
          {act.label}
        </PillButton>
      {/each}
    </div>
  </Card>

  <!-- Direct mouth shape & animation controls -->
  <Card label="Mouth" class="space-y-4">
    <div class="flex flex-wrap gap-2">
      {#each mouthTypes as m (m.id)}
        <Chip
          tone="butter"
          active={bleState.currentMouth === m.id}
          onclick={() => pickMouth(m.id)}
        >
          {m.label}
        </Chip>
      {/each}
    </div>

    <div class="pt-3 border-t border-edge/80 space-y-3">
      <div class="flex flex-wrap gap-2">
        {#each mouthAnims as anim (anim.id)}
          <PillButton
            variant="secondary"
            size="sm"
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
        <Wind class="w-[18px] h-[18px]" strokeWidth={1.75} />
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
        <Shuffle class="w-[18px] h-[18px]" strokeWidth={1.75} />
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
    {#each filteredExpressions as item, idx (item.id)}
      <Tile
        title={cap(item.id)}
        tone="butter"
        blobShape={(idx % 4) as 0 | 1 | 2 | 3}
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
