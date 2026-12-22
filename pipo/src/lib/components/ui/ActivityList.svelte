<script lang="ts">
  import Card from '$lib/components/ui/Card.svelte';
  import Sheet from '$lib/components/ui/Sheet.svelte';
  import { flip } from 'svelte/animate';
  import type { ActivityEntry, ActivityCategory } from '$lib/ble.svelte';
  import { rise } from '$lib/motion';

  interface Props {
    entries: ActivityEntry[];
    title?: string;
    limit?: number;
    filter?: ActivityCategory;
    emptyText?: string;
  }

  let {
    entries,
    title = 'Activity',
    limit = 4,
    filter,
    emptyText = 'Nothing happened yet.',
  }: Props = $props();

  let allOpen = $state(false);

  let filtered = $derived(
    filter ? entries.filter((e) => e.category === filter) : entries,
  );
  let visible = $derived(filtered.slice(0, limit));

  const dotColors: Record<ActivityCategory, string> = {
    face: 'bg-butter ring-1 ring-[#2B171B]/15',
    moves: 'bg-blossom ring-1 ring-[#2B171B]/15',
    clock: 'bg-mint-strong',
    device: 'bg-sky ring-1 ring-[#2B171B]/15',
  };

  function formatTime(ts: number): string {
    const d = new Date(ts);
    const hh = String(d.getHours()).padStart(2, '0');
    const mm = String(d.getMinutes()).padStart(2, '0');
    return `${hh}:${mm}`;
  }
</script>

<Card
  label={title}
  actionLabel={filtered.length > limit ? 'See all' : undefined}
  onaction={filtered.length > limit ? () => (allOpen = true) : undefined}
>
  {#if visible.length === 0}
    <p class="type-small text-ink-muted">{emptyText}</p>
  {:else}
    <ul class="divide-y divide-edge/80">
      {#each visible as entry (entry.id)}
        <li
          in:rise={{ y: -8, duration: 260 }}
          animate:flip={{ duration: 260 }}
          class="py-2.5 first:pt-0 last:pb-0 flex items-center gap-3"
        >
          <span
            class="h-2.5 w-2.5 shrink-0 rounded-full {dotColors[entry.category]}"
            aria-hidden="true"
          ></span>
          <span class="type-small text-ink-muted tabular-nums shrink-0 text-[12px]">
            {formatTime(entry.ts)}
          </span>
          <span class="type-small text-ink truncate">{entry.text}</span>
        </li>
      {/each}
    </ul>
  {/if}
</Card>

<Sheet bind:open={allOpen} title="Activity log">
  {#if filtered.length === 0}
    <p class="type-body text-ink-muted">{emptyText}</p>
  {:else}
    <ul class="divide-y divide-edge/80">
      {#each filtered as entry (entry.id)}
        <li class="py-3 first:pt-0 flex items-center gap-3">
          <span
            class="h-2.5 w-2.5 shrink-0 rounded-full {dotColors[entry.category]}"
            aria-hidden="true"
          ></span>
          <span class="type-small text-ink-muted tabular-nums shrink-0 text-[12px]">
            {formatTime(entry.ts)}
          </span>
          <span class="type-small text-ink">{entry.text}</span>
        </li>
      {/each}
    </ul>
  {/if}
</Sheet>
