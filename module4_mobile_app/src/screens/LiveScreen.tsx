/**
 * @file LiveScreen.tsx
 * @brief The measurement screen: both knee angles, the 2D figure, live
 *        charts, range of motion, target repetitions and the Zero / Start / Record dock.
 *
 * Read-outs show the transmitted angle as it is (a negative value means
 * hyperextension, or a direction setting that needs flipping on the Connect
 * tab); the figure and the repetition counter clamp it to 0-150°.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { useEffect, useState } from 'react';
import { Pressable, ScrollView, StyleSheet, useWindowDimensions, View } from 'react-native';

import { LiveCharts } from '../components/charts/LiveCharts';
import { Figure2D } from '../components/figure/Figure2D';
import { ViewSwitch } from '../components/figure/ViewSwitch';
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
import { PersonRow } from '../components/PeopleDialog';
import { Button, Field, Notice, Panel } from '../components/ui/primitives';
import { Text } from '../components/ui/Text';
import { StreamCommand, useTelemetry } from '../state/TelemetryContext';
import { AngleRange, rangeOfMotion } from '../telemetry/LiveMetrics';
import { palette, radius, space, TOUCH, type } from '../theme';
import { inform } from '../utils/confirm';
import { formatAngle, formatTime } from '../utils/format';

/** Without "-0". */
const wholeDegrees = (v: number) => (Math.round(v) + 0).toFixed(0);

/** Smallest to largest angle, as below the numbers of the desktop program. */
const formatRange = (r: AngleRange, unit: 'deg' | 'rad') => (unit === 'deg'
  ? `${wholeDegrees(r.min)} to ${wholeDegrees(r.max)}°` : `${formatAngle(r.min, unit)} to ${formatAngle(r.max, unit)}`);

const KneeReadout: React.FC<{
  side: 'left' | 'right';
  angle: number;
  range: AngleRange | null;
  unit: 'deg' | 'rad';
}> = ({ side, angle, range, unit }) => {
  const color = side === 'left' ? palette.left : palette.right;
  const known = Number.isFinite(angle);
  const text = formatAngle(angle, unit, '–');
  return (
    <View style={styles.readout} accessibilityLabel={`${side === 'left' ? 'Left' : 'Right'} knee ${text}`}
      testID={`readout-${side}`}>
      <Text style={[styles.readoutTitle, { color }]}>{side === 'left' ? 'Left knee' : 'Right knee'}</Text>
      <Text style={[type.readout, { color }, !known && styles.unknown, angle < 0 && styles.negative]} adjustsFontSizeToFit numberOfLines={1}>
        {text}
      </Text>
      <Text style={type.small} testID={`range-${side}`}>{range === null ? ' ' : formatRange(range, unit)}</Text>
    </View>
  );
};

const DockButton: React.FC<{
  label: string; sub: string; color: string; disabled: boolean; onPress: () => void; testID: string; low: boolean;
}> = ({ label, sub, color, disabled, onPress, testID, low }) => (
  <Pressable onPress={onPress} disabled={disabled} accessibilityRole="button" accessibilityLabel={label} testID={testID}
    accessibilityState={{ disabled }} style={[styles.dockButton, low && styles.dockLow, { backgroundColor: color }, disabled && styles.dockOff]}>
    <Text style={styles.dockText} numberOfLines={1}>{label}</Text>
    {!low && <Text style={styles.dockSub} numberOfLines={1}>{sub}</Text>}
  </Pressable>
);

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
    settings, updateSettings, stopSummary, saveError, client, setManualKnee, manualKnee,
    toggleZero, isZeroing, zeroSetAt, deviceNotice, startRecording,
  } = useTelemetry();
  const unit = settings.angleUnit;
  const { width, height } = useWindowDimensions();
  /** A phone held sideways shows the numbers beside the figure. */
  const wide = width > height;
  const connected = connectionState === 'CONNECTED';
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
      inform(title, error instanceof Error ? error.message : String(error));
    } finally {
      setBusy(false);
    }
  };

  const send = (command: StreamCommand) => run(`Command ${command} failed`, () => sendCommand(command));

  const save = () => run('Could not save the session', async () => {
    const saved = await endSession();
    inform(
      saved === null ? 'Nothing to save' : 'Session saved',
      saved === null ? 'No data was recorded in this session.' : `${saved.fileName}\n${saved.sampleCount} samples. Open History to see it.`,
    );
  });

  const draggable = connected && client.supportsManualKnee;

  return (
    <View style={styles.screen}>
      <ScrollView contentContainerStyle={styles.content}>
        {connectionState === 'DISCONNECTED' && (
          <Notice tone="bad" text="Not connected." action={{ label: 'Connect', onPress: onOpenDevice }} testID="live-notice" />
        )}
        {connectionState === 'RECONNECTING' && <Notice tone="warn" text="Connection lost. Reconnecting." />}
        {deviceNotice !== null && (
          <Notice tone={deviceNotice.tone} text={deviceNotice.text} testID="device-notice"
            action={isZeroing ? { label: 'Cancel', onPress: () => run('Zero failed', toggleZero) } : undefined} />
        )}
        {connected && !isStreaming && (
          <Notice tone="info" text="Stream paused. Press Start to see the angles, or Record to save them." testID="live-notice" />
        )}
        {saveError !== null && <Notice tone="bad" text={`The last session could not be saved: ${saveError}`} />}

        <View style={wide && styles.sideBySide}>
        <View style={wide && styles.half}>
          <View style={styles.readouts}>
            <KneeReadout side="left" angle={metrics.leftAngle} range={metrics.leftRange} unit={unit} />
            <KneeReadout side="right" angle={metrics.rightAngle} range={metrics.rightRange} unit={unit} />
          </View>
          <View style={styles.zero} testID="zero-state">
            <Text style={type.label}>Zero</Text>
            <Text style={[type.label, styles.zeroValue, connected && zeroSetAt === null && styles.zeroMissing]}>
              {!connected ? '–' : zeroSetAt === null ? 'not set since connecting' : `set ${formatTime(zeroSetAt)}`}
            </Text>
          </View>
        </View>

        <Panel flush style={wide && styles.half} title="Figure" aside={(
          <View style={styles.figureHead}>
            {manualKnee !== null && <Button label="Release" kind="quiet" onPress={() => setManualKnee(null)} />}
            <ViewSwitch />
          </View>
        )}>
          {active && (
            <Figure2D height={wide ? Math.max(200, height - 200) : 270} onDragKnee={draggable ? setManualKnee : undefined} testID="live-figure" />
          )}
        </Panel>
        </View>

        <LiveCharts active={active} />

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
          <PersonRow />
          <View style={styles.fields}>
            <Field label="Task" value={settings.task} placeholder="SQUAT" autoCapitalize="characters"
              onChangeText={(t) => updateSettings({ task: t.slice(0, 24) })} editable={!isRecording} />
          </View>
          <Text style={[type.small, styles.summary]}>
            {isRecording
              ? `Recording, ${recordedSamples} samples. The file name uses the code of the person and the task.`
              : 'Record writes all measured values to a file; Save adds it to History.'}
          </Text>
        </Panel>
      </ScrollView>

      <View style={[styles.dock, wide && styles.dockWide]}>
        <DockButton label={isZeroing ? 'Cancel zero' : 'Zero (Z)'} sub={isZeroing ? 'Stand still' : 'Knees straight'}
          color={palette.zero} disabled={!connected || busy || isRecording} onPress={() => run('Zero failed', toggleZero)}
          testID="zero" low={wide} />
        <DockButton label={isStreaming ? 'Pause (P)' : 'Start (S)'} sub={isStreaming ? 'Stop the stream' : 'Show the angles'}
          color={isStreaming ? palette.pause : palette.start} disabled={!connected || busy || isZeroing || isRecording}
          onPress={() => send(isStreaming ? 'P' : 'S')} testID="start-pause" low={wide} />
        <DockButton label={isRecording ? 'Stop, save' : 'Record (R)'} sub={isRecording ? 'To History' : 'To a file'}
          color={isRecording ? palette.bannerBad : palette.neutral}
          disabled={busy || isZeroing || (!connected && !isRecording)}
          onPress={() => (isRecording ? save() : run('Could not record', startRecording))} testID="record" low={wide} />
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
    marginBottom: space.s,
  },
  unknown: {
    color: palette.faint,
    fontWeight: 'normal',
  },
  sideBySide: {
    flexDirection: 'row',
    alignItems: 'flex-start',
    gap: space.m,
  },
  half: {
    flex: 1,
  },
  figureHead: {
    flexDirection: 'row',
    alignItems: 'center',
    gap: space.s,
  },
  zero: {
    flexDirection: 'row',
    justifyContent: 'space-between',
    paddingHorizontal: space.m,
    marginBottom: space.l,
  },
  zeroValue: {
    fontVariant: ['tabular-nums'],
  },
  zeroMissing: {
    color: palette.warn,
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
    alignItems: 'center',
    justifyContent: 'center',
    paddingHorizontal: 4,
  },
  dockWide: {
    paddingVertical: space.xs,
  },
  dockLow: {
    minHeight: TOUCH,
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
