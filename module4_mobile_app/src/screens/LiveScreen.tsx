/**
 * @file LiveScreen.tsx
 * @brief The measurement screen: both knee angles, the 2D figure, live
 *        charts, range of motion, target repetitions and the Z / S / P dock.
 *
 * Read-outs show the transmitted angle as it is (a negative value means
 * hyperextension, or a direction setting that needs flipping on the Connect
 * tab); the figure and the repetition counter clamp it to 0-150°.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { useEffect, useState } from 'react';
import { Alert, Pressable, ScrollView, StyleSheet, Text, View } from 'react-native';

import { TraceChart, Trace } from '../components/charts/TraceChart';
import { HoldButton } from '../components/HoldButton';
import { StickFigure2D } from '../components/sim/StickFigure2D';
import {
  buzz,
  changeTarget,
  clearRepsForNewConnection,
  getReps,
  getTargets,
  observeAngles,
  resetReps,
  TARGET_MAX,
  TARGET_MIN,
  TARGET_STEP,
} from '../components/targetReps';
import { Button, Field, Notice, Panel, Segmented } from '../components/ui/primitives';
import { Command } from '../config/protocol';
import { HOLD_TO_ZERO_MS } from '../config/ui';
import { useTelemetry } from '../state/TelemetryContext';
import { AngleRange, rangeOfMotion } from '../telemetry/LiveMetrics';
import { palette, radius, space, TOUCH, type } from '../theme';
import { formatAngle } from '../utils/format';

type ChartKind = 'angles' | 'difference' | 'counts' | 'velocity';

const CHARTS: Record<ChartKind, { traces: Trace[]; unit: string; zero?: boolean; minSpan: number }> = {
  angles: {
    traces: [
      { series: 'leftAngle', label: 'Left encoder', color: palette.left },
      { series: 'rightAngle', label: 'Right encoder', color: palette.right },
      { series: 'cameraAngle', label: 'Camera', color: palette.camera, dashed: true },
    ],
    unit: 'degrees',
    minSpan: 30,
  },
  difference: {
    traces: [{ series: 'difference', label: 'Camera − encoder', color: palette.camera }],
    unit: 'degrees',
    zero: true,
    minSpan: 8,
  },
  counts: {
    traces: [
      { series: 'leftCount', label: 'Left', color: palette.left },
      { series: 'rightCount', label: 'Right', color: palette.right },
    ],
    unit: 'counts',
    minSpan: 200,
  },
  velocity: {
    traces: [
      { series: 'leftVelocity', label: 'Left', color: palette.left },
      { series: 'rightVelocity', label: 'Right', color: palette.right },
    ],
    unit: 'dN per sample',
    zero: true,
    minSpan: 20,
  },
};

const fmtNumber = (v: number, digits = 0) => (Number.isFinite(v) ? v.toFixed(digits) : '—');

const KneeReadout: React.FC<{
  side: 'left' | 'right';
  angle: number;
  count: number;
  velocity: number;
  unit: 'deg' | 'rad';
}> = ({ side, angle, count, velocity, unit }) => {
  const color = side === 'left' ? palette.left : palette.right;
  const text = formatAngle(angle, unit, '—');
  return (
    <View style={styles.readout} accessibilityLabel={`${side === 'left' ? 'Left' : 'Right'} knee ${text}`}
      testID={`readout-${side}`}>
      <Text style={[styles.readoutTitle, { color }]}>{side === 'left' ? 'Left knee' : 'Right knee'}</Text>
      <Text style={[type.readout, { color }, angle < 0 && styles.negative]} adjustsFontSizeToFit numberOfLines={1}>
        {text}
      </Text>
      <Text style={type.small}>{`${fmtNumber(count)} counts · ${fmtNumber(velocity)}°/s`}</Text>
    </View>
  );
};

const RangeTable: React.FC<{ left: AngleRange | null; right: AngleRange | null; unit: 'deg' | 'rad' }> = ({ left, right, unit }) => {
  const rows: [string, (r: AngleRange | null) => number][] = [
    ['Min', (r) => (r === null ? Number.NaN : r.min)],
    ['Max', (r) => (r === null ? Number.NaN : r.max)],
    ['ROM', (r) => rangeOfMotion(r)],
  ];
  return (
    <View>
      <View style={styles.tableRow}>
        <Text style={[type.small, styles.cellTitle]} />
        <Text style={[type.small, styles.cell, { color: palette.left }]}>Left</Text>
        <Text style={[type.small, styles.cell, { color: palette.right }]}>Right</Text>
      </View>
      {rows.map(([title, get]) => (
        <View key={title} style={styles.tableRow}>
          <Text style={[type.label, styles.cellTitle]}>{title}</Text>
          <Text style={[type.value, styles.cell]}>{formatAngle(get(left), unit, '—')}</Text>
          <Text style={[type.value, styles.cell]}>{formatAngle(get(right), unit, '—')}</Text>
        </View>
      ))}
    </View>
  );
};

export const LiveScreen: React.FC<{ active: boolean; onOpenDevice: () => void }> = ({ active, onOpenDevice }) => {
  const {
    metrics, connectionState, isStreaming, isRecording, recordedSamples, sendCommand, endSession, resetRange,
    settings, updateSettings, series, stopSummary, saveError, client, setManualKnee, manualKnee,
  } = useTelemetry();
  const unit = settings.angleUnit;
  const connected = connectionState === 'CONNECTED';
  const [chart, setChart] = useState<ChartKind>('angles');
  const [busy, setBusy] = useState(false);
  const [targets, setTargets] = useState(getTargets);
  const [reps, setReps] = useState(getReps);
  const [reached, setReached] = useState<string | null>(null);

  useEffect(() => {
    const live = connectionState !== 'DISCONNECTED' && connectionState !== 'CONNECTING';
    if (!live) {
      // The rep counter (components/targetReps) is module state fed by each metrics refresh.
      // eslint-disable-next-line react-hooks/set-state-in-effect
      setReps(clearRepsForNewConnection());
      setReached(null);
      return;
    }
    const result = observeAngles(metrics.leftAngle, metrics.rightAngle, isStreaming, metrics.receivedPackets);
    setReps(result.reps);
    if (result.reached.length > 0) {
      setReached(result.reached.map((h) => `${h.side === 'left' ? 'Left' : 'Right'} reached ${h.target}°`).join(', '));
      buzz();
    }
  }, [connectionState, isStreaming, metrics.leftAngle, metrics.rightAngle, metrics.receivedPackets]);

  useEffect(() => {
    if (reached === null) {
      return undefined;
    }
    const timer = setTimeout(() => setReached(null), 2000);
    return () => clearTimeout(timer);
  }, [reached]);

  const run = async (title: string, action: () => Promise<void>) => {
    setBusy(true);
    try {
      await action();
    } catch (error) {
      Alert.alert(title, error instanceof Error ? error.message : String(error));
    } finally {
      setBusy(false);
    }
  };

  const send = (command: Command) => run(`Command ${command} failed`, () => sendCommand(command));

  const save = () => run('Could not save the session', async () => {
    const saved = await endSession();
    Alert.alert(
      saved === null ? 'Nothing to save' : 'Session saved',
      saved === null ? 'No data was recorded in this session.' : `${saved.fileName}\n${saved.sampleCount} samples. Open History to see it.`,
    );
  });

  const draggable = connected && client.supportsManualKnee;
  const c = CHARTS[chart];

  return (
    <View style={styles.screen}>
      <ScrollView contentContainerStyle={styles.content}>
        {connectionState === 'DISCONNECTED' && (
          <Notice tone="bad" text="Not connected." action={{ label: 'Connect', onPress: onOpenDevice }} testID="live-notice" />
        )}
        {connectionState === 'RECONNECTING' && <Notice tone="warn" text="Connection lost. Reconnecting." />}
        {connected && !isStreaming && (
          <Notice tone="info" text="Stream paused. Press Start to measure." testID="live-notice" />
        )}
        {saveError !== null && <Notice tone="bad" text={`The last session could not be saved: ${saveError}`} />}

        <View style={styles.readouts}>
          <KneeReadout side="left" angle={metrics.leftAngle} count={metrics.leftCount} velocity={metrics.leftVelocity} unit={unit} />
          <KneeReadout side="right" angle={metrics.rightAngle} count={metrics.rightCount} velocity={metrics.rightVelocity} unit={unit} />
        </View>

        <Panel flush title="Figure" aside={manualKnee !== null
          ? <Button label="Release" kind="quiet" onPress={() => setManualKnee(null)} />
          : undefined}>
          {active && (
            <StickFigure2D height={270} onDragKnee={draggable ? setManualKnee : undefined} testID="live-figure" />
          )}
        </Panel>

        <Panel title="Charts">
          <Segmented<ChartKind>
            value={chart}
            onChange={setChart}
            options={[
              { value: 'angles', label: 'Angles' },
              { value: 'difference', label: 'Camera Δ' },
              { value: 'counts', label: 'Counts' },
              { value: 'velocity', label: 'dN' },
            ]}
          />
          <View style={styles.chart}>
            {active && (
              <TraceChart key={chart} store={series} traces={c.traces} unit={c.unit} zeroLine={c.zero} minSpan={c.minSpan}
                testID="live-chart" />
            )}
          </View>
        </Panel>

        <Panel title="Range of motion" aside={<Button label="Reset" kind="quiet" onPress={resetRange} />}>
          <RangeTable left={metrics.leftRange} right={metrics.rightRange} unit={unit} />
          {stopSummary !== null && !isStreaming && (
            <Text style={[type.small, styles.summary]} testID="stop-summary">
              {`Last set: left max ${formatAngle(stopSummary.leftMax, unit, '—')} (${stopSummary.leftCount} reps to ${stopSummary.leftTarget}°), `
                + `right max ${formatAngle(stopSummary.rightMax, unit, '—')} (${stopSummary.rightCount} reps to ${stopSummary.rightTarget}°)`}
            </Text>
          )}
        </Panel>

        <Panel title="Target angle" aside={<Button label="Reset count" kind="quiet" onPress={() => setReps(resetReps())} />}>
          {(['left', 'right'] as const).map((side) => (
            <View key={side} style={styles.targetRow}>
              <Text style={[type.label, styles.targetSide, { color: side === 'left' ? palette.left : palette.right }]}>
                {side === 'left' ? 'Left' : 'Right'}
              </Text>
              <Pressable
                style={[styles.step, targets[side] <= TARGET_MIN && styles.stepOff]}
                disabled={targets[side] <= TARGET_MIN}
                onPress={() => {
                  const next = changeTarget(side, targets[side] - TARGET_STEP);
                  setTargets(next.targets);
                  setReps(next.reps);
                }}
                accessibilityRole="button"
                accessibilityLabel={`Lower ${side} target`}
              >
                <Text style={type.title}>−</Text>
              </Pressable>
              <Text style={[type.value, styles.targetValue]}>{`${targets[side]}°`}</Text>
              <Pressable
                style={[styles.step, targets[side] >= TARGET_MAX && styles.stepOff]}
                disabled={targets[side] >= TARGET_MAX}
                onPress={() => {
                  const next = changeTarget(side, targets[side] + TARGET_STEP);
                  setTargets(next.targets);
                  setReps(next.reps);
                }}
                accessibilityRole="button"
                accessibilityLabel={`Raise ${side} target`}
              >
                <Text style={type.title}>+</Text>
              </Pressable>
              <Text style={[type.readoutSmall, styles.reps]} testID={`reps-${side}`}>
                {side === 'left' ? reps.leftCount : reps.rightCount}
              </Text>
            </View>
          ))}
          <Text style={type.small}>{reached ?? 'A repetition counts when the knee bends past the target and comes back.'}</Text>
        </Panel>

        <Panel title="Recording">
          <View style={styles.fields}>
            <Field label="Subject" value={settings.subject} placeholder="SUBJ-01" autoCapitalize="characters"
              onChangeText={(t) => updateSettings({ subject: t.slice(0, 24) })} editable={!isRecording} />
            <Field label="Task" value={settings.task} placeholder="SQUAT" autoCapitalize="characters"
              onChangeText={(t) => updateSettings({ task: t.slice(0, 24) })} editable={!isRecording} />
          </View>
          <Text style={[type.small, styles.summary]}>
            {isRecording
              ? `Recording, ${recordedSamples} samples. The file name uses the subject and task.`
              : 'Start begins a recording; End and save adds it to History.'}
          </Text>
        </Panel>
      </ScrollView>

      <View style={styles.dock}>
        <HoldButton
          holdMs={HOLD_TO_ZERO_MS}
          onHoldComplete={() => send('Z')}
          disabled={!connected || busy}
          style={[styles.dockButton, (!connected || busy) && styles.dockOff]}
          accessibilityLabel="Zero calibration"
        >
          <Text style={styles.dockText}>Zero (Z)</Text>
          <Text style={styles.dockSub}>Hold 1 s</Text>
        </HoldButton>
        <Pressable
          onPress={() => send(isStreaming ? 'P' : 'S')}
          disabled={!connected || busy}
          style={[styles.dockButton, { backgroundColor: isStreaming ? palette.pause : palette.start }, (!connected || busy) && styles.dockOff]}
          accessibilityRole="button"
          accessibilityLabel={isStreaming ? 'Pause measurement' : 'Start measurement'}
          testID="start-pause"
        >
          <Text style={styles.dockText}>{isStreaming ? 'Pause (P)' : 'Start (S)'}</Text>
          <Text style={styles.dockSub}>{isStreaming ? 'Stop the stream' : isRecording ? 'Continue' : 'New recording'}</Text>
        </Pressable>
        <Pressable
          onPress={save}
          disabled={!isRecording || busy}
          style={[styles.dockButton, styles.dockSave, (!isRecording || busy) && styles.dockOff]}
          accessibilityRole="button"
          accessibilityLabel="Save session"
          testID="save-session"
        >
          <Text style={styles.dockText}>End and save</Text>
          <Text style={styles.dockSub}>To History</Text>
        </Pressable>
      </View>
    </View>
  );
};

const styles = StyleSheet.create({
  screen: {
    flex: 1,
  },
  content: {
    padding: space.l,
    paddingBottom: space.xl,
  },
  readouts: {
    flexDirection: 'row',
    gap: space.m,
    marginBottom: space.l,
  },
  readout: {
    flex: 1,
    backgroundColor: palette.surface,
    borderRadius: radius.panel,
    borderWidth: 1,
    borderColor: palette.line,
    paddingVertical: space.m,
    paddingHorizontal: space.m,
    alignItems: 'center',
    gap: 2,
  },
  readoutTitle: {
    fontSize: 13,
    fontWeight: 'bold',
  },
  negative: {
    textDecorationLine: 'underline',
  },
  chart: {
    marginTop: space.m,
  },
  tableRow: {
    flexDirection: 'row',
    alignItems: 'center',
    minHeight: 28,
  },
  cellTitle: {
    width: 56,
  },
  cell: {
    flex: 1,
    textAlign: 'right',
  },
  summary: {
    marginTop: space.s,
  },
  targetRow: {
    flexDirection: 'row',
    alignItems: 'center',
    gap: space.m,
    marginBottom: space.s,
  },
  targetSide: {
    width: 44,
  },
  step: {
    width: TOUCH,
    height: TOUCH,
    borderRadius: radius.control,
    borderWidth: 1,
    borderColor: palette.accent,
    alignItems: 'center',
    justifyContent: 'center',
  },
  stepOff: {
    opacity: 0.35,
  },
  targetValue: {
    width: 52,
    textAlign: 'center',
  },
  reps: {
    marginLeft: 'auto',
  },
  fields: {
    flexDirection: 'row',
    gap: space.m,
  },
  dock: {
    flexDirection: 'row',
    gap: space.s,
    padding: space.s,
    paddingHorizontal: space.l,
    backgroundColor: palette.base,
    borderTopWidth: StyleSheet.hairlineWidth,
    borderTopColor: palette.line,
  },
  dockButton: {
    flex: 1,
    minHeight: 56,
    borderRadius: radius.control,
    backgroundColor: palette.zero,
    alignItems: 'center',
    justifyContent: 'center',
    paddingHorizontal: 4,
  },
  dockSave: {
    backgroundColor: palette.neutral,
  },
  dockOff: {
    opacity: 0.4,
  },
  dockText: {
    color: '#FFFFFF',
    fontSize: 15,
    fontWeight: 'bold',
  },
  dockSub: {
    color: '#EEEEEE',
    fontSize: 11,
    marginTop: 2,
  },
});
