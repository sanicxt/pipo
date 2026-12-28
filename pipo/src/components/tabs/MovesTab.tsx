import { useEffect, useRef, useState } from "@lynx-js/react";
import { ChevronDown, ChevronRight, FlipVertical2, Hand } from "lucide-static";

import {
  abortCalibration,
  bleState,
  GESTURES,
  gestureBadge,
  gestureLabel,
  gestureSupported,
  logActivity,
  pipoStore,
  pollCalibrationStatus,
  resetCalibrationState,
  sendCommand,
  setGestureConfidence,
  setGestureCooldown,
  setGestureInverted,
  setGestureMatching,
  setGesturePatThreshold,
  setGesturePickupTiltDeg,
  setGestureReactionTime,
  setGestureShakeThreshold,
  setGestureSwipeThreshold,
  setGestureTouchThreshold,
  setSettingsTd,
  startCalibration,
} from "../../lib/device";
import { cap } from "../../lib/format";
import { useStore } from "../../lib/store";
import { showToast } from "../../lib/toast";
import { useTheme } from "../../theme";
import { ActivityList } from "../ActivityList";
import { PipoBot } from "../PipoBot";
import {
  Card,
  Divider,
  OfflineNotice,
  PillButton,
  Section,
  Segmented,
  SettingsGroup,
  SettingsRow,
  Sheet,
  SliderRow,
  Toggle,
  type SegOption,
} from "../ui/kit";
import { Icon } from "../ui/Icon";

const REACTIONS = [
  "happy",
  "sad",
  "angry",
  "love",
  "surprised",
  "confused",
  "sleepy",
  "curious",
  "nervous",
  "knocked",
  "glee",
  "worried",
  "focused",
  "annoyed",
  "skeptic",
  "frustrated",
  "unimpressed",
  "suspicious",
  "squint",
  "furious",
  "scared",
  "awe",
  "joy",
  "serene",
  "squeeze",
  "blank",
  "sparkle",
  "blink",
  "wink",
  "uwu",
  "xd",
  "neutral",
];

// Retired gestures keep their place (it is the firmware index) but are hidden.
const SLOTS = GESTURES.filter((g) => !g.retired);
const GESTURE_INDEX: Record<string, number> = Object.fromEntries(
  GESTURES.map((g, i) => [g.name, i]),
);

const secs = (ms: number) => `${+(ms / 1000).toFixed(1)} s`;

// Presets cover the common cases; a value set elsewhere shows as an extra
// option instead of leaving nothing selected.
function withCurrent(
  presets: SegOption<number>[],
  current: number,
  label: (v: number) => string,
) {
  if (presets.some((p) => p.value === current)) return presets;
  return [...presets, { value: current, label: label(current) }].sort(
    (a, b) => a.value - b.value,
  );
}

function calPhaseLabel(phase: string): string {
  switch (phase) {
    case "wait":
      return "Waiting for movement…";
    case "capturing":
      return "Capturing…";
    case "complete":
      return "Calibration complete";
    case "timeout":
      return "No movement detected";
    default:
      return "Ready";
  }
}

function Labelled({
  title,
  hint,
  children,
}: {
  title: string;
  hint: string;
  children?: unknown;
}) {
  return (
    <view className="col">
      <text className="t-body bold ink">{title}</text>
      <text className="t-small muted" style={{ marginBottom: "12px" }}>
        {hint}
      </text>
      {children as never}
    </view>
  );
}

export function MovesTab() {
  const s = useStore(pipoStore);
  const { pal } = useTheme();
  const [active, setActive] = useState<string | null>(null);
  const [sheetOpen, setSheetOpen] = useState(false);
  const [advanced, setAdvanced] = useState(false);
  const [bumped, setBumped] = useState<{ name: string; n: number } | null>(
    null,
  );

  // Bounce the card for a gesture Pipo just reported (not on mount).
  useEffect(() => {
    if (!s.lastGestureTs || Date.now() - s.lastGestureTs > 1000) return;
    const name = s.lastGesture.trim().toLowerCase();
    setBumped({ name, n: s.lastGestureTs });
    const t = setTimeout(() => setBumped(null), 750);
    return () => clearTimeout(t);
  }, [s.lastGestureTs]);

  // Poll the device while a calibration runs.
  const calibrating = s.calPhase === "wait" || s.calPhase === "capturing";
  const loggedCal = useRef("");
  useEffect(() => {
    if (s.calPhase === "complete" && loggedCal.current !== s.calGesture) {
      loggedCal.current = s.calGesture;
      logActivity(`Calibrated ${cap(s.calGesture)}`, "moves");
    }
    if (s.calPhase !== "complete") loggedCal.current = "";
    if (!s.connected || !calibrating) return;
    const id = setInterval(() => {
      if (
        bleState.connected &&
        (bleState.calPhase === "wait" || bleState.calPhase === "capturing")
      ) {
        void pollCalibrationStatus();
      }
    }, 150);
    return () => clearInterval(id);
  }, [s.calPhase, s.connected]);

  const mappings = SLOTS.map((slot) => ({
    ...slot,
    action: s.gestureMappings.find((m) => m.name === slot.name)?.action ?? "",
  }));
  const slot = mappings.find((m) => m.name === active) ?? null;

  const calPercent =
    s.calPhase === "wait"
      ? 12
      : s.calPhase === "capturing"
        ? 12 + Math.min(88, (s.calCaptureMs / 3000) * 88)
        : s.calPhase === "complete"
          ? 100
          : 0;

  const toggleMatching = async (next: boolean) => {
    setGestureMatching(next);
    if (bleState.connected) {
      await sendCommand(`gm=${next ? 1 : 0}`);
      showToast(next ? "Gestures on" : "Gestures off", "info");
    }
  };
  const toggleInverted = async (next: boolean) => {
    setGestureInverted(next);
    if (bleState.connected) {
      await sendCommand(`ginv=${next ? 1 : 0}`);
      showToast(next ? "Tilt reversed" : "Tilt normal", "info");
    }
  };
  const assign = async (name: string, action: string) => {
    if (!bleState.connected) return;
    const label = gestureLabel(name);
    bleState.gestureMappings = bleState.gestureMappings.some(
      (m) => m.name === name,
    )
      ? bleState.gestureMappings.map((m) =>
          m.name === name ? { ...m, action } : m,
        )
      : [...bleState.gestureMappings, { name, action }];
    await sendCommand(`ga=${GESTURE_INDEX[name] ?? 0}:${action}`);
    await new Promise((r) => setTimeout(r, 80));
    await sendCommand("s:");
    showToast(`${label} → ${action ? cap(action) : "None"}`);
  };

  const sensitivity = withCurrent(
    [
      { value: 85, label: "Calm" },
      { value: 70, label: "Balanced" },
      { value: 50, label: "Eager" },
    ],
    s.gestureConfidence,
    (v) => `${v}%`,
  );
  const showFor = withCurrent(
    [1000, 1500, 3000, 5000].map((v) => ({ value: v, label: secs(v) })),
    s.gestureReactionTime,
    secs,
  );
  const rest = withCurrent(
    [500, 1000, 2000, 4000].map((v) => ({ value: v, label: secs(v) })),
    s.gestureCooldown,
    secs,
  );
  const hold = withCurrent(
    [1000, 2000, 3000, 5000].map((v) => ({ value: v, label: secs(v) })),
    s.settings.td,
    secs,
  );

  return (
    <view className="col">
      <Section title="Reactions" first>
        <view className="grid">
          {mappings.map((m, i) => {
            const badge = gestureBadge(m.name);
            const supported = gestureSupported(m.name);
            const isBumped = bumped?.name === m.name;
            return (
              <view key={m.name} className="cell" style={{ width: "50%" }}>
                <view
                  key={isBumped ? `${m.name}-${bumped?.n}` : m.name}
                  className={`reaction-card pressable rise ${isBumped ? "bump" : ""} ${supported ? "" : "disabled"}`}
                  style={{ animationDelay: `${i * 50}ms` }}
                  bindtap={() => {
                    if (!supported) return;
                    setActive(m.name);
                    setSheetOpen(true);
                  }}
                >
                  <view
                    className="row between"
                    style={{ alignItems: "flex-start" }}
                  >
                    <PipoBot
                      variant="screen"
                      expression={m.action || "neutral"}
                      size={72}
                    />
                    <Icon svg={ChevronRight} size={16} color={pal.muted} />
                  </view>
                  <text className="t-section ink" style={{ marginTop: "12px" }}>
                    {m.label}
                  </text>
                  <text className="t-tiny muted one-line" text-maxline="1">
                    {m.description}
                  </text>
                  <view
                    className={`reaction-tag ${m.action && !badge ? "bg-blossom" : "bg-subtle"}`}
                  >
                    <text
                      className={`t-tiny bold one-line ${m.action && !badge ? "on-light" : "muted"}`}
                      text-maxline="1"
                    >
                      {badge ||
                        (m.action ? `→ ${cap(m.action)}` : "Tap to assign")}
                    </text>
                  </view>
                </view>
              </view>
            );
          })}
        </view>
      </Section>

      <Section title="Detection">
        <SettingsGroup>
          <SettingsRow
            icon={Hand}
            tone="blossom"
            title="React to gestures"
            subtitle={s.gestureMatching ? "Taps, shakes, flips and more" : "Off · the motion sensor sleeps to save power"}
            right={
              <Toggle
                on={s.gestureMatching}
                disabled={!s.connected}
                onChange={(v) => void toggleMatching(v)}
              />
            }
          />
          <Divider />
          <SettingsRow
            icon={FlipVertical2}
            tone="blossom"
            title="Reverse tilt"
            subtitle="Only if Pipo looks up when you tilt it down"
            right={
              <Toggle
                on={s.gestureInverted}
                disabled={!s.connected}
                onChange={(v) => void toggleInverted(v)}
              />
            }
          />
        </SettingsGroup>
      </Section>

      <Section title="Sensitivity">
        <Card>
          <Labelled
            title="How easily Pipo reacts"
            hint="Eager reacts to lighter touches but may misfire."
          >
            <Segmented
              options={sensitivity}
              value={s.gestureConfidence}
              disabled={!s.connected}
              onChange={(v) => {
                setGestureConfidence(v);
                void sendCommand(`gcf=${v}`);
              }}
            />
          </Labelled>
          <view
            className="row between pressable fine-tune"
            bindtap={() => setAdvanced(!advanced)}
          >
            <text className="t-body bold ink">Fine-tune</text>
            <view
              style={{
                transform: advanced ? "rotate(180deg)" : "rotate(0deg)",
              }}
              className="spin"
            >
              <Icon svg={ChevronDown} size={16} color={pal.muted} />
            </view>
          </view>
          {advanced ? (
            <view className="col rise" style={{ marginTop: "8px" }}>
              <SliderRow
                label="Match confidence"
                value={s.gestureConfidence}
                min={20}
                max={95}
                step={5}
                accent="blossom"
                format={(v) => `${v}%`}
                disabled={!s.connected}
                onCommit={(v) => {
                  setGestureConfidence(v);
                  void sendCommand(`gcf=${v}`);
                }}
              />
              <SliderRow
                label="Shake threshold"
                value={s.gestureShakeThreshold}
                min={50}
                max={400}
                step={10}
                accent="blossom"
                disabled={!s.connected}
                onCommit={(v) => {
                  setGestureShakeThreshold(v);
                  void sendCommand(`gst=${v}`);
                }}
              />
              <SliderRow
                label="Pat threshold"
                value={s.gesturePatThreshold}
                min={0.1}
                max={1}
                step={0.02}
                accent="blossom"
                format={(v) => v.toFixed(2)}
                disabled={!s.connected}
                onCommit={(v) => {
                  setGesturePatThreshold(v);
                  void sendCommand(`gpt=${v.toFixed(2)}`);
                }}
              />
              <SliderRow
                label="Swipe threshold"
                value={s.gestureSwipeThreshold}
                min={0.1}
                max={1}
                step={0.02}
                accent="blossom"
                format={(v) => v.toFixed(2)}
                disabled={!s.connected}
                onCommit={(v) => {
                  setGestureSwipeThreshold(v);
                  void sendCommand(`gvt=${v.toFixed(2)}`);
                }}
              />
              <SliderRow
                label="Touch delta"
                value={s.gestureTouchThreshold}
                min={0.02}
                max={0.25}
                step={0.01}
                accent="blossom"
                format={(v) => v.toFixed(2)}
                disabled={!s.connected}
                onCommit={(v) => {
                  setGestureTouchThreshold(v);
                  void sendCommand(`gtt=${v.toFixed(2)}`);
                }}
              />
              <SliderRow
                label="Pickup tilt"
                value={s.gesturePickupTiltDeg}
                min={15}
                max={60}
                step={5}
                accent="blossom"
                format={(v) => `${v}°`}
                disabled={!s.connected}
                onCommit={(v) => {
                  setGesturePickupTiltDeg(v);
                  void sendCommand(`gtd=${v}`);
                }}
              />
            </view>
          ) : null}
        </Card>
      </Section>

      <Section title="Timing">
        <Card>
          <Labelled
            title="Show reaction for"
            hint="How long the reaction face stays up"
          >
            <Segmented
              options={showFor}
              value={s.gestureReactionTime}
              disabled={!s.connected}
              onChange={(v) => {
                setGestureReactionTime(v);
                void sendCommand(`grt=${v}`);
              }}
            />
          </Labelled>
          <view style={{ height: "20px" }} />
          <Labelled title="Rest between" hint="Pause before Pipo reacts again">
            <Segmented
              options={rest}
              value={s.gestureCooldown}
              disabled={!s.connected}
              onChange={(v) => {
                setGestureCooldown(v);
                void sendCommand(`gcd=${v}`);
              }}
            />
          </Labelled>
        </Card>
      </Section>

      <Section title="Touch">
        <Card>
          <Labelled
            title="Hold to wake or sleep"
            hint="How long to hold Pipo's head"
          >
            <Segmented
              options={hold}
              value={s.settings.td}
              disabled={!s.connected}
              onChange={(v) => {
                setSettingsTd(v);
                void sendCommand(`set:td=${v}`);
              }}
            />
          </Labelled>
        </Card>
      </Section>

      {__PIPO_DEV__ ? (
        <Section title="Tuning">
          <SettingsGroup>
            <SettingsRow
              title="Live readout"
              subtitle="What each move measured and how every gesture scored"
              disabled={!s.connected}
              right={
                <Toggle
                  on={s.gestureDebugOn}
                  disabled={!s.connected}
                  onChange={(v) => void sendCommand(v ? "gdbg:on" : "gdbg:off")}
                />
              }
            />
          </SettingsGroup>
          {s.gestureDebugOn ? (
            <view style={{ marginTop: "10px" }}>
              <Card>
                {s.gestureDebug.length === 0 ? (
                  <text className="t-small muted">
                    Move Pipo to see a reading.
                  </text>
                ) : (
                  s.gestureDebug.map((line, i) => (
                    <text
                      key={`${i}-${line}`}
                      className="t-tiny mono ink"
                      style={{ marginTop: i ? "8px" : "0px" }}
                    >
                      {line}
                    </text>
                  ))
                )}
              </Card>
            </view>
          ) : null}
        </Section>
      ) : null}

      <ActivityList
        entries={s.activityLog}
        title="Gesture log"
        filter="moves"
        limit={5}
        emptyText="Pat, shake, or swipe Pipo to see gestures here."
      />

      <Sheet
        open={sheetOpen}
        onClose={() => setSheetOpen(false)}
        title={slot?.label ?? "Gesture"}
        description={slot?.description}
      >
        <OfflineNotice show={!s.connected} />
        {slot ? (
          <view className="col">
            <Section title="Reaction" first>
              <view className="grid">
                {["", ...REACTIONS].map((expr) => {
                  const on = slot.action === expr;
                  return (
                    <view
                      key={expr || "none"}
                      className="cell"
                      style={{ width: "25%" }}
                    >
                      <view
                        className={`tile pressable ${on ? "active" : ""} ${s.connected ? "" : "disabled"}`}
                        style={{ padding: "6px" }}
                        bindtap={() => void assign(slot.name, expr)}
                      >
                        {expr ? (
                          <PipoBot
                            variant="screen"
                            expression={expr}
                            width="100%"
                          />
                        ) : (
                          <view className="none-face">
                            <text
                              className="t-tiny bold"
                              style={{ color: "rgba(246,168,198,0.6)" }}
                            >
                              Off
                            </text>
                          </view>
                        )}
                        <text
                          className={`t-tiny bold ${on ? "plum-ink" : "ink"}`}
                          text-maxline="1"
                          style={{ marginTop: "6px" }}
                        >
                          {expr ? cap(expr) : "None"}
                        </text>
                      </view>
                    </view>
                  );
                })}
              </view>
            </Section>

            {slot.calTip ? (
              <Section title={`Calibrate ${slot.label.toLowerCase()}`}>
                <Card>
                  <text className="t-small muted">{slot.calTip}</text>
                  {s.calGesture === slot.name && s.calPhase !== "idle" ? (
                    <view className="col" style={{ marginTop: "14px" }}>
                      <view className="row between">
                        <text className="t-small bold ink">
                          {calPhaseLabel(s.calPhase)}
                        </text>
                        <text className="t-small muted">{`${s.calPeak.toFixed(2)} · ${s.calSamples} samples`}</text>
                      </view>
                      <view className="progress" style={{ marginTop: "8px" }}>
                        <view
                          className={`progress-fill ${
                            s.calPhase === "timeout"
                              ? "bg-err"
                              : s.calPhase === "complete"
                                ? "bg-mint-strong"
                                : "bg-blossom"
                          }`}
                          style={{ width: `${calPercent}%` }}
                        />
                      </view>
                      {s.calPhase === "complete" ? (
                        <text
                          className="t-small bold ink"
                          style={{ marginTop: "8px" }}
                        >
                          {`Threshold updated: ${s.calOldThreshold.toFixed(2)} → ${s.calNewThreshold.toFixed(2)}`}
                        </text>
                      ) : null}
                    </view>
                  ) : null}
                  <view style={{ marginTop: "16px" }}>
                    {calibrating ? (
                      <PillButton
                        label="Cancel"
                        variant="subtle"
                        full
                        onTap={() => void abortCalibration()}
                      />
                    ) : (
                      <PillButton
                        label={`Calibrate ${slot.label.toLowerCase()}`}
                        full
                        disabled={!s.connected || !gestureSupported(slot.name)}
                        onTap={() => {
                          resetCalibrationState();
                          void startCalibration(slot.name);
                        }}
                      />
                    )}
                  </view>
                </Card>
              </Section>
            ) : null}
          </view>
        ) : null}
      </Sheet>
    </view>
  );
}
