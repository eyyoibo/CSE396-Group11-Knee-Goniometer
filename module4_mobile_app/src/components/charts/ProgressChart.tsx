/**
 * @file ProgressChart.tsx
 * @brief Range of motion and largest flexion of one person, recording by recording,
 *        as in the people window of the desktop program.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { useState } from 'react';
import { StyleSheet, View } from 'react-native';
import Svg, { Circle, Line, Polyline, Text as SvgText } from 'react-native-svg';

import type { LegSummary } from '../../recording/types';
import { Text } from '../ui/Text';
import { palette, space, svgFont, type } from '../../theme';
import { niceStep, toSegments } from './TraceChart';

const PAD = { left: 34, right: 12, top: 8, bottom: 22 };
const HEIGHT = 180;
const SERIES = [
  { name: 'Left range', color: palette.left, dashed: false, side: 'left', value: 'rom' },
  { name: 'Right range', color: palette.right, dashed: false, side: 'right', value: 'rom' },
  { name: 'Left peak', color: palette.left, dashed: true, side: 'left', value: 'max' },
  { name: 'Right peak', color: palette.right, dashed: true, side: 'right', value: 'max' },
] as const;

export interface ProgressPoint {
  left?: LegSummary;
  right?: LegSummary;
}

/** `recordings`: oldest first. */
export const ProgressChart: React.FC<{ recordings: ProgressPoint[] }> = ({ recordings }) => {
  const [width, setWidth] = useState(0);
  const lines = SERIES.map((s) => ({
    ...s, points: recordings.map((r, i) => ({ t: i + 1, v: r[s.side]?.[s.value] ?? Number.NaN })),
  }));
  const values = lines.flatMap((l) => l.points.map((p) => p.v)).filter(Number.isFinite);
  const step = niceStep(Math.max(20, ...values));
  const top = Math.ceil(Math.max(20, ...values) / step) * step;
  const last = Math.max(2, recordings.length);
  const x = (n: number) => PAD.left + ((n - 1) / (last - 1)) * (width - PAD.left - PAD.right);
  const y = (v: number) => PAD.top + (1 - v / top) * (HEIGHT - PAD.top - PAD.bottom);
  const every = Math.max(1, Math.ceil(niceStep(last, 6)));
  const numbers = recordings.map((_, i) => i + 1).filter((n) => n === 1 || n % every === 0);
  return (
    <View testID="progress-chart" accessibilityLabel={`Range of motion and largest flexion of ${recordings.length} recordings`}>
      <Text style={type.small}>Range of motion and largest flexion (degrees)</Text>
      <View style={{ height: HEIGHT }} onLayout={(e) => setWidth(e.nativeEvent.layout.width)} testID="progress-plot">
        {width > 0 && (
          <Svg width={width} height={HEIGHT}>
            {Array.from({ length: Math.round(top / step) + 1 }, (_, i) => i * step).map((v) => (
              <React.Fragment key={v}>
                <Line x1={PAD.left} x2={width - PAD.right} y1={y(v)} y2={y(v)} stroke={palette.line} strokeWidth={0.5} />
                <SvgText fontFamily={svgFont} x={PAD.left - 6} y={y(v) + 4} fill={palette.faint} fontSize={10} textAnchor="end">
                  {`${v}`}
                </SvgText>
              </React.Fragment>
            ))}
            {numbers.map((n) => (
              <SvgText key={n} fontFamily={svgFont} x={x(n)} y={HEIGHT - 6} fill={palette.faint} fontSize={10} textAnchor="middle">
                {`${n}`}
              </SvgText>
            ))}
            {lines.map((l) => (
              <React.Fragment key={l.name}>
                {toSegments(l.points, x, y).map((points, i) => (
                  <Polyline key={i} points={points} fill="none" stroke={l.color} strokeWidth={l.dashed ? 1.5 : 2}
                    strokeDasharray={l.dashed ? '5,4' : undefined} strokeLinejoin="round" />
                ))}
                {l.points.filter((p) => Number.isFinite(p.v)).map((p) => (
                  <Circle key={p.t} cx={x(p.t)} cy={y(p.v)} r={3} fill={l.dashed ? palette.surface : l.color} stroke={l.color} />
                ))}
              </React.Fragment>
            ))}
          </Svg>
        )}
      </View>
      <View style={styles.legend}>
        {lines.map((l) => (
          <View key={l.name} style={styles.item}>
            <View style={[styles.dot, { borderColor: l.color }, !l.dashed && { backgroundColor: l.color }]} />
            <Text style={type.small}>{l.name}</Text>
          </View>
        ))}
      </View>
    </View>
  );
};

const styles = StyleSheet.create({
  legend: {
    flexDirection: 'row',
    flexWrap: 'wrap',
    columnGap: space.m,
    paddingLeft: PAD.left,
  },
  item: {
    flexDirection: 'row',
    alignItems: 'center',
    gap: 6,
  },
  dot: {
    width: 8,
    height: 8,
    borderRadius: 4,
    borderWidth: 1,
  },
});
