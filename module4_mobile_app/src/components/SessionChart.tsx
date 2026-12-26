/**
 * @file SessionChart.tsx
 * @brief Angle-vs-time chart for a recorded session (react-native-svg).
 *
 * Left and right encoder angles on a 0–150° scale with grid lines every 30°.
 * When the camera ran during the session its knee angle is drawn as a dashed
 * orchid line. Long sessions are min-max decimated per series, so they
 * appear as a dense band covering the real range of motion rather than a
 * flattened line.
 */

import React, { useMemo, useState } from 'react';
import { LayoutChangeEvent, StyleSheet, View } from 'react-native';
import Svg, { Line, Polyline, Text as SvgText } from 'react-native-svg';

import { CHART_MAX_POINTS } from '../config/recording';
import { ChartPoint, minMaxDecimate } from '../recording/sessionStats';
import { SessionSample } from '../recording/types';
import { Text } from './ui/Text';
import { palette, svgFont, space, type } from '../theme';
import { formatDuration } from '../utils/format';

export const CHART_MIN_DEG = 0;
export const CHART_MAX_DEG = 150;
const GRID_STEP_DEG = 30;

const AXIS_WIDTH = 34;
const PADDING_TOP = 8;
const PADDING_BOTTOM = 20;

export interface SessionChartProps {
  samples: readonly SessionSample[];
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
 * (shared by every series so they line up); out-of-scale angles are clamped.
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
      const value = Math.min(CHART_MAX_DEG, Math.max(CHART_MIN_DEG, p.value));
      const x = box.x + ((p.timestampMs - t0) / span) * box.width;
      const y = box.y + (1 - (value - CHART_MIN_DEG) / (CHART_MAX_DEG - CHART_MIN_DEG)) * box.height;
      return `${x.toFixed(1)},${y.toFixed(1)}`;
    })
    .join(' ');
}

/** Camera knee angle of a row, NaN when the row has no valid camera sample. */
export const cameraValue = (s: SessionSample): number => (
  s.validFlag === 1 && s.cameraAngle !== undefined ? s.cameraAngle : Number.NaN
);

export const SessionChart: React.FC<SessionChartProps> = ({ samples, height = 200 }) => {
  const [width, setWidth] = useState(0);
  const left = useMemo(() => minMaxDecimate(samples, (s) => s.leftAngle, CHART_MAX_POINTS), [samples]);
  const right = useMemo(() => minMaxDecimate(samples, (s) => s.rightAngle, CHART_MAX_POINTS), [samples]);
  const camera = useMemo(() => minMaxDecimate(samples, cameraValue, CHART_MAX_POINTS), [samples]);
  const onLayout = (e: LayoutChangeEvent) => setWidth(Math.round(e.nativeEvent.layout.width));

  const box = {
    x: AXIS_WIDTH,
    y: PADDING_TOP,
    width: Math.max(1, width - AXIS_WIDTH - 4),
    height: height - PADDING_TOP - PADDING_BOTTOM,
  };
  const gridValues: number[] = [];
  for (let v = CHART_MIN_DEG; v <= CHART_MAX_DEG; v += GRID_STEP_DEG) {
    gridValues.push(v);
  }
  const t0 = samples.length > 0 ? samples[0].timestampMs : 0;
  const durationMs = samples.length > 1 ? samples[samples.length - 1].timestampMs - t0 : 0;
  const yOf = (v: number) => box.y + (1 - (v - CHART_MIN_DEG) / (CHART_MAX_DEG - CHART_MIN_DEG)) * box.height;
  const axisText = { fill: palette.faint, fontSize: 10, fontFamily: svgFont };

  return (
    <View accessible accessibilityLabel="Knee angle over time chart" onLayout={onLayout}>
      <View style={{ height }}>
        {width > 0 && (
          <Svg width={width} height={height}>
            {gridValues.map((v) => (
              <React.Fragment key={v}>
                <Line x1={box.x} y1={yOf(v)} x2={box.x + box.width} y2={yOf(v)} stroke={palette.line} strokeWidth={1} />
                <SvgText x={box.x - 6} y={yOf(v) + 4} textAnchor="end" {...axisText}>{`${v}°`}</SvgText>
              </React.Fragment>
            ))}
            <Polyline testID="chart-left" points={toPolylinePoints(left, t0, durationMs, box)}
              fill="none" stroke={palette.left} strokeWidth={1.5} />
            <Polyline testID="chart-right" points={toPolylinePoints(right, t0, durationMs, box)}
              fill="none" stroke={palette.right} strokeWidth={1.5} />
            {camera.length > 0 && (
              <Polyline testID="chart-camera" points={toPolylinePoints(camera, t0, durationMs, box)}
                fill="none" stroke={palette.camera} strokeWidth={1.5} strokeDasharray="4 3" />
            )}
            <SvgText x={box.x} y={height - 4} {...axisText}>0 s</SvgText>
            <SvgText x={box.x + box.width} y={height - 4} textAnchor="end" {...axisText}>
              {formatDuration(durationMs)}
            </SvgText>
          </Svg>
        )}
      </View>
      <View style={styles.legend}>
        {[
          { color: palette.left, label: 'Left' },
          { color: palette.right, label: 'Right' },
          ...(camera.length > 0 ? [{ color: palette.camera, label: 'Camera' }] : []),
        ].map(({ color, label }) => (
          <View key={label} style={styles.legendItem}>
            <View style={[styles.swatch, { backgroundColor: color }]} />
            <Text style={type.small}>{label}</Text>
          </View>
        ))}
      </View>
    </View>
  );
};

const styles = StyleSheet.create({
  legend: {
    flexDirection: 'row',
    justifyContent: 'center',
    gap: space.l,
    marginTop: space.xs,
  },
  legendItem: {
    flexDirection: 'row',
    alignItems: 'center',
    gap: 6,
  },
  swatch: {
    width: 14,
    height: 3,
    borderRadius: 2,
  },
});
