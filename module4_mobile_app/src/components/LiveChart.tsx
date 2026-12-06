/**
 * @file LiveChart.tsx
 * @brief Live angle-versus-time chart for the dashboard.
 *
 * While a measurement is running, the left and right knee angles are drawn
 * for the last 20 seconds. The scale is 0-150 degrees. Negatives are drawn
 * as 0, matching the numbers on screen. The saved CSV is not involved.
 */

import React, { useEffect, useState } from 'react';
import { StyleSheet, Text, View } from 'react-native';
import Svg, { Line, Polyline, Text as SvgText } from 'react-native-svg';

import { GAUGE_MAJOR_TICK_DEG, GAUGE_MAX_DEG, GAUGE_MIN_DEG } from '../config/gauge';
import { displayedFlexion } from './legGeometry';
import { LEFT_COLOR, RIGHT_COLOR, toPolylinePoints } from './SessionChart';

/** How much of the measurement the live chart keeps on screen. */
const WINDOW_MS = 20_000;
/** Ignore a second sample that arrives in the same refresh. */
const MIN_GAP_MS = 90;

const AXIS_WIDTH = 34;
const PADDING_TOP = 8;
const PADDING_BOTTOM = 20;

interface LivePoint {
  timestampMs: number;
  left: number;
  right: number;
}

export interface LiveChartProps {
  leftAngle: number;
  rightAngle: number;
  /** Changes on every screen refresh that carried a new packet. */
  sampleCount: number;
  streaming: boolean;
  /** False only while the device is fully disconnected. */
  connected: boolean;
  width: number;
  height?: number;
}

export const LiveChart: React.FC<LiveChartProps> = ({
  leftAngle,
  rightAngle,
  sampleCount,
  streaming,
  connected,
  width,
  height = 168,
}) => {
  const [points, setPoints] = useState<LivePoint[]>([]);

  useEffect(() => {
    if (!connected) {
      setPoints([]);
      return;
    }
    if (!streaming || sampleCount === 0) {
      return;
    }
    if (!Number.isFinite(leftAngle) && !Number.isFinite(rightAngle)) {
      return;
    }
    const now = Date.now();
    setPoints((prev) => {
      if (prev.length > 0 && now - prev[prev.length - 1].timestampMs < MIN_GAP_MS) {
        return prev;
      }
      const last = prev[prev.length - 1];
      const next: LivePoint = {
        timestampMs: now,
        left: Number.isFinite(leftAngle) ? displayedFlexion(leftAngle) : (last?.left ?? 0),
        right: Number.isFinite(rightAngle) ? displayedFlexion(rightAngle) : (last?.right ?? 0),
      };
      const cutoff = now - WINDOW_MS;
      return [...prev, next].filter((p) => p.timestampMs >= cutoff);
    });
  }, [leftAngle, rightAngle, sampleCount, streaming, connected]);

  const box = {
    x: AXIS_WIDTH,
    y: PADDING_TOP,
    width: Math.max(1, width - AXIS_WIDTH - 4),
    height: height - PADDING_TOP - PADDING_BOTTOM,
  };
  const gridValues: number[] = [];
  for (let v = GAUGE_MIN_DEG; v <= GAUGE_MAX_DEG; v += GAUGE_MAJOR_TICK_DEG) {
    gridValues.push(v);
  }
  const t0 = points.length > 0 ? points[points.length - 1].timestampMs - WINDOW_MS : 0;
  const yOf = (v: number) => box.y + (1 - (v - GAUGE_MIN_DEG) / (GAUGE_MAX_DEG - GAUGE_MIN_DEG)) * box.height;
  const left = points.map((p) => ({ timestampMs: p.timestampMs, value: p.left }));
  const right = points.map((p) => ({ timestampMs: p.timestampMs, value: p.right }));

  return (
    <View accessible accessibilityLabel="Live knee angle over time">
      <Svg width={width} height={height}>
        {gridValues.map((v) => (
          <React.Fragment key={v}>
            <Line x1={box.x} y1={yOf(v)} x2={box.x + box.width} y2={yOf(v)} stroke="#2D2D2D" strokeWidth={1} />
            <SvgText x={box.x - 6} y={yOf(v) + 4} fill="#757575" fontSize={10} textAnchor="end">
              {`${v}°`}
            </SvgText>
          </React.Fragment>
        ))}
        {left.length > 0 && (
          <Polyline
            testID="live-chart-left"
            points={toPolylinePoints(left, t0, WINDOW_MS, box)}
            fill="none"
            stroke={LEFT_COLOR}
            strokeWidth={2}
          />
        )}
        {right.length > 0 && (
          <Polyline
            testID="live-chart-right"
            points={toPolylinePoints(right, t0, WINDOW_MS, box)}
            fill="none"
            stroke={RIGHT_COLOR}
            strokeWidth={2}
          />
        )}
        <SvgText x={box.x} y={height - 4} fill="#757575" fontSize={10}>20 s</SvgText>
        <SvgText x={box.x + box.width} y={height - 4} fill="#757575" fontSize={10} textAnchor="end">
          now
        </SvgText>
      </Svg>
      <View style={styles.legend}>
        <View style={[styles.swatch, { backgroundColor: LEFT_COLOR }]} />
        <Text style={styles.legendText}>Left</Text>
        <View style={[styles.swatch, { backgroundColor: RIGHT_COLOR }]} />
        <Text style={styles.legendText}>Right</Text>
      </View>
      {points.length === 0 && (
        <Text style={styles.hint}>The line is drawn while measurement is running.</Text>
      )}
    </View>
  );
};

const styles = StyleSheet.create({
  legend: {
    flexDirection: 'row',
    alignItems: 'center',
    justifyContent: 'center',
    gap: 6,
    marginTop: 4,
  },
  swatch: {
    width: 12,
    height: 3,
    borderRadius: 2,
  },
  legendText: {
    color: '#B0BEC5',
    fontSize: 12,
    marginRight: 10,
  },
  hint: {
    color: '#757575',
    fontSize: 12,
    textAlign: 'center',
    marginTop: 4,
  },
});
