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

import React from 'react';
import { ScrollView, StyleSheet, Text, TouchableOpacity, useWindowDimensions, View } from 'react-native';

import { AngleGauge } from '../components/AngleGauge';
import { TX_FREQ_HZ } from '../config/protocol';
import { useTelemetry } from '../state/TelemetryContext';
import { AngleUnit } from '../settings/settings';
import { AngleRange, rangeOfMotion } from '../telemetry/LiveMetrics';
import { formatAngle } from '../utils/format';

/** Horizontal padding of the app content (16) and cards (8), plus the gap between cards. */
const HORIZONTAL_CHROME = 2 * 16 + 4 * 8 + 12;
const MAX_GAUGE_SIZE = 220;

const RangeRow: React.FC<{ title: string; left: number; right: number; unit: AngleUnit }> = ({
  title, left, right, unit,
}) => (
  <View style={styles.tableRow}>
    <Text style={[styles.tableCell, styles.rowTitle]}>{title}</Text>
    <Text style={styles.tableCell}>{formatAngle(left, unit)}</Text>
    <Text style={styles.tableCell}>{formatAngle(right, unit)}</Text>
  </View>
);

const rangeMin = (range: AngleRange | null) => (range === null ? Number.NaN : range.min);
const rangeMax = (range: AngleRange | null) => (range === null ? Number.NaN : range.max);

export const DashboardScreen: React.FC = () => {
  const {
    metrics, resetRange, connectionState, isStreaming, settings,
  } = useTelemetry();
  const unit = settings.angleUnit;
  const { width } = useWindowDimensions();
  const gaugeSize = Math.max(120, Math.min(MAX_GAUGE_SIZE, Math.floor((width - HORIZONTAL_CHROME) / 2)));

  const { leftRange, rightRange } = metrics;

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

      {/* Two gauges side by side */}
      <View style={styles.gaugeRow}>
        <View style={styles.gaugeCard}>
          <AngleGauge angle={metrics.leftAngle} label="Left Knee" size={gaugeSize} unit={unit} />
        </View>
        <View style={styles.gaugeCard}>
          <AngleGauge angle={metrics.rightAngle} label="Right Knee" size={gaugeSize} unit={unit} />
        </View>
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
          left={rangeOfMotion(leftRange)}
          right={rangeOfMotion(rightRange)}
          unit={unit}
        />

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
    justifyContent: 'space-between',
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
