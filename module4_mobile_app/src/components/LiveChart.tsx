/**
 * @file LiveChart.tsx
 * @brief Live angle-versus-time chart for the dashboard.
 *
 * Samples are stored from the first streaming packet, including while this
 * tab is closed, so the line begins at 0° when measurement starts. Until 20
 * seconds have passed the line fills the chart from that start to now. After
 * that it keeps the last 20 seconds. The scale is 0-150 degrees. Negatives
 * are drawn as 0. The saved CSV is not involved.
 */

import React from 'react';
import { StyleSheet, Text, View } from 'react-native';
import Svg, { Line, Polyline, Text as SvgText } from 'react-native-svg';

import { GAUGE_MAJOR_TICK_DEG, GAUGE_MAX_DEG, GAUGE_MIN_DEG } from '../config/gauge';
import { getLiveSeries, LIVE_WINDOW_MS, subscribeLiveSeries } from './liveSeries';
import { LEFT_COLOR, RIGHT_COLOR, toPolylinePoints } from './SessionChart';

const AXIS_WIDTH = 34;
const PADDING_TOP = 8;
const PADDING_BOTTOM = 20;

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
  width,
  height = 168,
}) => {
  const points = React.useSyncExternalStore(subscribeLiveSeries, getLiveSeries, getLiveSeries);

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
  const newest = points.length > 0 ? points[points.length - 1].timestampMs : 0;
  const oldest = points.length > 0 ? points[0].timestampMs : newest;
  const elapsed = newest - oldest;
  const filling = elapsed < LIVE_WINDOW_MS;
  const t0 = filling ? oldest : newest - LIVE_WINDOW_MS;
  const span = filling ? Math.max(elapsed, 1) : LIVE_WINDOW_MS;
  const yOf = (v: number) => box.y + (1 - (v - GAUGE_MIN_DEG) / (GAUGE_MAX_DEG - GAUGE_MIN_DEG)) * box.height;
  const left = points.map((p) => ({ timestampMs: p.timestampMs, value: p.left }));
  const right = points.map((p) => ({ timestampMs: p.timestampMs, value: p.right }));

  return (
    <View
      accessible
      accessibilityLabel={
        points.length === 0
          ? 'Live knee angle over time'
          : `Live knee angle over time from ${points[0].left.toFixed(1)}`
      }
    >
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
            points={toPolylinePoints(left, t0, span, box)}
            fill="none"
            stroke={LEFT_COLOR}
            strokeWidth={2}
          />
        )}
        {right.length > 0 && (
          <Polyline
            testID="live-chart-right"
            points={toPolylinePoints(right, t0, span, box)}
            fill="none"
            stroke={RIGHT_COLOR}
            strokeWidth={2}
          />
        )}
        <SvgText x={box.x} y={height - 4} fill="#757575" fontSize={10}>{filling ? '0 s' : '20 s'}</SvgText>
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
