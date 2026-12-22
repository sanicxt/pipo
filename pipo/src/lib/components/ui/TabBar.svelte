<script lang="ts">
  import TabIcon from './TabIcon.svelte';

  export type TabId = 'face' | 'moves' | 'clock' | 'device';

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

  function select(id: TabId) {
    if (disabled) return;
    activeTab = id;
    onchange?.(id);
  }
</script>

<!-- Floats over the content; pages reserve room for it with bottom padding. -->
<nav
  aria-label="Primary"
  class="pointer-events-none fixed inset-x-0 bottom-0 z-40 flex justify-center"
  style="padding-bottom: calc(env(safe-area-inset-bottom) + 14px);"
>
  <div
    class="pointer-events-auto flex items-center gap-1 rounded-full bg-card p-1.5 shadow-(--pipo-shadow-lg)"
  >
    {#each tabs as tab (tab.id)}
      <!-- The label opens with a grid 0fr -> 1fr column so the pill grows smoothly. -->
      <button
        type="button"
        {disabled}
        onclick={() => select(tab.id)}
        aria-current={activeTab === tab.id ? 'page' : undefined}
        aria-label={tab.label}
        title={tab.label}
        class="pipo-pressable h-12 min-w-12 rounded-full flex items-center justify-center disabled:opacity-40 {activeTab ===
        tab.id
          ? 'bg-plum text-plum-ink pl-3.5 pr-4'
          : 'px-3 text-ink-muted hover:text-ink'}"
        style="transition-property: transform, background-color, color, padding; transition-duration: 320ms, 220ms, 220ms, 320ms; transition-timing-function: var(--pipo-ease-spring), ease, ease, var(--pipo-ease-out);"
      >
        <TabIcon name={tab.id} active={activeTab === tab.id} class="h-[22px] w-[22px] shrink-0" />
        <span
          class="grid transition-[grid-template-columns] duration-300 ease-(--pipo-ease-out)"
          style="grid-template-columns: {activeTab === tab.id ? '1fr' : '0fr'};"
        >
          <span class="overflow-hidden">
            <span class="block pl-2 text-[14px] leading-5 font-bold whitespace-nowrap">{tab.label}</span>
          </span>
        </span>
      </button>
    {/each}
  </div>
</nav>
