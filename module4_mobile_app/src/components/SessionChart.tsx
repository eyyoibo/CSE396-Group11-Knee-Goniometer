/**
 * @file SessionChart.tsx
 * @brief Angle-vs-time line chart for a recorded session (react-native-svg).
 *
 * Draws the left (cyan) and right (orange) knee angles over time on a
 * 0-150 degree scale, with grid lines every 30 degrees. Long sessions are
 * min-max decimated per leg, so they appear as a dense band covering the
 * real range of motion rather than a flattened line.
 */

import React, { useMemo } from 'react';
import { StyleSheet, Text, View } from 'react-native';
import Svg, { Line, Polyline, Text as SvgText } from 'react-native-svg';

import { GAUGE_MAJOR_TICK_DEG, GAUGE_MAX_DEG, GAUGE_MIN_DEG } from '../config/gauge';
import { CHART_MAX_POINTS } from '../config/recording';
import { ChartPoint, minMaxDecimate } from '../recording/sessionStats';
import { SessionSample } from '../recording/types';
import { formatDuration } from '../utils/format';

export const LEFT_COLOR = '#00B4D8';
export const RIGHT_COLOR = '#FF9800';

const AXIS_WIDTH = 34;
const PADDING_TOP = 8;
const PADDING_BOTTOM = 20;

export interface SessionChartProps {
  samples: readonly SessionSample[];
  width: number;
  height?: number;
}

export interface ChartBox {
  x: number;
  y: number;
  width: number;
  height: number;
}

/**
 * "x,y x,y ..." for an SVG polyline. Time maps to x over [t0, t0 + span]
 * (shared by both legs so they line up); out-of-scale angles are clamped.
 */
export function toPolylinePoints(
  points: readonly ChartPoint[],
  t0: number,
  spanMs: number,
  box: ChartBox,
): string {
  const span = Math.max(1, spanMs);
  return points
    .map((p) => {
      const value = Math.min(GAUGE_MAX_DEG, Math.max(GAUGE_MIN_DEG, p.value));
      const x = box.x + ((p.timestampMs - t0) / span) * box.width;
      const y = box.y + (1 - (value - GAUGE_MIN_DEG) / (GAUGE_MAX_DEG - GAUGE_MIN_DEG)) * box.height;
      return `${x.toFixed(1)},${y.toFixed(1)}`;
    })
    .join(' ');
}

export const SessionChart: React.FC<SessionChartProps> = ({ samples, width, height = 200 }) => {
  const left = useMemo(() => minMaxDecimate(samples, (s) => s.leftAngle, CHART_MAX_POINTS), [samples]);
  const right = useMemo(() => minMaxDecimate(samples, (s) => s.rightAngle, CHART_MAX_POINTS), [samples]);
  const box = {
    x: AXIS_WIDTH,
    y: PADDING_TOP,
    width: width - AXIS_WIDTH - 4,
    height: height - PADDING_TOP - PADDING_BOTTOM,
  };
  const gridValues: number[] = [];
  for (let v = GAUGE_MIN_DEG; v <= GAUGE_MAX_DEG; v += GAUGE_MAJOR_TICK_DEG) {
    gridValues.push(v);
  }
  const t0 = samples.length > 0 ? samples[0].timestampMs : 0;
  const durationMs = samples.length > 1 ? samples[samples.length - 1].timestampMs - t0 : 0;
  const yOf = (v: number) => box.y + (1 - (v - GAUGE_MIN_DEG) / (GAUGE_MAX_DEG - GAUGE_MIN_DEG)) * box.height;

  return (
    <View accessible accessibilityLabel="Knee angle over time chart">
      <Svg width={width} height={height}>
        {gridValues.map((v) => (
          <React.Fragment key={v}>
            <Line x1={box.x} y1={yOf(v)} x2={box.x + box.width} y2={yOf(v)} stroke="#2D2D2D" strokeWidth={1} />
            <SvgText x={box.x - 6} y={yOf(v) + 4} fill="#757575" fontSize={10} textAnchor="end">
              {`${v}°`}
            </SvgText>
          </React.Fragment>
        ))}
        <Polyline
          testID="chart-left"
          points={toPolylinePoints(left, t0, durationMs, box)}
          fill="none"
          stroke={LEFT_COLOR}
          strokeWidth={1.5}
        />
        <Polyline
          testID="chart-right"
          points={toPolylinePoints(right, t0, durationMs, box)}
          fill="none"
          stroke={RIGHT_COLOR}
          strokeWidth={1.5}
        />
        <SvgText x={box.x} y={height - 4} fill="#757575" fontSize={10}>0 s</SvgText>
        <SvgText x={box.x + box.width} y={height - 4} fill="#757575" fontSize={10} textAnchor="end">
          {formatDuration(durationMs)}
        </SvgText>
      </Svg>
      <View style={styles.legend}>
        <View style={[styles.swatch, { backgroundColor: LEFT_COLOR }]} />
        <Text style={styles.legendText}>Left</Text>
        <View style={[styles.swatch, { backgroundColor: RIGHT_COLOR }]} />
        <Text style={styles.legendText}>Right</Text>
      </View>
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
});
