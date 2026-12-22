<script lang="ts">
  import type { TabId } from './TabBar.svelte';

  interface Props {
    name: TabId;
    active?: boolean;
    class?: string;
  }

  let { name, active = false, class: className = '' }: Props = $props();

  // Active icons get a soft fill behind the outline, so the selected tab reads
  // even without colour.
  let fill = $derived(active ? 'currentColor' : 'none');
</script>

<svg
  viewBox="0 0 24 24"
  class={className}
  fill="none"
  stroke="currentColor"
  stroke-width="2.1"
  stroke-linecap="round"
  stroke-linejoin="round"
  aria-hidden="true"
>
  {#if name === 'face'}
    <!-- Pipo's head: ears, cube, two square eyes -->
    <path d="M3.5 10.5v3M20.5 10.5v3" />
    <rect x="5" y="5" width="14" height="14" rx="4.5" {fill} fill-opacity="0.18" />
    <rect x="8.4" y="9.6" width="2.4" height="3.2" rx="0.9" fill="currentColor" stroke="none" />
    <rect x="13.2" y="9.6" width="2.4" height="3.2" rx="0.9" fill="currentColor" stroke="none" />
    <path d="M10.6 15.4c.8.5 2 .5 2.8 0" />
  {:else if name === 'moves'}
    <!-- Pipo being shaken: a body with motion marks either side -->
    <rect x="7.5" y="4.5" width="9" height="15" rx="3.5" {fill} fill-opacity="0.18" />
    <path d="M10.5 15.5h3" />
    <path d="M4 9c-.9 1.8-.9 4.2 0 6M20 9c.9 1.8.9 4.2 0 6" />
  {:else if name === 'clock'}
    <!-- Alarm clock: bells on top, legs below -->
    <circle cx="12" cy="13" r="7" {fill} fill-opacity="0.18" />
    <path d="M12 9.8V13l2.2 1.5" />
    <path d="M4.3 6.6 6.6 4.5M19.7 6.6l-2.3-2.1" />
    <path d="M7.4 19.4 6.4 21M16.6 19.4l1 1.6" />
  {:else}
    <!-- Settings: three tracks with knobs -->
    <path d="M4 7h16M4 12h16M4 17h16" />
    <circle cx="9" cy="7" r="2.3" fill={active ? 'currentColor' : 'var(--pipo-card, #fff)'} />
    <circle cx="15.5" cy="12" r="2.3" fill={active ? 'currentColor' : 'var(--pipo-card, #fff)'} />
    <circle cx="7.5" cy="17" r="2.3" fill={active ? 'currentColor' : 'var(--pipo-card, #fff)'} />
  {/if}
</svg>
