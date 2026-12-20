<script lang="ts">
    import { sendCommand, bleState, getSettingsCt, setSettingsCt } from "$lib/ble.svelte.ts";

    async function applyContrast() {
        if (!bleState.connected) return;
        await sendCommand(`display:contrast=${getSettingsCt()}`);
    }
</script>

<div class="bento-card bg-bento-blue p-6 space-y-5" style="--slider-thumb: var(--color-bento-blue)">
    <!-- Header -->
    <div class="mb-4 border-b-2 border-bento-border pb-2">
        <h2 class="font-display text-xl uppercase">Display Settings</h2>
        <p class="text-sm font-bold opacity-80">OLED panel</p>
    </div>

    <!-- Panel type is fixed per firmware build -->
    <div class="flex items-center justify-between p-3 bg-paper border-2 border-bento-border shadow-[2px_2px_0px_0px_var(--color-bento-border)] rounded-xl">
        <div>
            <div class="text-ink text-xs font-bold uppercase tracking-wider">Panel</div>
            <div class="text-ink/60 font-bold text-xs">Set in firmware</div>
        </div>
        <span class="text-ink font-mono font-bold text-xs px-2 py-0.5 bg-paper border-2 border-bento-border rounded-lg shadow-[2px_2px_0px_0px_var(--color-bento-border)] uppercase">
            {bleState.connected && bleState.display.type ? `${bleState.display.type} @ ${bleState.display.addr}` : "—"}
        </span>
    </div>

    <!-- Display Brightness Slider -->
    <div class="space-y-2 p-3 bg-paper border-2 border-bento-border shadow-[2px_2px_0px_0px_var(--color-bento-border)] rounded-xl">
        <div class="flex items-center justify-between">
            <div class="flex items-center gap-2">
                <svg class="w-3.5 h-3.5 text-ink" fill="none" stroke="currentColor" viewBox="0 0 24 24">
                    <path stroke-linecap="round" stroke-linejoin="round" stroke-width="2" d="M12 3v1m0 16v1m9-9h-1M4 12H3m15.364-6.364l-.707.707M6.343 17.657l-.707.707m12.728 0l-.707-.707M6.343 6.343l-.707-.707M12 8a4 4 0 100 8 4 4 0 000-8z" />
                </svg>
                <span class="text-ink/80 text-xs font-bold uppercase tracking-wider">Display Brightness</span>
            </div>
            <span class="text-ink font-mono font-bold text-xs px-2 py-0.5 bg-paper border-2 border-bento-border rounded-lg shadow-[2px_2px_0px_0px_var(--color-bento-border)]">{Math.round((getSettingsCt() / 255) * 100)}%</span>
        </div>
        <input
            type="range"
            min="0"
            max="255"
            value={getSettingsCt()}
            oninput={(e) => setSettingsCt(parseInt(e.currentTarget.value))}
            onchange={applyContrast}
            disabled={!bleState.connected}
            class="slider"
        />
    </div>
</div>
