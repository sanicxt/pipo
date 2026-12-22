<script lang="ts">
  import { setContext, type Snippet } from 'svelte';
  import { Drawer } from 'vaul-svelte';
  import { Dialog } from 'bits-ui';
  import X from 'lucide-svelte/icons/x';
  import StatusBanner from './StatusBanner.svelte';

  interface Props {
    open: boolean;
    title: string;
    description?: string;
    dismissible?: boolean;
    previewMirror?: boolean;
    wideDesktop?: boolean;
    offlineNotice?: boolean;
    children: Snippet;
  }

  let {
    open = $bindable(false),
    title,
    description,
    dismissible = true,
    previewMirror = false,
    wideDesktop = false,
    offlineNotice = false,
    children,
  }: Props = $props();

  setContext('pipo-in-sheet', true);

  let isDesktop = $state(false);
  let titleWrapEl = $state<HTMLDivElement | undefined>();

  $effect(() => {
    if (typeof window === 'undefined') return;
    const mq = window.matchMedia('(min-width: 768px)');
    isDesktop = mq.matches;
    const update = () => {
      isDesktop = mq.matches;
    };
    mq.addEventListener('change', update);
    return () => mq.removeEventListener('change', update);
  });

  $effect(() => {
    if (open && !isDesktop) {
      const id = requestAnimationFrame(() => {
        titleWrapEl?.focus();
      });
      return () => cancelAnimationFrame(id);
    }
  });

  let overlayClass = $derived(
    previewMirror
      ? 'fixed inset-0 z-50 bg-black/20'
      : 'fixed inset-0 z-50 bg-black/35 backdrop-blur-[2px]',
  );
</script>

{#if isDesktop}
  <Dialog.Root
    bind:open
    onOpenChange={(next) => {
      if (!dismissible && !next) open = true;
    }}
  >
    <Dialog.Portal>
      <Dialog.Overlay class={overlayClass} />
      <Dialog.Content
        onOpenAutoFocus={(e) => {
          e.preventDefault();
          titleWrapEl?.focus();
        }}
        escapeKeydownBehavior={dismissible ? 'close' : 'ignore'}
        interactOutsideBehavior={dismissible ? 'close' : 'ignore'}
        class="fixed right-0 top-0 bottom-0 z-50 w-full {wideDesktop
          ? 'max-w-[500px]'
          : 'max-w-[440px]'} bg-card text-ink border-l border-edge shadow-(--pipo-shadow-lg) flex flex-col focus:outline-none"
      >
        <div class="flex items-start justify-between gap-4 px-6 pt-5 pb-4 border-b border-edge/80">
          <div bind:this={titleWrapEl} tabindex="-1" class="min-w-0 flex-1 focus:outline-none">
            <Dialog.Title class="type-title text-ink">{title}</Dialog.Title>
            {#if description}
              <Dialog.Description class="type-small text-ink-muted mt-0.5">{description}</Dialog.Description>
            {/if}
          </div>
          {#if dismissible}
            <Dialog.Close
              aria-label="Close"
              class="pipo-pressable shrink-0 w-9 h-9 rounded-full bg-subtle border border-edge flex items-center justify-center text-ink outline-none focus:outline-none focus-visible:ring-2 focus-visible:ring-ink/30"
            >
              <X class="w-4 h-4" strokeWidth={1.75} />
            </Dialog.Close>
          {/if}
        </div>
        <div class="flex-1 overflow-y-auto px-6 py-5 space-y-4">
          {#if offlineNotice}
            <StatusBanner tone="offline" message="Connect to Pipo to change this." />
          {/if}
          {@render children()}
        </div>
      </Dialog.Content>
    </Dialog.Portal>
  </Dialog.Root>
{:else}
  <Drawer.Root bind:open {dismissible}>
    <Drawer.Portal>
      <Drawer.Overlay class={overlayClass} />
      <Drawer.Content
        class="fixed inset-x-0 bottom-0 z-50 flex flex-col rounded-t-[28px] bg-card text-ink border-t border-edge shadow-(--pipo-shadow-lg) focus:outline-none {previewMirror
          ? 'max-h-[60dvh]'
          : 'mt-16 max-h-[90dvh]'}"
      >
        <div class="mx-auto mt-2.5 mb-1 h-1 w-10 rounded-full bg-edge" aria-hidden="true"></div>
        <div class="flex items-start justify-between gap-4 px-5 pt-2 pb-3 border-b border-edge/80">
          <div bind:this={titleWrapEl} tabindex="-1" class="min-w-0 flex-1 focus:outline-none">
            <Drawer.Title class="type-title text-ink">{title}</Drawer.Title>
            {#if description}
              <Drawer.Description class="type-small text-ink-muted mt-0.5">{description}</Drawer.Description>
            {/if}
          </div>
          {#if dismissible}
            <Drawer.Close
              aria-label="Close"
              class="pipo-pressable shrink-0 w-9 h-9 rounded-full bg-subtle border border-edge flex items-center justify-center text-ink outline-none focus:outline-none focus-visible:ring-2 focus-visible:ring-ink/30"
            >
              <X class="w-4 h-4" strokeWidth={1.75} />
            </Drawer.Close>
          {/if}
        </div>
        <div
          class="flex-1 overflow-y-auto px-5 py-4 space-y-4"
          style="padding-bottom: max(1.25rem, env(safe-area-inset-bottom));"
        >
          {#if offlineNotice}
            <StatusBanner tone="offline" message="Connect to Pipo to change this." />
          {/if}
          {@render children()}
        </div>
      </Drawer.Content>
    </Drawer.Portal>
  </Drawer.Root>
{/if}
