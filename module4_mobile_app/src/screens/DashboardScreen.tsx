/**
 * @file DashboardScreen.tsx
 * @brief Live angle dashboard screen
 *
 * Two gauges side by side for the left and right knee, the min/max/ROM
 * values seen during the session and the stream health (Hz, packet loss).
 * Data comes from TelemetryContext.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { useEffect, useState } from 'react';
import { ScrollView, StyleSheet, Text, TouchableOpacity, useWindowDimensions, View } from 'react-native';

import { AngleGauge } from '../components/AngleGauge';
import { LiveChart } from '../components/LiveChart';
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
import { TX_FREQ_HZ } from '../config/protocol';
import { useTelemetry } from '../state/TelemetryContext';
import { AngleUnit } from '../settings/settings';
import { AngleRange, rangeOfMotion } from '../telemetry/LiveMetrics';
import { displayedFlexion } from '../components/legGeometry';
import { formatAngle } from '../utils/format';

/** Horizontal padding of the app content (16) and cards (8), plus the gap between cards. */
const HORIZONTAL_CHROME = 2 * 16 + 4 * 8 + 12;
const MAX_GAUGE_SIZE = 340;

const RangeRow: React.FC<{ title: string; left: number; right: number; unit: AngleUnit }> = ({
  title, left, right, unit,
}) => (
  <View style={styles.tableRow}>
    <Text style={[styles.tableCell, styles.rowTitle]}>{title}</Text>
    <Text style={styles.tableCell}>{formatAngle(left, unit)}</Text>
    <Text style={styles.tableCell}>{formatAngle(right, unit)}</Text>
  </View>
);

const shownAngle = (value: number) => (
  Number.isFinite(value) ? displayedFlexion(value) : value
);
const rangeMin = (range: AngleRange | null) => (
  range === null ? Number.NaN : shownAngle(range.min)
);
const rangeMax = (range: AngleRange | null) => (
  range === null ? Number.NaN : shownAngle(range.max)
);

/** One decimal, matching the numbers printed on screen. */
const tenth = (value: number) => Math.round(value * 10) / 10;

/** How far apart the two knees are, using the angles the screen shows. */
const kneeDifference = (left: number, right: number): { gap: number; note: string } => {
  if (!Number.isFinite(left) || !Number.isFinite(right)) {
    return { gap: Number.NaN, note: '' };
  }
  const leftTenth = tenth(left);
  const rightTenth = tenth(right);
  const gap = Math.abs(leftTenth - rightTenth);
  if (gap === 0) {
    return { gap, note: 'Equal' };
  }
  return { gap, note: leftTenth > rightTenth ? 'Left is more bent' : 'Right is more bent' };
};

export const DashboardScreen: React.FC = () => {
  const {
    metrics, resetRange, connectionState, isStreaming, settings, stopSummary,
  } = useTelemetry();
  const unit = settings.angleUnit;
  const { width } = useWindowDimensions();
  const gaugeSize = Math.max(120, Math.min(MAX_GAUGE_SIZE, Math.floor((width - HORIZONTAL_CHROME) / 2)));
  const [targets, setTargets] = useState(getTargets);
  const [reps, setReps] = useState(getReps);
  const [banner, setBanner] = useState<{ text: string; id: number } | null>(null);

  useEffect(() => {
    const live = connectionState !== 'DISCONNECTED' && connectionState !== 'CONNECTING';
    if (!live) {
      setReps(clearRepsForNewConnection());
      setBanner(null);
      return;
    }
    const result = observeAngles(
      metrics.leftAngle,
      metrics.rightAngle,
      isStreaming,
      metrics.receivedPackets,
    );
    setReps(result.reps);
    if (result.reached.length > 0) {
      const names = result.reached
        .map((hit) => `${hit.side === 'left' ? 'Left' : 'Right'} reached ${hit.target}°`)
        .join(' · ');
      setBanner({ text: names, id: metrics.receivedPackets });
      buzz();
    }
  }, [
    connectionState,
    isStreaming,
    metrics.leftAngle,
    metrics.rightAngle,
    metrics.receivedPackets,
  ]);

  useEffect(() => {
    if (banner === null) {
      return undefined;
    }
    const timer = setTimeout(() => setBanner(null), 2000);
    return () => clearTimeout(timer);
  }, [banner]);

  const { leftRange, rightRange } = metrics;
  const difference = kneeDifference(shownAngle(metrics.leftAngle), shownAngle(metrics.rightAngle));
  const summaryGap = stopSummary === null
    ? null
    : kneeDifference(stopSummary.leftMax, stopSummary.rightMax);

  return (
    <ScrollView style={styles.container}>
      {!isStreaming && (
        <Text style={styles.hint}>
          {connectionState === 'CONNECTED'
            ? 'Stream paused. Press [S] on the Control tab to start.'
            : connectionState === 'RECONNECTING'
              ? 'Connection lost. Reconnecting...'
              : 'Device not connected. Connect from the Connect tab.'}
        </Text>
      )}

      {!isStreaming && stopSummary !== null && summaryGap !== null && (
        <View style={styles.card}>
          <Text style={styles.chartTitle}>Session summary</Text>
          <RangeRow title="Max" left={stopSummary.leftMax} right={stopSummary.rightMax} unit={unit} />
          <View style={styles.tableRow}>
            <Text style={[styles.tableCell, styles.rowTitle]}>Difference</Text>
            <Text style={[styles.tableCell, styles.diffValue]} testID="summary-difference">
              {Number.isFinite(summaryGap.gap) ? formatAngle(summaryGap.gap, unit) : '--'}
            </Text>
            <Text style={[styles.tableCell, styles.diffNote]}>{summaryGap.note}</Text>
          </View>
          <Text style={styles.summaryCount} testID="summary-left-count">
            {`Left reached ${stopSummary.leftTarget}° · ${stopSummary.leftCount}`}
          </Text>
          <Text style={styles.summaryCount} testID="summary-right-count">
            {`Right reached ${stopSummary.rightTarget}° · ${stopSummary.rightCount}`}
          </Text>
        </View>
      )}

      {/* Two gauges side by side */}
      <View style={styles.gaugeRow}>
        <View style={styles.gaugeCard}>
          <AngleGauge angle={shownAngle(metrics.leftAngle)} label="Left Knee" size={gaugeSize} unit={unit} />
        </View>
        <View style={styles.gaugeCard}>
          <AngleGauge angle={shownAngle(metrics.rightAngle)} label="Right Knee" size={gaugeSize} unit={unit} />
        </View>
      </View>

      <View style={styles.card}>
        <Text style={styles.chartTitle}>Angle over time</Text>
        <LiveChart
          leftAngle={metrics.leftAngle}
          rightAngle={metrics.rightAngle}
          sampleCount={metrics.receivedPackets}
          streaming={isStreaming}
          connected={connectionState !== 'DISCONNECTED' && connectionState !== 'CONNECTING'}
          width={Math.max(160, width - 64)}
        />
      </View>

      <View style={styles.card}>
        <Text style={styles.chartTitle}>Target angle</Text>
        {(['left', 'right'] as const).map((side) => (
          <View key={side} style={styles.targetRow}>
            <Text style={styles.targetLabel}>{side === 'left' ? 'Left' : 'Right'}</Text>
            <TouchableOpacity
              style={[styles.stepButton, targets[side] <= TARGET_MIN && styles.stepDisabled]}
              onPress={() => {
                const next = changeTarget(side, targets[side] - TARGET_STEP);
                setTargets(next.targets);
                setReps(next.reps);
                setBanner(null);
              }}
              disabled={targets[side] <= TARGET_MIN}
              accessibilityRole="button"
              accessibilityLabel={side === 'left' ? 'Lower left target' : 'Lower right target'}
            >
              <Text style={styles.stepText}>-</Text>
            </TouchableOpacity>
            <Text style={styles.targetValue}>{targets[side]}°</Text>
            <TouchableOpacity
              style={[styles.stepButton, targets[side] >= TARGET_MAX && styles.stepDisabled]}
              onPress={() => {
                const next = changeTarget(side, targets[side] + TARGET_STEP);
                setTargets(next.targets);
                setReps(next.reps);
                setBanner(null);
              }}
              disabled={targets[side] >= TARGET_MAX}
              accessibilityRole="button"
              accessibilityLabel={side === 'left' ? 'Raise left target' : 'Raise right target'}
            >
              <Text style={styles.stepText}>+</Text>
            </TouchableOpacity>
            <Text style={styles.countText}>{side === 'left' ? reps.leftCount : reps.rightCount}</Text>
          </View>
        ))}
        <TouchableOpacity
          style={styles.countReset}
          onPress={() => setReps(resetReps())}
          accessibilityRole="button"
        >
          <Text style={styles.resetText}>Reset count</Text>
        </TouchableOpacity>
        {banner !== null && <Text style={styles.reached}>{banner.text}</Text>}
      </View>

      {/* Range of motion (ROM) */}
      <View style={styles.card}>
        <View style={styles.tableRow}>
          <Text style={[styles.tableCell, styles.rowTitle]}>Range of Motion</Text>
          <Text style={[styles.tableCell, styles.columnTitle]}>Left</Text>
          <Text style={[styles.tableCell, styles.columnTitle]}>Right</Text>
        </View>
        <RangeRow title="Min" left={rangeMin(leftRange)} right={rangeMin(rightRange)} unit={unit} />
        <RangeRow title="Max" left={rangeMax(leftRange)} right={rangeMax(rightRange)} unit={unit} />
        <RangeRow
          title="ROM"
          left={rangeOfMotion(
            leftRange === null ? null : { min: rangeMin(leftRange), max: rangeMax(leftRange) },
          )}
          right={rangeOfMotion(
            rightRange === null ? null : { min: rangeMin(rightRange), max: rangeMax(rightRange) },
          )}
          unit={unit}
        />
        <View style={styles.tableRow}>
          <Text style={[styles.tableCell, styles.rowTitle]}>Difference</Text>
          <Text style={[styles.tableCell, styles.diffValue]}>
            {Number.isFinite(difference.gap) ? formatAngle(difference.gap, unit) : '--'}
          </Text>
          <Text style={[styles.tableCell, styles.diffNote]}>{difference.note}</Text>
        </View>

        <TouchableOpacity
          style={styles.resetButton}
          onPress={resetRange}
          accessibilityRole="button"
        >
          <Text style={styles.resetText}>Reset Range</Text>
        </TouchableOpacity>
      </View>

      {/* Stream health */}
      <View style={styles.footerInfo}>
        <Text style={styles.infoText}>
          Data Rate: {metrics.packetRateHz.toFixed(0)} Hz (Target: {TX_FREQ_HZ} Hz)
        </Text>
        <Text style={styles.infoText}>Packet Loss: {metrics.lossPercent.toFixed(1)}%</Text>
      </View>
    </ScrollView>
  );
};

const styles = StyleSheet.create({
  container: {
    flex: 1,
    backgroundColor: '#121212',
  },
  hint: {
    color: '#FFB74D',
    fontSize: 13,
    textAlign: 'center',
    marginBottom: 12,
  },
  gaugeRow: {
    flexDirection: 'row',
    justifyContent: 'center',
    gap: 16,
    marginBottom: 16,
  },
  gaugeCard: {
    backgroundColor: '#1E1E1E',
    borderRadius: 8,
    padding: 8,
    paddingBottom: 12,
    alignItems: 'center',
    borderWidth: 1,
    borderColor: '#2D2D2D',
    overflow: 'visible',
  },
  chartTitle: {
    color: '#B0BEC5',
    fontSize: 13,
    marginBottom: 8,
  },
  card: {
    backgroundColor: '#1E1E1E',
    borderRadius: 8,
    padding: 16,
    marginBottom: 16,
    borderWidth: 1,
    borderColor: '#2D2D2D',
  },
  tableRow: {
    flexDirection: 'row',
    paddingVertical: 6,
    borderBottomWidth: StyleSheet.hairlineWidth,
    borderBottomColor: '#2D2D2D',
  },
  tableCell: {
    flex: 1,
    color: '#FFFFFF',
    fontSize: 15,
    textAlign: 'right',
    fontVariant: ['tabular-nums'],
  },
  rowTitle: {
    flex: 1.4,
    color: '#B0BEC5',
    textAlign: 'left',
  },
  columnTitle: {
    color: '#00B4D8',
    fontWeight: 'bold',
  },
  diffValue: {
    color: '#FFFFFF',
    fontWeight: '700',
    fontSize: 18,
  },
  diffNote: {
    color: '#B0BEC5',
    fontSize: 13,
  },
  targetRow: {
    flexDirection: 'row',
    alignItems: 'center',
    justifyContent: 'center',
    gap: 12,
    marginBottom: 8,
  },
  targetLabel: {
    color: '#FFFFFF',
    fontSize: 16,
    fontWeight: '700',
    width: 52,
  },
  stepButton: {
    width: 36,
    height: 36,
    borderRadius: 18,
    borderWidth: 1,
    borderColor: '#00B4D8',
    alignItems: 'center',
    justifyContent: 'center',
  },
  stepDisabled: {
    borderColor: '#2D2D2D',
    opacity: 0.4,
  },
  stepText: {
    color: '#00B4D8',
    fontSize: 22,
    lineHeight: 24,
  },
  targetValue: {
    color: '#FFFFFF',
    fontSize: 28,
    fontWeight: '700',
    minWidth: 88,
    textAlign: 'center',
    fontVariant: ['tabular-nums'],
  },
  countText: {
    color: '#FFFFFF',
    fontSize: 18,
    fontWeight: '700',
    minWidth: 28,
    textAlign: 'right',
    fontVariant: ['tabular-nums'],
  },
  countReset: {
    alignSelf: 'flex-end',
    marginTop: 4,
  },
  reached: {
    color: '#FFB74D',
    fontSize: 15,
    fontWeight: '700',
    textAlign: 'center',
    marginTop: 10,
  },
  summaryCount: {
    color: '#FFFFFF',
    fontSize: 15,
    marginTop: 8,
  },
  resetButton: {
    marginTop: 12,
    alignSelf: 'flex-end',
    paddingHorizontal: 12,
    paddingVertical: 8,
    borderRadius: 6,
    borderWidth: 1,
    borderColor: '#00B4D8',
  },
  resetText: {
    color: '#00B4D8',
    fontSize: 13,
    fontWeight: '600',
  },
  footerInfo: {
    flexDirection: 'row',
    justifyContent: 'space-between',
    paddingHorizontal: 8,
  },
  infoText: {
    color: '#888888',
    fontSize: 12,
  },
});
