<script lang="ts">
  import Smile from 'lucide-svelte/icons/smile';
  import Hand from 'lucide-svelte/icons/hand';
  import Clock from 'lucide-svelte/icons/clock';
  import SlidersHorizontal from 'lucide-svelte/icons/sliders-horizontal';

  export type TabId = 'face' | 'moves' | 'clock' | 'device';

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

<nav
  aria-label="Primary"
  class="shrink-0 z-40 border-t border-edge/80 bg-card/95 backdrop-blur-md"
  style="padding-bottom: env(safe-area-inset-bottom);"
>
  <div class="grid grid-cols-4 px-2 py-1.5">
    {#each tabs as tab (tab.id)}
      {@const active = activeTab === tab.id}
      {@const Icon = tab.icon}
      <button
        type="button"
        {disabled}
        onclick={() => select(tab.id)}
        aria-current={active ? 'page' : undefined}
        class="pipo-pressable min-h-[52px] flex flex-col items-center justify-center gap-0.5 disabled:opacity-40 {active
          ? 'text-ink'
          : 'text-ink-muted'}"
      >
        <span
          class="flex h-8 w-14 items-center justify-center rounded-full transition-colors {active
            ? tab.pill
            : ''}"
        >
          <Icon class="w-[19px] h-[19px]" strokeWidth={1.75} aria-hidden="true" />
        </span>
        <span class="text-[12px] leading-4 font-medium">{tab.label}</span>
      </button>
    {/each}
  </div>
</nav>
