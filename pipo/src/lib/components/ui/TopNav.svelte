<script lang="ts">
  import Smile from 'lucide-svelte/icons/smile';
  import Hand from 'lucide-svelte/icons/hand';
  import Clock from 'lucide-svelte/icons/clock';
  import SlidersHorizontal from 'lucide-svelte/icons/sliders-horizontal';
  import type { TabId } from './TabBar.svelte';

  interface Props {
    activeTab: TabId;
    disabled?: boolean;
    onchange?: (tab: TabId) => void;
  }

  let { activeTab = $bindable('face'), disabled = false, onchange }: Props = $props();

  const tabs: Array<{ id: TabId; label: string; icon: typeof Smile; pill: string }> = [
    { id: 'face', label: 'Face', icon: Smile, pill: 'bg-butter text-[#141210]' },
    { id: 'moves', label: 'Moves', icon: Hand, pill: 'bg-blossom text-[#141210]' },
    { id: 'clock', label: 'Clock', icon: Clock, pill: 'bg-mint text-[#141210]' },
    { id: 'device', label: 'Device', icon: SlidersHorizontal, pill: 'bg-sky text-[#141210]' },
  ];

  function select(id: TabId) {
    if (disabled) return;
    activeTab = id;
    onchange?.(id);
  }
</script>

<div
  aria-label="Primary"
  role="tablist"
  class="inline-flex items-center rounded-full bg-subtle p-1 gap-1 border border-edge/80"
>
  {#each tabs as tab (tab.id)}
    {@const active = activeTab === tab.id}
    {@const Icon = tab.icon}
    <button
      type="button"
      role="tab"
      aria-selected={active}
      {disabled}
      onclick={() => select(tab.id)}
      class="pipo-pressable h-9 px-4 rounded-full inline-flex items-center gap-2 text-[14px] leading-5 font-medium transition-colors disabled:opacity-40 {active
        ? `${tab.pill} font-semibold shadow-xs`
        : 'text-ink-muted hover:text-ink'}"
    >
      <Icon class="w-4 h-4" strokeWidth={1.75} aria-hidden="true" />
      <span>{tab.label}</span>
    </button>
  {/each}
</div>
