<script lang="ts">
  import TabIcon from './TabIcon.svelte';
  import type { TabId } from './TabBar.svelte';

  interface Props {
    activeTab: TabId;
    disabled?: boolean;
    onchange?: (tab: TabId) => void;
  }

  let { activeTab = $bindable('face'), disabled = false, onchange }: Props = $props();

  const tabs: Array<{ id: TabId; label: string }> = [
    { id: 'face', label: 'Face' },
    { id: 'moves', label: 'Moves' },
    { id: 'clock', label: 'Clock' },
    { id: 'device', label: 'Device' },
  ];

  let index = $derived(tabs.findIndex((t) => t.id === activeTab));
  let buttons: HTMLButtonElement[] = $state([]);
  // The plum pill slides to the active tab; tabs differ in width, so measure them.
  let pill = $derived.by(() => {
    const el = buttons[index];
    return el ? { x: el.offsetLeft, w: el.offsetWidth } : null;
  });

  function select(id: TabId) {
    if (disabled) return;
    activeTab = id;
    onchange?.(id);
  }
</script>

<div
  aria-label="Primary"
  role="tablist"
  class="relative inline-flex items-center rounded-full bg-card p-1.5 gap-1 shadow-(--pipo-shadow)"
>
  {#if pill}
    <span
      aria-hidden="true"
      class="absolute top-1.5 left-0 h-10 rounded-full bg-plum"
      style="width: {pill.w}px; transform: translateX({pill.x}px); transition: transform 420ms var(--pipo-ease-spring), width 300ms var(--pipo-ease-out);"
    ></span>
  {/if}
  {#each tabs as tab, i (tab.id)}
    <button
      bind:this={buttons[i]}
      type="button"
      role="tab"
      aria-selected={activeTab === tab.id}
      {disabled}
      onclick={() => select(tab.id)}
      class="pipo-pressable relative z-10 h-10 px-4 rounded-full inline-flex items-center gap-2 text-[14px] leading-5 font-bold transition-colors duration-200 disabled:opacity-40 {activeTab ===
      tab.id
        ? 'text-plum-ink'
        : 'text-ink-muted hover:text-ink'}"
    >
      <TabIcon name={tab.id} active={activeTab === tab.id} class="h-[18px] w-[18px]" />
      <span>{tab.label}</span>
    </button>
  {/each}
</div>
