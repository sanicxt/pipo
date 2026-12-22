<script module lang="ts">
  // Persist across tab switches so wake fade plays only once per BLE connection
  let animatedWokeToken = 0;
</script>

<script lang="ts">
  import { onMount } from 'svelte';
  import ChevronRight from 'lucide-svelte/icons/chevron-right';
  import { OLED_H, OLED_W, PipoMirrorEngine } from '$lib/oled-renderer';
  import { triggerHaptic } from '$lib/platform';

  interface Props {
    eyes: { w: number; h: number; spacing: number; radius: number };
    mouthWidth?: number;
    mouth?: string;
    look: { x: number; y: number };
    expression: string;
    breathing?: { enabled: boolean; intensity: number; speed: number };
    depth?: number;
    edgeMode?: number;
    transitionStyle?: number;
    power: boolean;
    wokeAt?: number;
    size?: 'full' | 'medium' | 'shrunk' | 'strip';
    stripLabel?: string;
    onStripClick?: () => void;
    lastActionTrigger?: { cmd: string; ts: number } | null;
    lastGesture?: string;
    lastGestureTs?: number;
    onLook?: (cmd: string, x: number, y: number) => void;
    onBlink?: () => void;
    onLongPress?: () => void;
  }

  let {
    eyes,
    mouthWidth = 20,
    mouth = 'smile',
    look,
    expression,
    breathing = { enabled: true, intensity: 0.08, speed: 0.3 },
    depth = 60,
    edgeMode = 1,
    transitionStyle = 0,
    power,
    wokeAt = 0,
    size = 'full',
    stripLabel = '',
    onStripClick,
    lastActionTrigger = null,
    lastGesture = '',
    lastGestureTs = 0,
    onLook,
    onBlink,
    onLongPress,
  }: Props = $props();

  let canvas: HTMLCanvasElement | undefined = $state();
  let container: HTMLDivElement | undefined = $state();
  const engine = new PipoMirrorEngine();

  let wakeFade = 1;
  let lastActionSeen = 0;
  let showGestureBadge = $state(false);
  let localLook = $state<{ x: number; y: number } | null>(null);
  let dragging = $state(false);
  let lastDirCmd = '';
  let lastTapAt = 0;
  let longPressTimer: ReturnType<typeof setTimeout> | null = null;
  let startPt = { x: 0, y: 0 };

  let effectiveLook = $derived(localLook ?? look);

  let lookLabel = $derived.by(() => {
    const { x, y } = effectiveLook;
    const v = y < -0.4 ? 'up' : y > 0.4 ? 'down' : '';
    const h = x < -0.4 ? 'left' : x > 0.4 ? 'right' : '';
    if (!v && !h) return 'center';
    return [v, h].filter(Boolean).join('-');
  });

  let ariaDescription = $derived(
    power
      ? `Pipo looks ${lookLabel}, ${expression}`
      : 'Pipo OLED panel off, disconnected',
  );

  $effect(() => {
    if (!power) {
      wakeFade = 0;
      animatedWokeToken = 0;
      return;
    }

    const token = wokeAt || 1;
    if (animatedWokeToken === token) {
      wakeFade = 1;
      return;
    }

    animatedWokeToken = token;
    const elapsed = wokeAt > 0 ? Date.now() - wokeAt : 9999;
    const reduced =
      typeof window !== 'undefined' &&
      window.matchMedia('(prefers-reduced-motion: reduce)').matches;

    if (reduced || elapsed >= 700) {
      wakeFade = 1;
      if (elapsed < 700) engine.wakeInstant();
      return;
    }

    wakeFade = elapsed / 700;
    engine.wakeAnimate();
    const start = performance.now() - elapsed;
    const tickFade = (now: number) => {
      wakeFade = Math.min(1, (now - start) / 700);
      if (wakeFade < 1 && power) requestAnimationFrame(tickFade);
    };
    requestAnimationFrame(tickFade);
  });

  $effect(() => {
    if (lastActionTrigger && lastActionTrigger.ts !== lastActionSeen) {
      lastActionSeen = lastActionTrigger.ts;
      engine.triggerAction(lastActionTrigger.cmd);
    }
  });

  $effect(() => {
    if (!lastGesture || !lastGestureTs) {
      showGestureBadge = false;
      return;
    }
    const age = Date.now() - lastGestureTs;
    if (age > 2000) {
      showGestureBadge = false;
      return;
    }
    showGestureBadge = true;
    const t = setTimeout(() => {
      showGestureBadge = false;
    }, Math.max(100, 2000 - age));
    return () => clearTimeout(t);
  });

  function quantizeDirection(nx: number, ny: number): { cmd: string; qx: number; qy: number } {
    const qx = nx < -0.35 ? -1 : nx > 0.35 ? 1 : 0;
    const qy = ny < -0.35 ? -1 : ny > 0.35 ? 1 : 0;
    const map: Record<string, string> = {
      '-1,-1': 'nw',
      '0,-1': 'n',
      '1,-1': 'ne',
      '-1,0': 'w',
      '0,0': 'center',
      '1,0': 'e',
      '-1,1': 'sw',
      '0,1': 's',
      '1,1': 'se',
    };
    return { cmd: map[`${qx},${qy}`] ?? 'center', qx, qy };
  }

  function updateLookFromPointer(clientX: number, clientY: number) {
    if (!container || !power) return;
    const rect = container.getBoundingClientRect();
    const nx = Math.max(-1, Math.min(1, ((clientX - rect.left) / rect.width) * 2 - 1));
    const ny = Math.max(-1, Math.min(1, ((clientY - rect.top) / rect.height) * 2 - 1));
    localLook = { x: nx, y: ny };
    const { cmd, qx, qy } = quantizeDirection(nx, ny);
    if (cmd !== lastDirCmd) {
      lastDirCmd = cmd;
      void triggerHaptic('light');
      onLook?.(cmd, qx, qy);
    }
  }

  function clearLongPress() {
    if (longPressTimer) {
      clearTimeout(longPressTimer);
      longPressTimer = null;
    }
  }

  let isStrip = $derived(size === 'strip');

  function handlePointerDown(e: PointerEvent) {
    if (!power || isStrip) return;
    (e.currentTarget as HTMLElement).setPointerCapture(e.pointerId);
    startPt = { x: e.clientX, y: e.clientY };
    dragging = false;
    clearLongPress();
    longPressTimer = setTimeout(() => {
      longPressTimer = null;
      if (!dragging) {
        void triggerHaptic('medium');
        onLongPress?.();
      }
    }, 450);
  }

  function handlePointerMove(e: PointerEvent) {
    if (!power || isStrip || !(e.buttons & 1 || e.pointerType === 'touch')) return;
    const dist = Math.hypot(e.clientX - startPt.x, e.clientY - startPt.y);
    if (!dragging && dist > 8) {
      dragging = true;
      clearLongPress();
    }
    if (dragging) {
      updateLookFromPointer(e.clientX, e.clientY);
    }
  }

  function handlePointerUp() {
    clearLongPress();
    if (!power || isStrip) return;
    if (dragging) {
      dragging = false;
      localLook = null;
      lastDirCmd = '';
      return;
    }
    const now = performance.now();
    if (now - lastTapAt < 320) {
      lastTapAt = 0;
      engine.triggerBlink();
      void triggerHaptic('light');
      onBlink?.();
    } else {
      lastTapAt = now;
    }
  }

  onMount(() => {
    let rafId = 0;
    let lastTime = performance.now();

    const offscreen = document.createElement('canvas');
    offscreen.width = OLED_W;
    offscreen.height = OLED_H;
    const offCtx = offscreen.getContext('2d');
    const imgData = offCtx ? offCtx.createImageData(OLED_W, OLED_H) : null;

    const draw = (now: number) => {
      const dt = (now - lastTime) / 1000;
      lastTime = now;

      engine.step(dt, {
        ew: eyes.w,
        eh: eyes.h,
        es: eyes.spacing,
        er: eyes.radius,
        mw: mouthWidth,
        expression,
        mouth: isStrip ? 'none' : mouth,
        lookX: effectiveLook.x,
        lookY: effectiveLook.y,
        breathingEnabled: breathing.enabled,
        breathingIntensity: breathing.intensity,
        breathingSpeed: breathing.speed,
        depth,
        edgeMode,
        transitionStyle,
        power,
      });

      if (canvas && offCtx && imgData) {
        const buf = imgData.data;
        const data = engine.fb.data;
        // Pixel #F7F3EF warm off-white on pure #000000 screen; dim outline when off
        const alpha = power ? Math.round(Math.max(0.15, wakeFade) * 255) : 52;
        for (let i = 0; i < data.length; i++) {
          const idx = i * 4;
          if (data[i]) {
            buf[idx] = 247;     // 0xF7
            buf[idx + 1] = 243; // 0xF3
            buf[idx + 2] = 239; // 0xEF
            buf[idx + 3] = alpha;
          } else {
            buf[idx] = 0;
            buf[idx + 1] = 0;
            buf[idx + 2] = 0;
            buf[idx + 3] = 255;
          }
        }
        offCtx.putImageData(imgData, 0, 0);

        const ctx = canvas.getContext('2d');
        if (ctx) {
          ctx.imageSmoothingEnabled = false;
          ctx.fillStyle = '#000000';
          ctx.fillRect(0, 0, canvas.width, canvas.height);
          ctx.drawImage(offscreen, 0, 0, canvas.width, canvas.height);
        }
      }

      rafId = requestAnimationFrame(draw);
    };

    rafId = requestAnimationFrame(draw);
    return () => cancelAnimationFrame(rafId);
  });
</script>

{#if isStrip}
  <button
    type="button"
    onclick={() => onStripClick?.()}
    aria-label="{stripLabel || 'Pipo face'} — open Face tab"
    class="pipo-pressable relative w-full h-12 overflow-hidden rounded-[18px] bg-bezel px-2.5 flex items-center justify-between gap-3 text-left shadow-(--pipo-shadow)"
  >
    <div class="h-8 aspect-[2/1] shrink-0 overflow-hidden rounded-[8px] bg-panel">
      <canvas
        bind:this={canvas}
        width={512}
        height={256}
        class="block h-full w-full"
        style="image-rendering: pixelated;"
      ></canvas>
    </div>
    <span class="min-w-0 flex-1 truncate text-[13px] leading-5 font-medium text-[#F7F3EF]">
      {stripLabel}
    </span>
    <ChevronRight class="w-4 h-4 shrink-0 text-[#F7F3EF]/75" strokeWidth={1.75} aria-hidden="true" />
  </button>
{:else}
  <div
    bind:this={container}
    role="img"
    aria-label={ariaDescription}
    onpointerdown={handlePointerDown}
    onpointermove={handlePointerMove}
    onpointerup={handlePointerUp}
    onpointercancel={() => {
      clearLongPress();
      dragging = false;
      localLook = null;
    }}
    class="relative overflow-hidden rounded-[20px] bg-bezel select-none touch-none shadow-(--pipo-shadow) transition-[padding] duration-150 {size === 'medium'
      ? 'h-[120px] w-fit mx-auto p-2 flex items-center justify-center'
      : size === 'shrunk'
        ? 'h-[108px] w-fit mx-auto p-1.5 flex items-center justify-center'
        : 'w-full p-2.5'}"
  >
    <div
      class="relative overflow-hidden rounded-[12px] bg-panel {size === 'medium' || size === 'shrunk'
        ? 'h-full aspect-[2/1]'
        : 'w-full aspect-[2/1]'}"
    >
      <canvas
        bind:this={canvas}
        width={512}
        height={256}
        class="block h-full w-full"
        style="image-rendering: pixelated;"
      ></canvas>

      <!-- Faint 128x64 pixel-grid overlay -->
      <div
        class="pointer-events-none absolute inset-0"
        style="background-image: linear-gradient(to right, rgba(0,0,0,0.2) 1px, transparent 1px), linear-gradient(to bottom, rgba(0,0,0,0.2) 1px, transparent 1px); background-size: calc(100% / 128) calc(100% / 64);"
        aria-hidden="true"
      ></div>
    </div>

    {#if showGestureBadge && lastGesture}
      <div
        class="pointer-events-none absolute top-4 right-4 rounded-full bg-blossom px-3 py-1 text-[#141210] text-[12px] leading-none font-medium capitalize"
      >
        {lastGesture}
      </div>
    {/if}
  </div>
{/if}
