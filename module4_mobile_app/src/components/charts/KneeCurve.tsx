/**
 * @file KneeCurve.tsx
 * @brief The knee angles of one recording or repetition over seconds, on request
 *        above the curve to copy and what is allowed around it.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { useState } from 'react';
import { StyleSheet, View } from 'react-native';
import Svg, { Line, Polygon, Polyline, Text as SvgText } from 'react-native-svg';

import type { KneeTrace } from '../../movement/sample';
import type { Band } from '../../movement/TryRun';
import { Text } from '../ui/Text';
import { palette, space, svgFont, type } from '../../theme';
import { niceStep, toSegments } from './TraceChart';

const PAD = { left: 34, right: 10, top: 6, bottom: 20 };

/** So many points are enough for the width of a phone. */
const MAX_POINTS = 300;

function points(x: number[], y: number[]) {
  const stride = Math.max(1, Math.ceil(x.length / MAX_POINTS));
  return x.flatMap((t, i) => (i % stride === 0 || i === x.length - 1 ? [{ t, v: y[i] }] : []));
}

export const KneeCurve: React.FC<{
  trace: KneeTrace;
  band?: Band;
  /** Seconds shown; default: everything, at least `minSeconds`. */
  range?: [number, number];
  minSeconds?: number;
  height: number;
  testID?: string;
}> = ({ trace, band, range, minSeconds = 1, height, testID }) => {
  const [width, setWidth] = useState(0);
  const [from, to] = range ?? [0, Math.max(minSeconds, trace.x[trace.x.length - 1] ?? 0)];
  const values = [...trace.y[0], ...trace.y[1], ...(band?.low ?? []), ...(band?.high ?? [])].filter(Number.isFinite);
  const lo = Math.floor(values.reduce((a, b) => Math.min(a, b), 0) / 10) * 10;
  const hi = Math.ceil((values.reduce((a, b) => Math.max(a, b), band === undefined ? 60 : 0) + 5) / 10) * 10;
  const plotW = Math.max(1, width - PAD.left - PAD.right);
  const plotH = Math.max(1, height - PAD.top - PAD.bottom);
  const x = (t: number) => PAD.left + ((t - from) / (to - from)) * plotW;
  const y = (v: number) => PAD.top + (1 - (v - lo) / (hi - lo)) * plotH;
  const ticks = (low: number, high: number, count: number) => {
    const step = niceStep(high - low, count);
    const first = Math.ceil(low / step - 1e-9);
    return Array.from({ length: Math.floor(high / step + 1e-9) - first + 1 }, (_, i) => (first + i) * step);
  };
  const shown = trace.x.findIndex((t) => t >= from);
  const seen = shown < 0 ? { x: [], y: [[], []] } : { x: trace.x.slice(shown), y: trace.y.map((v) => v.slice(shown)) };
  const line = (data: { t: number; v: number }[], color: string, dashed: boolean, thickness: number) => (
    toSegments(data, x, y).map((text, i) => (
      <Polyline key={`${color}${i}`} points={text} fill="none" stroke={color} strokeWidth={thickness} strokeLinejoin="round"
        strokeDasharray={dashed ? '5,4' : undefined} />
    ))
  );

  return (
    <View testID={testID}>
      <View style={{ height }} onLayout={(e) => setWidth(e.nativeEvent.layout.width)}>
        {width > 0 && (
          <Svg width={width} height={height}>
            {band !== undefined && (
              <>
                <Polygon fill={palette.muted} fillOpacity={0.1} points={[
                  ...band.x.map((t, i) => `${x(t)},${y(band.high[i])}`),
                  ...band.x.map((t, i) => `${x(t)},${y(band.low[i])}`).reverse(),
                ].join(' ')} />
                {line(points(band.x, band.low), palette.muted, true, 1.2)}
                {line(points(band.x, band.high), palette.muted, true, 1.2)}
                {line(points(band.x, band.wanted), palette.muted, false, 2)}
              </>
            )}
            {ticks(lo, hi, height < 120 ? 2 : 4).map((v) => (
              <React.Fragment key={v}>
                <Line x1={PAD.left} x2={width - PAD.right} y1={y(v)} y2={y(v)} stroke={palette.line} strokeWidth={StyleSheet.hairlineWidth} />
                <SvgText fontFamily={svgFont} x={PAD.left - 6} y={y(v) + 4} fill={palette.faint} fontSize={10} textAnchor="end">{`${v}°`}</SvgText>
              </React.Fragment>
            ))}
            {ticks(from, to, 4).map((t) => (
              <SvgText key={t} fontFamily={svgFont} x={x(t)} y={height - 5} fill={palette.faint} fontSize={10} textAnchor="middle">
                {`${Math.round(t * 10) / 10} s`}
              </SvgText>
            ))}
            {line(points(seen.x, seen.y[0]), palette.left, false, 2.2)}
            {line(points(seen.x, seen.y[1]), palette.right, false, 2.2)}
          </Svg>
        )}
      </View>
      <View style={styles.legend}>
        {([
          ...(band === undefined ? [] : [['Movement to copy', palette.muted]]),
          [band === undefined ? 'Left' : 'You, left', palette.left],
          [band === undefined ? 'Right' : 'You, right', palette.right],
        ] as [string, string][]).map(([name, color]) => (
          <View key={name} style={styles.legendItem}>
            <View style={[styles.swatch, { backgroundColor: color }]} />
            <Text style={type.small}>{name}</Text>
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
