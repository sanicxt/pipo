/// <reference lib="dom" />

// Svelte 5 state management using $state rune in .svelte.ts file
import { BLE_CONFIG } from './ble-config.ts';

declare global {
    interface Navigator {
        bluetooth: any;
    }
}

type BluetoothDevice = any;
type BluetoothRemoteGATTCharacteristic = any;

// Board properties reported by the firmware (hw:status / sync "hardware.props").
// Pins are ESP32-C3 GPIO numbers; -1 = not fitted.
export interface HardwareProps {
    board: string; panel: string; addr: string; w: number; h: number; sda: number; scl: number;
    imu: string; touch_mode: 'off' | 'fixed' | 'detect'; touch_pin: number;
    power_rail_pin: number; buzzer_pin: number; status_led_pin: number;
    battery_adc_pin: number; battery: 0 | 1; battery_divider_ratio: number;
}

// Gesture mapping type
export type GestureMapping = { name: string; action: string };

// Reactive state object
export const bleState = $state({
    connected: false,
    connecting: false,
    connectError: '',
    otaRunning: false,
    lastStatus: '',
    lastGesture: '',
    shuffleEnabled: true,
    shuffleExprMin: 2,
    shuffleExprMax: 5,
    shuffleNeutralMin: 2,
    shuffleNeutralMax: 5,
    breathingEnabled: true,
    breathingIntensity: 0.08,
    breathingSpeed: 0.3,
    settings: {
        ew: 36, eh: 36, es: 10, er: 8,
        mw: 20, lt: 1000, vt: 2000, bi: 3,
        gs: 6, os: 12, ss: 10, td: 3000, // gaze speed, openness speed, squish speed, touch hold delay (ms)
        tr: 0, dp: 60, ee: 1, // ee = eye side edges (0=off,1=dotted,2=solid); expression transition style (0=auto,1=morph,2=slide,3=turn,4=wipe), 3D depth (0-100)
        ct: 127, nd: 5000, st: 0, // contrast (0-255), notification duration (ms), sleep timer (minutes, 0=off)
        wifiMode: 0 // 0=off,1=on
    },
    display: {
        type: 'sh1106',  // sh1106 or ssd1306
        addr: '0x3c'     // I2C address
    },
    gestureMatching: false,
    gestureInverted: false,
    gestureReactionTime: 1500,
    gestureConfidence: 70,
    gestureCooldown: 2000,
    gestureShakeThreshold: 200.0,
    gesturePatThreshold: 0.32,
    gestureSwipeThreshold: 0.45,
    gestureTouchThreshold: 0.05,
    gesturePickupTiltDeg: 30.0,
    gestureMappings: [] as GestureMapping[],  // synced from ESP32
    bleDeviceName: '',  // BLE device name (loaded on connect)
    bleWindowMs: 60000,
    clockEnabled: false,
    clockTimezoneOffset: 0,
    clockSeconds: 0,
    clock24Hour: true,
    hardware: {
        display: 0, gyro: 0, buzzer: 0, touch: 0, power: 0, battery: 1,
        // Board properties, fixed in firmware (config.hpp) and read-only here.
        props: null as HardwareProps | null
    },
    battery: { on: false, mv: 0, pct: -1 }, // pct -1 = unknown / no cell
    wifi: { ssid: '', status: '', pass: '' },
    wifiAps: [] as { ssid: string; rssi: number; auth: number }[],
    // Gesture calibration state (synced from device)
    calPhase: 'idle' as 'idle' | 'wait' | 'capturing' | 'complete' | 'timeout',
    calGesture: '' as string,
    calPeak: 0 as number,
    calNewThreshold: 0 as number,
    calOldThreshold: 0 as number,
    calCaptureMs: 0 as number,
    calSamples: 0 as number,
});

// BLE device and characteristics
let device: BluetoothDevice | null = null;
let commandChar: BluetoothRemoteGATTCharacteristic | null = null;
let statusChar: BluetoothRemoteGATTCharacteristic | null = null;
let gestureChar: BluetoothRemoteGATTCharacteristic | null = null;
// OTA characteristics (populated on connect if OTA service is present)
let otaControlChar: BluetoothRemoteGATTCharacteristic | null = null;
let otaDataChar: BluetoothRemoteGATTCharacteristic | null = null;

let statusListener: ((e: Event) => void) | null = null;
let gestureListener: ((e: Event) => void) | null = null;

// Getters
export function getConnected() { return bleState.connected; }
export function getConnecting() { return bleState.connecting; }
export function getConnectError() { return bleState.connectError; }
export function getOtaRunning() { return bleState.otaRunning; }
export function getLastStatus() { return bleState.lastStatus; }
export function getLastGesture() { return bleState.lastGesture; }
export function getShuffleEnabled() { return bleState.shuffleEnabled; }
export function getShuffleExprMin() { return bleState.shuffleExprMin; }
export function getShuffleExprMax() { return bleState.shuffleExprMax; }
export function getShuffleNeutralMin() { return bleState.shuffleNeutralMin; }
export function getShuffleNeutralMax() { return bleState.shuffleNeutralMax; }
export function getBreathingEnabled() { return bleState.breathingEnabled; }
export function getBreathingIntensity() { return bleState.breathingIntensity; }
export function getBreathingSpeed() { return bleState.breathingSpeed; }

// Appearance getters
export function getSettingsEw() { return bleState.settings.ew; }
export function getSettingsEh() { return bleState.settings.eh; }
export function getSettingsEs() { return bleState.settings.es; }
export function getSettingsEr() { return bleState.settings.er; }
export function getSettingsMw() { return bleState.settings.mw; }
export function getSettingsLt() { return bleState.settings.lt; }
export function getSettingsVt() { return bleState.settings.vt; }
export function getSettingsBi() { return bleState.settings.bi; }
export function getSettingsGs() { return bleState.settings.gs; }
export function getSettingsOs() { return bleState.settings.os; }
export function getSettingsSs() { return bleState.settings.ss; }
export function getSettingsTd() { return bleState.settings.td; }
export function getBattery() { return bleState.battery; }
export function getSettingsCt() { return bleState.settings.ct; }
export function getSettingsNd() { return bleState.settings.nd; }
export function getSettingsSt() { return bleState.settings.st; }
export function getSettingsTr() { return bleState.settings.tr; }
export function getSettingsDp() { return bleState.settings.dp; }
export function getSettingsEe() { return bleState.settings.ee; }


export function getGestureMatching() { return bleState.gestureMatching; }
export function getGestureInverted() { return bleState.gestureInverted; }
export function getGestureReactionTime() { return bleState.gestureReactionTime; }
export function getGestureConfidence() { return bleState.gestureConfidence; }
export function getGestureCooldown() { return bleState.gestureCooldown; }
export function getGestureShakeThreshold() { return bleState.gestureShakeThreshold; }
export function getGesturePatThreshold() { return bleState.gesturePatThreshold; }
export function getGestureSwipeThreshold() { return bleState.gestureSwipeThreshold; }
export function getGestureTouchThreshold() { return bleState.gestureTouchThreshold; }
export function getGesturePickupTiltDeg() { return bleState.gesturePickupTiltDeg; }

export function getGestureMappings() { return bleState.gestureMappings; }
export function getBleWindowMs() { return bleState.bleWindowMs; }
export function getClockEnabled() { return bleState.clockEnabled; }
export function getClockSeconds() { return bleState.clockSeconds; }
export function getClockTimezoneOffset() { return bleState.clockTimezoneOffset; }
export function getClock24Hour() { return bleState.clock24Hour; }
export function getHardware() { return bleState.hardware; }

// ==================== Gesture hardware requirements ====================

export function gestureRequiresGyro(name: string): boolean {
    if (name === 'shake' || name === 'pickup' || name === 'swipe') return true;
    if (name === 'pat') return bleState.hardware.gyro === 0;
    return false;
}

export function gestureRequiresTouch(name: string): boolean {
    return name === 'pat' || name === 'swipe';
}

export function gestureSupported(name: string): boolean {
    const needsGyro = gestureRequiresGyro(name);
    const needsTouch = gestureRequiresTouch(name);
    if (needsGyro && bleState.hardware.gyro !== 0) return false;
    if (needsTouch && bleState.hardware.touch !== 0) return false;
    return true;
}

export function gestureBadge(name: string): string {
    const supported = gestureSupported(name);
    const needsGyro = gestureRequiresGyro(name);
    const needsTouch = gestureRequiresTouch(name);
    if (!supported && needsGyro && bleState.hardware.gyro !== 0) return 'Needs gyro';
    if (!supported && needsTouch) return 'Needs touch';
    if (name === 'pat' && bleState.hardware.gyro !== 0 && bleState.hardware.touch === 0) return 'Touch only';
    return '';
}

export function getWifiSsid() {
    return bleState.wifi.ssid;
}

export function getWifiStatus() {
    return bleState.wifi.status;
}

export function getWifiPass() {
    return bleState.wifi.pass;
}

export function getWifiMode() {
    return bleState.settings.wifiMode;
}

export function getWifiAps() {
    return bleState.wifiAps;
}

// Setters
export function setShuffleEnabled(val: boolean) { bleState.shuffleEnabled = val; }
export function setShuffleExprMin(val: number) { bleState.shuffleExprMin = val; }
export function setShuffleExprMax(val: number) { bleState.shuffleExprMax = val; }
export function setShuffleNeutralMin(val: number) { bleState.shuffleNeutralMin = val; }
export function setShuffleNeutralMax(val: number) { bleState.shuffleNeutralMax = val; }
export function setBreathingEnabled(val: boolean) { bleState.breathingEnabled = val; }
export function setBreathingIntensity(val: number) { bleState.breathingIntensity = val; }
export function setBreathingSpeed(val: number) { bleState.breathingSpeed = val; }

// Appearance setters
export function setSettingsEw(val: number) { bleState.settings.ew = val; }
export function setSettingsEh(val: number) { bleState.settings.eh = val; }
export function setSettingsEs(val: number) { bleState.settings.es = val; }
export function setSettingsEr(val: number) { bleState.settings.er = val; }
export function setSettingsMw(val: number) { bleState.settings.mw = val; }
export function setSettingsLt(val: number) { bleState.settings.lt = val; }
export function setSettingsVt(val: number) { bleState.settings.vt = val; }
export function setSettingsBi(val: number) { bleState.settings.bi = val; }
export function setSettingsGs(val: number) { bleState.settings.gs = val; }
export function setSettingsOs(val: number) { bleState.settings.os = val; }
export function setSettingsSs(val: number) { bleState.settings.ss = val; }
export function setSettingsTd(val: number) { bleState.settings.td = val; }

export function setSettingsCt(val: number) { bleState.settings.ct = val; }
export function setSettingsNd(val: number) { bleState.settings.nd = val; }
export function setSettingsSt(val: number) { bleState.settings.st = val; }
export function setSettingsTr(val: number) { bleState.settings.tr = val; }
export function setSettingsDp(val: number) { bleState.settings.dp = val; }
export function setSettingsEe(val: number) { bleState.settings.ee = val; }


export async function saveWifiCredentials(ssid: string, pass: string) {
    await sendCommand(`wifi:ssid=${ssid}`);
    await sendCommand(`wifi:pass=${pass}`);
}

export async function sendWifiSync() {
    await sendCommand('wifi:sync');
}

export function setWifiMode(mode: number) {
    bleState.settings.wifiMode = mode;
    sendCommand(`set:wm=${mode}`);
}

export async function fetchWifiCredentials() {
    await sendCommand('wifi:get');
}

export async function sendWifiScan() {
    await sendCommand('wifi:scan');
}

export function setGestureMatching(val: boolean) { bleState.gestureMatching = val; }
export function setGestureInverted(val: boolean) { bleState.gestureInverted = val; }
export function setGestureReactionTime(val: number) { bleState.gestureReactionTime = val; }
export function setGestureConfidence(val: number) { bleState.gestureConfidence = val; }
export function setGestureCooldown(val: number) { bleState.gestureCooldown = val; }
export function setGestureShakeThreshold(val: number) { bleState.gestureShakeThreshold = val; }
export function setGesturePatThreshold(val: number) { bleState.gesturePatThreshold = val; }
export function setGestureSwipeThreshold(val: number) { bleState.gestureSwipeThreshold = val; }
export function setGestureTouchThreshold(val: number) { bleState.gestureTouchThreshold = val; }
export function setGesturePickupTiltDeg(val: number) { bleState.gesturePickupTiltDeg = val; }

export function setBleWindowMs(val: number) { bleState.bleWindowMs = val; }
export function setClockEnabled(val: boolean) { bleState.clockEnabled = val; }
export function setClockSeconds(val: number) { bleState.clockSeconds = val; }
export function setClockTimezoneOffset(val: number) { bleState.clockTimezoneOffset = val; }
export function setClock24Hour(val: boolean) { bleState.clock24Hour = val; }

export async function connect(): Promise<boolean> {
    bleState.connecting = true;
    bleState.connectError = '';
    try {
        if (typeof navigator.bluetooth === 'undefined') {
            throw new Error('Web Bluetooth not supported in this browser');
        }

        device = await navigator.bluetooth.requestDevice({
            filters: [{ services: [BLE_CONFIG.SERVICE_UUID] }],
            optionalServices: [BLE_CONFIG.SERVICE_UUID, BLE_CONFIG.OTA_SERVICE_UUID],
        });

        await setupConnection();
        return true;
    } catch (error: any) {
        console.error('BLE connection failed:', error);
        bleState.connecting = false;
        bleState.connectError = error?.name === 'NotFoundError'
            ? 'No device selected'
            : error?.message || 'Connection failed';
        setTimeout(() => { if (bleState.connectError === (error?.message || '')) bleState.connectError = ''; }, 10000);
        return false;
    }
}

export async function reconnect(): Promise<boolean> {
    bleState.connecting = true;
    bleState.connectError = '';
    try {
        if (typeof navigator.bluetooth === 'undefined') {
            throw new Error('Web Bluetooth not supported in this browser');
        }

        const devices = await navigator.bluetooth.getDevices();
        const pipoDevice = devices.find(d =>
            d.name?.includes('Testkit') ||
            d.gatt?.connected === false
        );

        if (!pipoDevice) {
            throw new Error('No paired Pipo device found');
        }

        device = pipoDevice;
        await setupConnection();
        return true;
    } catch (error: any) {
        console.error('BLE reconnect failed:', error);
        bleState.connecting = false;
        bleState.connectError = error?.message || 'Reconnect failed';
        setTimeout(() => { if (bleState.connectError === (error?.message || '')) bleState.connectError = ''; }, 10000);
        return false;
    }
}

async function setupConnection(): Promise<void> {
  try {
    const server = await device.gatt!.connect();
    const service = await server.getPrimaryService(BLE_CONFIG.SERVICE_UUID);

    commandChar = await service.getCharacteristic(BLE_CONFIG.COMMAND_CHAR_UUID);
    statusChar = await service.getCharacteristic(BLE_CONFIG.STATUS_CHAR_UUID);
    gestureChar = await service.getCharacteristic(BLE_CONFIG.GESTURE_CHAR_UUID);

    try {
        const otaService = await server.getPrimaryService(BLE_CONFIG.OTA_SERVICE_UUID);
        otaControlChar = await otaService.getCharacteristic(BLE_CONFIG.OTA_CONTROL_UUID);
        otaDataChar = await otaService.getCharacteristic(BLE_CONFIG.OTA_DATA_UUID);
        console.log('[BLE] OTA service ready');
    } catch (_) {
        otaControlChar = null;
        otaDataChar = null;
        console.warn('[BLE] OTA service not available on this firmware');
    }

    let statusBuffer = '';

    await statusChar.startNotifications();
    statusListener = (e: Event) => {
        const chunk = new TextDecoder().decode((e.target as BluetoothRemoteGATTCharacteristic).value!);
        console.log('[BLE RX Chunk]', chunk);

        if (chunk.startsWith('{') || (statusBuffer.startsWith('{') && !statusBuffer.endsWith('}'))) {
            statusBuffer += chunk;

            if (statusBuffer.endsWith('}')) {
                try {
                    const data = JSON.parse(statusBuffer);
                    console.log('[BLE RX JSON Sync]', data);

                    if (data.type === 'sync') {
                        if (data.settings) {
                            Object.keys(data.settings).forEach(key => {
                                if (key in bleState.settings) {
                                    (bleState.settings as any)[key] = data.settings[key];
                                }
                            });
                            if ('wm' in data.settings) bleState.settings.wifiMode = data.settings.wm;
                        }
                        if (data.display) {
                            if (data.display.type) bleState.display.type = data.display.type;
                                if (data.display.addr) bleState.display.addr = data.display.addr;
                            }
                            if (data.state) {
                                if ('shuf' in data.state) bleState.shuffleEnabled = (data.state.shuf === 1);
                            }
                            if (data.shuffle) {
                                if ('emin' in data.shuffle) bleState.shuffleExprMin = data.shuffle.emin;
                                if ('emax' in data.shuffle) bleState.shuffleExprMax = data.shuffle.emax;
                                if ('nmin' in data.shuffle) bleState.shuffleNeutralMin = data.shuffle.nmin;
                                if ('nmax' in data.shuffle) bleState.shuffleNeutralMax = data.shuffle.nmax;
                            }
                            if (data.breathing) {
                                if ('on' in data.breathing) bleState.breathingEnabled = (data.breathing.on === 1);
                                if ('i' in data.breathing) bleState.breathingIntensity = parseFloat(data.breathing.i);
                                if ('s' in data.breathing) bleState.breathingSpeed = parseFloat(data.breathing.s);
                            }
                            if (data.ble) {
                                if ('win' in data.ble) bleState.bleWindowMs = data.ble.win;
                            }
                            if (data.gesture) {
                                if ('gm' in data.gesture) bleState.gestureMatching = data.gesture.gm === 1;
                                if ('gi' in data.gesture) bleState.gestureInverted = data.gesture.gi === 1;
                                if ('rt' in data.gesture) bleState.gestureReactionTime = data.gesture.rt;
                                if ('cf' in data.gesture) bleState.gestureConfidence = data.gesture.cf;
                                if ('cd' in data.gesture) bleState.gestureCooldown = data.gesture.cd;
                                if ('gst' in data.gesture) bleState.gestureShakeThreshold = data.gesture.gst;
                                if ('gpt' in data.gesture) bleState.gesturePatThreshold = data.gesture.gpt;
                                if ('gvt' in data.gesture) bleState.gestureSwipeThreshold = data.gesture.gvt;
                                if ('gtt' in data.gesture) bleState.gestureTouchThreshold = data.gesture.gtt;
                                if ('gtd' in data.gesture) bleState.gesturePickupTiltDeg = data.gesture.gtd;
                                if (data.gesture.map && Array.isArray(data.gesture.map)) {
                                    bleState.gestureMappings = data.gesture.map.map((m: { n: string, a: string }) => ({
                                        name: m.n,
                                        action: m.a
                                    }));
                                }
                            }
                            if (data.clock) {
                                if ('on' in data.clock) bleState.clockEnabled = (data.clock.on === 1);
                                if ('tz' in data.clock) bleState.clockTimezoneOffset = data.clock.tz;
                                if ('sec' in data.clock) bleState.clockSeconds = data.clock.sec;
                                if ('fmt' in data.clock) bleState.clock24Hour = (data.clock.fmt === 24);
                            }
                            if (data.battery) {
                                if ('on' in data.battery) bleState.battery.on = data.battery.on === 1;
                                if ('mv' in data.battery) bleState.battery.mv = data.battery.mv;
                                if ('pct' in data.battery) bleState.battery.pct = data.battery.pct;
                            }
                            if (data.hardware) {
                                if ('battery' in data.hardware) bleState.hardware.battery = data.hardware.battery;
                                if (data.hardware.props) bleState.hardware.props = data.hardware.props;
                                if ('display' in data.hardware) bleState.hardware.display = data.hardware.display;
                                if ('gyro' in data.hardware) bleState.hardware.gyro = data.hardware.gyro;
                                if ('buzzer' in data.hardware) bleState.hardware.buzzer = data.hardware.buzzer;
                                if ('touch' in data.hardware) bleState.hardware.touch = data.hardware.touch;
                                if ('power' in data.hardware) bleState.hardware.power = data.hardware.power;
                            }
                            if (data.wifi) {
                                if ('ssid' in data.wifi) bleState.wifi.ssid = data.wifi.ssid;
                                if ('status' in data.wifi) bleState.wifi.status = data.wifi.status;
                            }
                        }

                        if (data.type === 'cal') {
                            bleState.calPhase = data.phase || 'idle';
                            bleState.calGesture = data.gesture || '';
                            bleState.calPeak = parseFloat(data.peak) || 0;
                            bleState.calNewThreshold = parseFloat(data.new) || 0;
                            bleState.calOldThreshold = parseFloat(data.old) || 0;
                            bleState.calCaptureMs = data.capture_ms || 0;
                            bleState.calSamples = data.samples || 0;
                            console.log('[BLE RX Cal]', bleState.calPhase, bleState.calGesture, 'peak:', bleState.calPeak);
                        }

                        if (data.type === 'hw') {
                            if ('display' in data) bleState.hardware.display = data.display;
                            if ('gyro' in data) bleState.hardware.gyro = data.gyro;
                            if ('buzzer' in data) bleState.hardware.buzzer = data.buzzer;
                            if ('touch' in data) bleState.hardware.touch = data.touch;
                            if ('power' in data) bleState.hardware.power = data.power;
                            if ('battery' in data) bleState.hardware.battery = data.battery;
                            if (data.props) bleState.hardware.props = data.props;
                        }

                        if (data.type === 'wifi') {
                            if ('ssid' in data) bleState.wifi.ssid = data.ssid;
                            if ('pass' in data) bleState.wifi.pass = data.pass;
                        }

                        if (data.type === 'wifi_scan') {
                            if ('aps' in data && Array.isArray(data.aps)) {
                                bleState.wifiAps = data.aps;
                            }
                        }

                        bleState.lastStatus = 'Sync complete';
                        statusBuffer = ''; // Clear buffer
                        return;
                    } catch (err) {
                        // Not complete yet or invalid JSON, keep buffering
                        console.log('Incomplete JSON chunk...');
                    }
                } else {
                    return; // Wait for more chunks
                }
            }

            // Parse gesture info response: [{"n":"neutral","a":""},{"n":"patpat","a":"happy"},...]
            if (chunk.startsWith('[{"n":')) {
                try {
                    const mappings = JSON.parse(chunk);
                    bleState.gestureMappings = mappings.map((m: { n: string, a: string }) => ({
                        name: m.n,
                        action: m.a
                    }));
                    console.log('[BLE] Gesture mappings synced:', bleState.gestureMappings);
                    return;
                } catch (err) {
                    console.error('Failed to parse gesture mappings:', err);
                }
            }

            // Fallback to legacy line-by-line parsing for non-JSON or broken messages
            const value = chunk;
            bleState.lastStatus = value;

            // Parse battery status: "bat:87% mv=3990 pin=1", "bat:none pin=1 mv=12", "bat:off"
            if (value.startsWith('bat:')) {
                const body = value.substring(4);
                bleState.battery.on = !body.startsWith('off');
                const mv = body.match(/mv=(\d+)/);
                bleState.battery.mv = mv ? parseInt(mv[1]) : 0;
                const pct = body.match(/^(\d+)%/);
                bleState.battery.pct = pct ? parseInt(pct[1]) : -1;
                return;
            }

            // Parse ble:name= response
            if (value.startsWith('ble:name=')) {
                bleState.bleDeviceName = value.substring(9).split(' ')[0]; // strip any trailing message
                return;
            }

            // Parse appearance and gesture settings
            const params = ['ew', 'eh', 'es', 'er', 'mw', 'lt', 'vt', 'bi', 'gs', 'os', 'ss', 'td', 'rt', 'cf', 'cd', 'gm', 'gtd'];
            if (value.includes('=') || value.includes('gs:')) {
                params.forEach(param => {
                    const match = value.match(new RegExp(`${param}=(\\d+(\\.\\d+)?)`));
                    if (match) {
                        const val = parseFloat(match[1]);
                        if (['ew', 'eh', 'es', 'er', 'mw', 'lt', 'vt', 'bi', 'gs', 'os', 'ss', 'td'].includes(param)) {
                            (bleState.settings as any)[param] = val;
                        } else if (param === 'rt') {
                            bleState.gestureReactionTime = val;
                        } else if (param === 'cf') {
                            bleState.gestureConfidence = val;
                        } else if (param === 'cd') {
                            bleState.gestureCooldown = val;
                        } else if (param === 'gm') {
                            bleState.gestureMatching = (val === 1);
                        } else if (param === 'gtd') {
                            bleState.gesturePickupTiltDeg = val;
                        }
                    }
                });
            }

            // Parse BLE window timer (ble:win=60000)
            const bleWinMatch = value.match(/ble:win=(\d+)/);
            if (bleWinMatch) {
                bleState.bleWindowMs = parseInt(bleWinMatch[1]);
            }

            // Robust Shuffle Parsing with Regex
            const shuffleMatch = value.match(/shuffle:\s*(on|off)/i);
            if (shuffleMatch) {
                const status = shuffleMatch[1].toUpperCase();
                bleState.shuffleEnabled = (status === 'ON');
            }

            // Parse ranges
            const exprMatch = value.match(/expr=(\d+)-(\d+)/);
            if (exprMatch) {
                bleState.shuffleExprMin = parseInt(exprMatch[1]);
                bleState.shuffleExprMax = parseInt(exprMatch[2]);
            }

            const neuMatch = value.match(/neutral=(\d+)-(\d+)/);
            if (neuMatch) {
                bleState.shuffleNeutralMin = parseInt(neuMatch[1]);
                bleState.shuffleNeutralMax = parseInt(neuMatch[2]);
            }

            // Parse breathing status (br:on/off i=0.08 s=0.3)
            const breathMatch = value.match(/br:(on|off)\s+i=([\d.]+)\s+s=([\d.]+)/);
            if (breathMatch) {
                bleState.breathingEnabled = (breathMatch[1] === 'on');
                bleState.breathingIntensity = parseFloat(breathMatch[2]);
                bleState.breathingSpeed = parseFloat(breathMatch[3]);
                console.log('[BLE] Breathing:', breathMatch[1], 'intensity:', breathMatch[2], 'speed:', breathMatch[3]);
            }

            const clockMatch = value.match(/clock:(on|off)\s+(\d{1,2}):(\d{2}):(\d{2})(?:\s+tz=(-?\d+))?(?:\s+fmt=(12|24))?/);
            if (clockMatch) {
                bleState.clockEnabled = (clockMatch[1] === 'on');
                bleState.clockSeconds = (parseInt(clockMatch[2]) * 3600) + (parseInt(clockMatch[3]) * 60) + parseInt(clockMatch[4]);
                if (clockMatch[5] !== undefined) {
                    bleState.clockTimezoneOffset = parseInt(clockMatch[5]);
                }
                if (clockMatch[6] !== undefined) {
                    bleState.clock24Hour = (clockMatch[6] === '24');
                }
            }

            const clockFmtMatch = value.match(/clock:fmt=(12|24)/);
            if (clockFmtMatch) {
                bleState.clock24Hour = (clockFmtMatch[1] === '24');
            }
        };
        statusChar.addEventListener('characteristicvaluechanged', statusListener);

        // Subscribe to gesture notifications
        await gestureChar.startNotifications();
        gestureListener = (e: Event) => {
            const value = new TextDecoder().decode((e.target as BluetoothRemoteGATTCharacteristic).value!);
            bleState.lastGesture = value;
        };
        gestureChar.addEventListener('characteristicvaluechanged', gestureListener);

        // Handle disconnect
        device.addEventListener('gattserverdisconnected', () => {
            cleanup();
        });

        bleState.connected = true;
        bleState.connecting = false;

        setTimeout(async () => {
            if (!device?.gatt?.connected) return;
            console.log('Requesting full device sync...');
            await sendCommand('s:');
            await new Promise(r => setTimeout(r, 120));
            await sendCommand(`clock:sync=${Date.now()},${new Date().getTimezoneOffset()}`);
        }, 300);
    } catch (error: any) {
        cleanup();
        throw error;
    }
}

function cleanup() {
    statusChar?.removeEventListener('characteristicvaluechanged', statusListener!);
    gestureChar?.removeEventListener('characteristicvaluechanged', gestureListener!);
    if (device?.gatt?.connected) {
        statusChar?.stopNotifications?.().catch(() => {});
        gestureChar?.stopNotifications?.().catch(() => {});
    }
    bleState.connected = false;
    bleState.connecting = false;
    commandChar = null;
    statusChar = null;
    gestureChar = null;
    device = null;
    statusListener = null;
    gestureListener = null;
}

export async function disconnect(): Promise<void> {
    if (device?.gatt?.connected) {
        device.gatt.disconnect();
    }
    cleanup();
}

let writeQueue: Promise<void> = Promise.resolve();

export async function sendCommand(cmd: string): Promise<void> {
    if (!commandChar || !device?.gatt?.connected) {
        if (commandChar) cleanup();
        throw new Error('Not connected');
    }
    writeQueue = writeQueue.then(async () => {
        if (!commandChar || !device?.gatt?.connected) {
            throw new Error('Not connected');
        }
        try {
            await commandChar.writeValue(new TextEncoder().encode(cmd));
            console.log('[BLE TX]', cmd);
        } catch (e) {
            cleanup();
            const msg = e instanceof Error ? e.message : 'Connection lost';
            bleState.connectError = msg;
            setTimeout(() => { if (bleState.connectError === msg) bleState.connectError = ''; }, 10000);
            throw e;
        }
    }).catch(() => {});
    return writeQueue;
}

// Check if Web Bluetooth is supported
export function isWebBluetoothSupported(): boolean {
    return typeof navigator !== 'undefined' && 'bluetooth' in navigator;
}

// ==================== Gesture Calibration ====================

export function resetCalibrationState() {
    bleState.calPhase = 'idle';
    bleState.calGesture = '';
    bleState.calPeak = 0;
    bleState.calNewThreshold = 0;
    bleState.calOldThreshold = 0;
    bleState.calCaptureMs = 0;
    bleState.calSamples = 0;
}

const CAL_GESTURE_NAMES: Record<string, string> = {
    pat: 'gcal:pat',
    shake: 'gcal:shake',
    swipe: 'gcal:swipe',
    pickup: 'gcal:pickup',
};

export async function startCalibration(gesture: string) {
    const cmd = CAL_GESTURE_NAMES[gesture];
    if (!cmd) return;
    resetCalibrationState();
    bleState.calGesture = gesture;
    bleState.calPhase = 'wait';
    await sendCommand(cmd);
}

export async function abortCalibration() {
    await sendCommand('gcal:stop');
    resetCalibrationState();
}

export async function pollCalibrationStatus() {
    await sendCommand('gcal:status');
}

// ==================== OTA firmware update ====================

const OTA_CTRL_REQUEST = new Uint8Array([0x01]);
const OTA_CTRL_DONE = new Uint8Array([0x04]);
const OTA_CTRL_REQUEST_ACK = 0x02;
const OTA_CTRL_REQUEST_NAK = 0x03;
const OTA_CTRL_DONE_ACK = 0x05;
const OTA_CTRL_DONE_NAK = 0x06;

export async function sendOTA(
    firmware: ArrayBuffer,
    onProgress: (percent: number, status: string) => void
): Promise<boolean> {
    if (!otaControlChar || !otaDataChar) {
        onProgress(0, 'OTA service not available — flash firmware first.');
        return false;
    }

    bleState.otaRunning = true;

    // 509 = ATT_MTU(512) - 3 byte ATT header — maximum per-packet payload.
    // Flow control uses OTA_CTRL_CREDIT (0x07) notifications: device ACKs every
    // CREDIT_BATCH packets so the browser can send the next burst without waiting
    // for a per-packet ATT response. This is 10-20× faster than writeValueWithResponse.
    const packetSize = 509;
    const CREDIT_BATCH = 128;  // must match OTA_CREDIT_BATCH in ota_manager.h

    // ── Disconnection watchdog ────────────────────────────────────────────────
    let aborted = false;
    let rejectPending: ((e: Error) => void) | null = null;
    // Credit counter — declared here so onDisconnect can reference it safely
    let credits = 0; // initialised to CREDIT_BATCH once CREDIT_BATCH is in scope below
    let creditWaiters: Array<() => void> = [];
    const onDisconnect = () => {
        aborted = true;
        rejectPending?.(new Error('BLE disconnected during OTA'));
        rejectPending = null;
        // Wake all credit waiters so consumeCredit detects aborted=true and throws
        creditWaiters.splice(0).forEach(w => w());
    };
    device?.addEventListener('gattserverdisconnected', onDisconnect);

    // ── ACK / Credit notification router ─────────────────────────────────────
    // Control char notifies two kinds of messages:
    //   • OTA_CTRL_CREDIT (0x07) — device processed a batch; send next burst
    //   • everything else        — protocol ACK (REQUEST_ACK, DONE_ACK, …)
    let resolveAck: ((val: number) => void) | null = null;
    const OTA_CTRL_CREDIT = 0x07;
    // Seed initial credits so the very first burst sends immediately (no wait).
    credits = CREDIT_BATCH;

    const handler = (e: Event) => {
        const code = (e.target as BluetoothRemoteGATTCharacteristic).value!.getUint8(0);
        console.log('[OTA] Control notify:', code);
        if (code === OTA_CTRL_CREDIT) {
            credits += CREDIT_BATCH;
            // Wake any waiter that was blocked on credits == 0
            const waiters = creditWaiters.splice(0);
            waiters.forEach(w => w());
        } else if (resolveAck) {
            const r = resolveAck; resolveAck = null; rejectPending = null; r(code);
        }
    };

    // Consume one credit, waiting if none are available.
    // Timeout is 15s to account for flash sector erases (~100-200ms each)
    // that can delay the device's credit notification.
    let creditTimeouts = 0;
    const MAX_CREDIT_TIMEOUTS = 3; // give up after 3 consecutive timeouts
    const consumeCredit = (): Promise<void> => {
        if (aborted) return Promise.reject(new Error('BLE disconnected during OTA'));
        if (credits > 0) { credits--; creditTimeouts = 0; return Promise.resolve(); }
        return new Promise<void>((res, rej) => {
            let timeoutId: ReturnType<typeof setTimeout>;
            let check: () => void;
            check = () => {
                if (aborted) { clearTimeout(timeoutId); rej(new Error('BLE disconnected during OTA')); return; }
                if (credits > 0) { credits--; creditTimeouts = 0; clearTimeout(timeoutId); res(); }
                else creditWaiters.push(check); // re-queue if still no credits
            };
            timeoutId = setTimeout(() => {
                const idx = creditWaiters.indexOf(check);
                if (idx !== -1) creditWaiters.splice(idx, 1);
                creditTimeouts++;
                if (creditTimeouts >= MAX_CREDIT_TIMEOUTS) {
                    rej(new Error('Credit timeout — device stopped responding'));
                } else {
                    // Grant a free credit to unstick the pipeline — the device
                    // may have sent a notification we missed (BLE is lossy).
                    console.warn(`[OTA] Credit timeout #${creditTimeouts}/${MAX_CREDIT_TIMEOUTS}, retrying...`);
                    credits += CREDIT_BATCH;
                    creditTimeouts = 0; // reset after granting
                    res();
                }
            }, 15_000);
            creditWaiters.push(check);
        });
    };

    // Must set resolveAck BEFORE the write that triggers the notification
    const waitAck = (timeoutMs: number): Promise<number> =>
        new Promise<number>((res, rej) => {
            if (aborted) return rej(new Error('disconnected'));
            resolveAck = res;
            rejectPending = rej;
            setTimeout(() => {
                if (resolveAck) { resolveAck = null; rejectPending = null; rej(new Error('ACK timeout')); }
            }, timeoutMs);
        });

    const cleanup = async () => {
        device?.removeEventListener('gattserverdisconnected', onDisconnect);
        otaControlChar?.removeEventListener('characteristicvaluechanged', handler);
        try { await otaControlChar!.stopNotifications(); } catch (_) { }
    };

    try {
        // 1. Subscribe to control notifications FIRST (before any writes)
        await otaControlChar.startNotifications();
        otaControlChar.addEventListener('characteristicvaluechanged', handler);

        // 2. Notify device of our chunk size (device uses it for logging only)
        onProgress(0, 'Starting...');
        await otaDataChar.writeValueWithResponse(
            new Uint8Array([packetSize & 0xFF, (packetSize >> 8) & 0xFF])
        );
        // Optional metadata for ESP-IDF parity UI/progress:
        // 'L','R', packet_size_le16, total_size_le32
        const total = firmware.byteLength;
        await otaDataChar.writeValueWithResponse(
            new Uint8Array([
                0x4c,
                0x52,
                packetSize & 0xFF,
                (packetSize >> 8) & 0xFF,
                total & 0xFF,
                (total >> 8) & 0xFF,
                (total >> 16) & 0xFF,
                (total >> 24) & 0xFF,
            ])
        );

        // 3. REQUEST — setup ACK waiter BEFORE writing to avoid race
        onProgress(1, 'Requesting OTA...');
        const reqAckPromise = waitAck(10_000);
        await otaControlChar.writeValueWithResponse(OTA_CTRL_REQUEST);
        const reqAck = await reqAckPromise;

        if (reqAck !== OTA_CTRL_REQUEST_ACK) {
            onProgress(0, `OTA request rejected (code ${reqAck}).`);
            await cleanup();
            bleState.otaRunning = false;
            return false;
        }
        onProgress(2, 'Acknowledged. Sending firmware…');

        // 4. Stream firmware — credit-based writeValueWithoutResponse bursts
        //    • Start with CREDIT_BATCH initial credits (first burst goes immediately)
        //    • After each batch the device notifies OTA_CTRL_CREDIT (0x07) → +8 credits
        //    • consumeCredit() waits only when credits run out (no per-packet round trip)
        //    This lets BLE send multiple PDUs per connection interval (10-20× faster
        //    than writeValueWithResponse while still preventing NimBLE buffer overrun).
        const data = new Uint8Array(firmware);
        const totalPackets = Math.ceil(total / packetSize);
        let offset = 0;
        let packet = 0;

        while (offset < total) {
            if (aborted) throw new Error('BLE disconnected during OTA');

            const slice = data.slice(offset, offset + packetSize);
            await otaDataChar!.writeValueWithResponse(slice);
            offset += slice.byteLength;
            packet++;

            const pct = 2 + Math.floor((offset / total) * 93);
            if (packet % 8 === 0 || offset >= total) {
                const kbDone = (offset / 1024).toFixed(1);
                const kbTotal = (total / 1024).toFixed(1);
                onProgress(pct, `${kbDone} / ${kbTotal} KB  (${packet}/${totalPackets} pkts)`);
            }
        }

        // Give the device 300ms to flush remaining writeValueWithoutResponse packets
        // from the NimBLE host buffer to flash before we send the DONE command.
        await new Promise(r => setTimeout(r, 300));

        // 5. DONE — wait for firmware validation on device side (can take a few seconds)
        onProgress(96, 'Validating firmware…');
        const doneAckPromise = waitAck(30_000);
        // The device may reboot before the ATT Write Response arrives,
        // causing writeValueWithResponse to throw. That's OK — we rely on
        // the DONE_ACK notification (received via doneAckPromise) instead.
        try {
            await otaControlChar.writeValueWithResponse(OTA_CTRL_DONE);
        } catch (_) {
            // GATT error expected if device rebooted — fall through to check ACK
        }
        const doneAck = await doneAckPromise;

        await cleanup();

        if (doneAck === OTA_CTRL_DONE_ACK) {
            onProgress(100, 'OTA complete — device rebooting…');
            bleState.otaRunning = false;
            return true;
        } else {
            onProgress(96, `Validation failed on device (code ${doneAck}).`);
            bleState.otaRunning = false;
            return false;
        }

    } catch (err: any) {
        await cleanup();
        onProgress(0, `OTA error: ${err?.message ?? err}`);
        bleState.otaRunning = false;
        return false;
    }
}
