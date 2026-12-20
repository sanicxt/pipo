<script lang="ts">
    import {
        sendCommand,
        bleState,
        getSettingsTd,
        setSettingsTd,
        getBleWindowMs,
        setBleWindowMs,
        getSettingsSt,
        setSettingsSt,
        getBattery,
    } from "$lib/ble.svelte";

    let touchHoldDelay = $derived(getSettingsTd());
    let bleWindowMs = $derived(getBleWindowMs());
    let sleepTimer = $derived(getSettingsSt());
    let battery = $derived(getBattery());
    // Battery hardware is fixed per firmware build; the card only shows it.
    let batteryFitted = $derived(bleState.hardware.battery !== 1);

    let props = $derived(bleState.hardware.props);
    const pin = (p: number | undefined) => (p === undefined || p < 0 ? "—" : `GPIO${p}`);

    async function updateTouchHoldDelay(value: number) {
        setSettingsTd(value);
        await sendCommand(`s:td=${value}`);
    }

    async function updateBleWindow(value: number) {
        setBleWindowMs(value);
        await sendCommand(`ble:win=${value}`);
    }

    async function updateSleepTimer(value: number) {
        setSettingsSt(value);
        await sendCommand(`s:st=${value}`);
    }

    let rebooting = $state(false);

    async function rebootDevice() {
        rebooting = true;
        await sendCommand("restart");
        // Device disconnects on reboot; show spinner briefly
        setTimeout(() => {
            rebooting = false;
        }, 3000);
    }

    // BLE Device Name — synced from bleState (populated when ble:name response arrives)
    let deviceName = $state('');
    let deviceNameSaved = $state(false);
    let deviceNameLoading = $state(false);

    let nameInitialized = false;

    // When connected, request the current name
    $effect(() => {
        if (bleState.connected && !nameInitialized) {
            sendCommand('ble:name'); 
        }
    });

    // Only copy from bleState to local deviceName ONCE 
    // This allows the user to delete/clear the input without it popping back.
    $effect(() => {
        if (bleState.bleDeviceName && !nameInitialized) {
            deviceName = bleState.bleDeviceName;
            nameInitialized = true;
        }
    });

    async function saveDeviceName() {
        if (!deviceName.trim() || !bleState.connected) return;
        deviceNameLoading = true;
        deviceNameSaved = false;
        await sendCommand(`ble:name=${deviceName.trim()}`);
        deviceNameLoading = false;
        deviceNameSaved = true;
        // Update local bleState to reflect the new saved name
        bleState.bleDeviceName = deviceName.trim();
        setTimeout(() => deviceNameSaved = false, 3000);
    }
</script>

<div class="bento-card bg-bento-green p-6 space-y-5" style="--slider-thumb: var(--color-bento-green)">
    <!-- Header -->
    <div class="mb-4 border-b-2 border-bento-border pb-2">
        <h2 class="font-display text-xl uppercase">Power Settings</h2>
        <p class="text-sm font-bold opacity-80">BLE power management</p>
    </div>

    <!-- BLE Device Name -->
    <div class="p-4 bg-paper border-2 border-bento-border shadow-[2px_2px_0px_0px_var(--color-bento-border)] rounded-xl space-y-3">
        <div class="flex items-center gap-3">
            <div class="w-10 h-10 rounded-lg border-2 border-bento-border bg-bento-pink flex items-center justify-center">
                <svg class="w-5 h-5 text-ink" fill="none" stroke="currentColor" viewBox="0 0 24 24">
                    <path stroke-linecap="round" stroke-linejoin="round" stroke-width="2" d="M7 7h.01M7 3h5c.512 0 1.024.195 1.414.586l7 7a2 2 0 010 2.828l-7 7a2 2 0 01-2.828 0l-7-7A2 2 0 013 12V7a4 4 0 014-4z" />
                </svg>
            </div>
            <div>
                <span class="text-ink text-sm font-black uppercase tracking-wider">Device Name</span>
                <p class="text-ink/60 text-xs font-bold">Shown when scanning Bluetooth</p>
            </div>
        </div>
        <div class="flex gap-2">
            <input
                type="text"
                bind:value={deviceName}
                maxlength={30}
                placeholder="e.g. Pipo"
                disabled={!bleState.connected}
                class="flex-1 px-3 py-2 bg-paper border-2 border-bento-border rounded-xl text-ink text-sm font-bold font-mono
                       placeholder:text-ink/40 focus:outline-none focus:shadow-[2px_2px_0px_0px_var(--color-bento-border)]
                       disabled:opacity-50 shadow-[2px_2px_0px_0px_var(--color-bento-border)]"
            />
            <button
                onclick={saveDeviceName}
                disabled={!bleState.connected || deviceNameLoading || !deviceName.trim()}
                class="bento-button px-4 py-2 bg-bento-yellow text-ink text-sm disabled:opacity-50"
            >
                {#if deviceNameLoading}
                    Saving…
                {:else if deviceNameSaved}
                    ✓ Saved
                {:else}
                    Save
                {/if}
            </button>
        </div>
        {#if deviceNameSaved}
            <p class="text-ink/60 font-bold text-[10px]">Name saved — restart device to apply</p>
        {/if}
    </div>

    <!-- Touch Hold Delay -->
    <div class="mt-4 p-4 bg-paper border-2 border-bento-border shadow-[2px_2px_0px_0px_var(--color-bento-border)] rounded-xl space-y-3">
        <div class="flex items-center justify-between">
            <div class="flex items-center gap-3">
                <div class="w-10 h-10 rounded-lg border-2 border-bento-border bg-bento-blue flex items-center justify-center">
                    <svg class="w-5 h-5 text-ink" fill="none" stroke="currentColor" viewBox="0 0 24 24">
                        <path stroke-linecap="round" stroke-linejoin="round" stroke-width="2" d="M9 11V6a3 3 0 016 0v5m-6 0h6m-6 0v5a3 3 0 006 0v-5" />
                    </svg>
                </div>
                <div>
                    <div class="text-ink font-black uppercase text-sm">Touch Hold to Sleep</div>
                    <div class="text-ink/60 font-bold text-xs">Long touch duration before deep sleep</div>
                </div>
            </div>
            <span class="text-ink font-mono font-bold text-xs px-2 py-0.5 bg-paper border-2 border-bento-border rounded-lg shadow-[2px_2px_0px_0px_var(--color-bento-border)]">
                {(touchHoldDelay / 1000).toFixed(1)}s
            </span>
        </div>

        <input
            type="range"
            min="1000"
            max="15000"
            step="500"
            value={touchHoldDelay}
            onchange={(e) => updateTouchHoldDelay(parseInt(e.currentTarget.value))}
            disabled={!bleState.connected}
            class="slider"
        />

        <div class="flex justify-between text-[10px] text-ink/60 font-bold px-1">
            <span>1s</span>
            <span>15s</span>
        </div>
    </div>

    <!-- Board hardware (fixed in firmware, read-only) -->
    <div class="mt-3 p-4 bg-paper border-2 border-bento-border shadow-[2px_2px_0px_0px_var(--color-bento-border)] rounded-xl space-y-3">
        <div class="flex items-center gap-3">
            <div class="w-10 h-10 rounded-lg border-2 border-bento-border bg-bento-yellow flex items-center justify-center">
                <svg class="w-5 h-5 text-ink" fill="none" stroke="currentColor" viewBox="0 0 24 24">
                    <path stroke-linecap="round" stroke-linejoin="round" stroke-width="2" d="M9 3H5a2 2 0 00-2 2v4m6-6h10a2 2 0 012 2v4M9 3v18m0 0h10a2 2 0 002-2V9M9 21H5a2 2 0 01-2-2V9m0 0h18" />
                </svg>
            </div>
            <div>
                <div class="text-ink font-black uppercase text-sm">Board Hardware</div>
                <div class="text-ink/60 font-bold text-xs">Set in firmware · update via OTA to change</div>
            </div>
        </div>

        {#if props}
            <dl class="grid grid-cols-2 gap-x-4 gap-y-1.5 text-xs font-bold">
                <dt class="text-ink/60">Board</dt>
                <dd class="text-ink font-mono text-right {props.board === 'unknown' ? 'text-red-600' : ''}">{props.board === "unknown" ? "unknown · safe mode" : props.board}</dd>
                <dt class="text-ink/60">Display</dt>
                <dd class="text-ink font-mono uppercase text-right">{props.panel} @ {props.addr}</dd>
                <dt class="text-ink/60">I2C (SDA / SCL)</dt>
                <dd class="text-ink font-mono text-right">{pin(props.sda)} / {pin(props.scl)}</dd>
                <dt class="text-ink/60">IMU</dt>
                <dd class="text-ink font-mono uppercase text-right">{props.imu}</dd>
                <dt class="text-ink/60">Touch</dt>
                <dd class="text-ink font-mono text-right">{props.touch_mode === "off" ? "—" : `${pin(props.touch_pin)} (${props.touch_mode})`}</dd>
                <dt class="text-ink/60">Power rail</dt>
                <dd class="text-ink font-mono text-right">{pin(props.power_rail_pin)}</dd>
                <dt class="text-ink/60">Buzzer</dt>
                <dd class="text-ink font-mono text-right">{pin(props.buzzer_pin)}</dd>
                <dt class="text-ink/60">Status LED</dt>
                <dd class="text-ink font-mono text-right">{pin(props.status_led_pin)}</dd>
                <dt class="text-ink/60">Power</dt>
                <dd class="text-ink font-mono text-right">{props.battery ? "battery · saving on" : "USB · full speed"}</dd>
                <dt class="text-ink/60">Battery gauge</dt>
                <dd class="text-ink font-mono text-right">{props.battery_adc_pin < 0 ? "—" : `${pin(props.battery_adc_pin)} ×${props.battery_divider_ratio}`}</dd>
            </dl>
        {:else}
            <p class="text-ink/60 text-xs font-bold">{bleState.connected ? "Waiting for device…" : "Connect to see the board's hardware."}</p>
        {/if}

        <!-- Reboot Button -->
        <button
            onclick={rebootDevice}
            disabled={!bleState.connected || rebooting}
            class="bento-button w-full flex items-center justify-center gap-2 py-2.5 {bleState.connected && !rebooting ? 'bg-bento-peach text-ink' : 'bg-paper text-ink'} transition-all disabled:opacity-50"
        >
            {#if rebooting}
                <span class="flex items-center justify-center gap-2">
                    <svg class="w-4 h-4 animate-spin" fill="none" viewBox="0 0 24 24">
                        <circle class="opacity-25" cx="12" cy="12" r="10" stroke="currentColor" stroke-width="4" />
                        <path class="opacity-75" fill="currentColor" d="M4 12a8 8 0 018-8v8z" />
                    </svg>
                    Rebooting...
                </span>
            {:else}
                Reboot Device
            {/if}
        </button>
    </div>

    <!-- BLE Active Window (battery boards only; USB boards always advertise) -->
    {#if !props || props.battery}
    <div class="mt-3 p-4 bg-paper border-2 border-bento-border shadow-[2px_2px_0px_0px_var(--color-bento-border)] rounded-xl space-y-3">
        <div class="flex items-center justify-between gap-3">
            <div class="flex items-center gap-3">
                <div class="w-10 h-10 rounded-lg border-2 border-bento-border bg-bento-green flex items-center justify-center">
                    <svg class="w-5 h-5 text-ink" fill="none" stroke="currentColor" viewBox="0 0 24 24">
                        <path stroke-linecap="round" stroke-linejoin="round" stroke-width="2" d="M13 7l-5 5m0 0l5 5m-5-5h12" />
                    </svg>
                </div>
                <div>
                    <div class="text-ink font-black uppercase text-sm">BLE Active Window</div>
                    <div class="text-ink/60 font-bold text-xs">Auto-off timer after boot or touch wake</div>
                </div>
            </div>
            <span class="text-ink font-mono font-bold text-xs px-2 py-0.5 bg-paper border-2 border-bento-border rounded-lg shadow-[2px_2px_0px_0px_var(--color-bento-border)]">
                {(bleWindowMs / 1000).toFixed(0)}s
            </span>
        </div>

        <input
            type="range"
            min="20000"
            max="600000"
            step="5000"
            value={bleWindowMs}
            onchange={(e) => updateBleWindow(parseInt(e.currentTarget.value))}
            disabled={!bleState.connected}
            class="slider"
        />

        <div class="flex justify-between text-[10px] text-ink/60 font-bold px-1">
            <span>20s</span>
            <span>10m</span>
        </div>
    </div>

    <!-- Battery (fixed per firmware build) -->
    {#if batteryFitted}
        <div class="mt-3 p-4 bg-paper border-2 border-bento-border shadow-[2px_2px_0px_0px_var(--color-bento-border)] rounded-xl">
            <div class="flex items-center justify-between gap-3">
                <div class="flex items-center gap-3">
                    <div class="w-10 h-10 rounded-lg border-2 border-bento-border bg-bento-blue flex items-center justify-center">
                        <svg class="w-5 h-5 text-ink" fill="none" stroke="currentColor" viewBox="0 0 24 24">
                            <rect x="2" y="7" width="17" height="10" rx="2" stroke-width="2" />
                            <path stroke-linecap="round" stroke-width="2" d="M22 11v2" />
                        </svg>
                    </div>
                    <div>
                        <div class="text-ink font-black uppercase text-sm">Battery</div>
                        <div class="text-ink/60 font-bold text-xs">Tap the level to refresh</div>
                    </div>
                </div>
                <button
                    class="text-ink font-mono font-bold text-xs px-2 py-0.5 bg-paper border-2 border-bento-border rounded-lg shadow-[2px_2px_0px_0px_var(--color-bento-border)] disabled:opacity-50"
                    onclick={() => sendCommand("bat")}
                    disabled={!bleState.connected}
                    title="Refresh"
                >
                    {#if battery.pct < 0}
                        No cell
                    {:else}
                        {battery.pct}% · {(battery.mv / 1000).toFixed(2)}V
                    {/if}
                </button>
            </div>
        </div>
    {/if}

    {/if}

    <!-- Sleep Timer -->
    <div class="mt-3 p-4 bg-paper border-2 border-bento-border shadow-[2px_2px_0px_0px_var(--color-bento-border)] rounded-xl space-y-3">
        <div class="flex items-center justify-between gap-3">
            <div class="flex items-center gap-3">
                <div class="w-10 h-10 rounded-lg border-2 border-bento-border bg-bento-yellow flex items-center justify-center">
                    <svg class="w-5 h-5 text-ink" fill="none" stroke="currentColor" viewBox="0 0 24 24">
                        <path stroke-linecap="round" stroke-linejoin="round" stroke-width="2" d="M12 3v3m0 12v3m9-9h-3M6 12H3m15.364 6.364l-2.121-2.121M7.757 7.757L5.636 5.636m12.728 0l-2.121 2.121M7.757 16.243l-2.121 2.121" />
                    </svg>
                </div>
                <div>
                    <div class="text-ink font-black uppercase text-sm">Sleep Timer</div>
                    <div class="text-ink/60 font-bold text-xs">Auto-sleep after this many minutes (0 = off)</div>
                </div>
            </div>
            <span class="text-ink font-mono font-bold text-xs px-2 py-0.5 bg-paper border-2 border-bento-border rounded-lg shadow-[2px_2px_0px_0px_var(--color-bento-border)]">
                {sleepTimer === 0 ? 'Off' : `${sleepTimer}m`}
            </span>
        </div>

        <input
            type="range"
            min="0"
            max="120"
            step="5"
            value={sleepTimer}
            onchange={(e) => updateSleepTimer(parseInt(e.currentTarget.value))}
            disabled={!bleState.connected}
            class="slider"
        />

        <div class="flex justify-between text-[10px] text-ink/60 font-bold px-1">
            <span>Off</span>
            <span>2h</span>
        </div>
    </div>
</div>
