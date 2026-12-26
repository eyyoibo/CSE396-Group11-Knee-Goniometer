/**
 * @file TraceChart.tsx
 * @brief Scrolling time chart of SeriesStore channels.
 *
 * Reads the last `windowMs` of each trace five times a second and draws
 * at most two points per pixel column (min/max decimation), so the cost
 * does not grow with the stream rate. NaN samples break the line.
 */

import React, { useEffect, useMemo, useState } from 'react';
import { LayoutChangeEvent, StyleSheet, View } from 'react-native';
import Svg, { Line, Polyline, Text as SvgText } from 'react-native-svg';

import { Text } from '../ui/Text';
import { palette, space, type, svgFont } from '../../theme';
import { SeriesName, SeriesStore } from '../../telemetry/SeriesStore';

export interface Trace {
  series: SeriesName;
  label: string;
  color: string;
  dashed?: boolean;
}

interface TraceChartProps {
  store: SeriesStore;
  traces: Trace[];
  windowMs?: number;
  height?: number;
  /** Fixed y range; otherwise fitted to the data with a minimum span. */
  yRange?: [number, number];
  minSpan?: number;
  /** What the y axis shows, for example "Knee angle (degrees)". */
  yLabel: string;
  /** Draw a zero line (differences, velocity). */
  zero?: boolean;
  refreshMs?: number;
  /** Shown while no trace has a value: what is missing. */
  emptyText: string;
  testID?: string;
}

const PAD = { left: 38, right: 8, top: 8, bottom: 18 };

/** "Nice" tick step for a span (1, 2, 5 x 10^n). */
export function niceStep(span: number, ticks = 4): number {
  if (!(span > 0)) {
    return 1;
  }
  const raw = span / ticks;
  const pow = 10 ** Math.floor(Math.log10(raw));
  const n = raw / pow;
  return (n <= 1 ? 1 : n <= 2 ? 2 : n <= 5 ? 5 : 10) * pow;
}

/** Splits samples into polylines at NaN gaps. */
export function toSegments(
  points: { t: number; v: number }[],
  x: (t: number) => number,
  y: (v: number) => number,
): string[] {
  const out: string[] = [];
  let current: string[] = [];
  points.forEach((p) => {
    if (!Number.isFinite(p.v)) {
      if (current.length > 1) {
        out.push(current.join(' '));
      }
      current = [];
      return;
    }
    current.push(`${x(p.t).toFixed(1)},${y(p.v).toFixed(1)}`);
  });
  if (current.length > 1) {
    out.push(current.join(' '));
  }
  return out;
}

export const TraceChart: React.FC<TraceChartProps> = ({
  store,
  traces,
  windowMs = 10_000,
  height = 180,
  yRange,
  minSpan = 20,
  yLabel,
  zero = false,
  refreshMs = 200,
  emptyText,
  testID,
}) => {
  const [width, setWidth] = useState(0);
  const [now, setNow] = useState(() => Date.now());

  useEffect(() => {
    const timer = setInterval(() => setNow(Date.now()), refreshMs);
    return () => clearInterval(timer);
  }, [refreshMs]);

  const plotW = Math.max(1, width - PAD.left - PAD.right);
  const plotH = Math.max(1, height - PAD.top - PAD.bottom);

  const data = useMemo(() => traces.map((tr) => ({
    trace: tr,
    points: store.get(tr.series).window(now - windowMs, now, Math.max(50, Math.round(plotW))),
  })), [traces, store, now, windowMs, plotW]);

  const [lo, hi] = useMemo(() => {
    if (yRange !== undefined) {
      return yRange;
    }
    let min = Number.POSITIVE_INFINITY;
    let max = Number.NEGATIVE_INFINITY;
    data.forEach(({ points }) => points.forEach((p) => {
      if (Number.isFinite(p.v)) {
        min = Math.min(min, p.v);
        max = Math.max(max, p.v);
      }
    }));
    if (!Number.isFinite(min)) {
      return zero ? [-minSpan / 2, minSpan / 2] : [0, minSpan * 5];
    }
    if (zero) {
      min = Math.min(min, 0);
      max = Math.max(max, 0);
    }
    const span = Math.max(minSpan, max - min);
    const mid = (min + max) / 2;
    // Rounded to a part of a step, so the scale keeps still without wasting half of the chart.
    const step = niceStep(span * 1.1) / 5;
    return [Math.floor((mid - span * 0.55) / step) * step, Math.ceil((mid + span * 0.55) / step) * step];
  }, [data, yRange, minSpan, zero]);

  const empty = data.every(({ points }) => points.every((p) => !Number.isFinite(p.v)));
  const x = (t: number) => PAD.left + ((t - (now - windowMs)) / windowMs) * plotW;
  const y = (v: number) => PAD.top + (1 - (v - lo) / Math.max(1e-9, hi - lo)) * plotH;
  const step = niceStep(hi - lo);
  const ticks: number[] = [];
  for (let v = Math.ceil(lo / step) * step; v <= hi + 1e-9; v += step) {
    ticks.push(Math.round(v * 1000) / 1000);
  }

  const onLayout = (e: LayoutChangeEvent) => setWidth(e.nativeEvent.layout.width);

  return (
    <View testID={testID}>
      <Text style={type.small}>{yLabel}</Text>
      <View onLayout={onLayout} style={{ height }}>
        {width > 0 && (
          <Svg width={width} height={height}>
            {ticks.map((v) => (
              <React.Fragment key={v}>
                <Line x1={PAD.left} x2={width - PAD.right} y1={y(v)} y2={y(v)} stroke={palette.line}
                  strokeWidth={v === 0 && zero ? 1.2 : StyleSheet.hairlineWidth} />
                <SvgText fontFamily={svgFont} x={PAD.left - 6} y={y(v) + 4} fill={palette.faint} fontSize={10} textAnchor="end">
                  {`${v}`}
                </SvgText>
              </React.Fragment>
            ))}
            {[0, 0.5, 1].map((f) => (
              <SvgText fontFamily={svgFont} key={f} x={PAD.left + f * plotW} y={height - 4} fill={palette.faint} fontSize={10}
                textAnchor={f === 0 ? 'start' : f === 1 ? 'end' : 'middle'}>
                {f === 1 ? 'now' : `−${((1 - f) * windowMs / 1000).toFixed(0)} s`}
              </SvgText>
            ))}
            {data.map(({ trace, points }) => toSegments(points, x, y).map((pts, i) => (
              <Polyline
                key={`${trace.series}-${i}`}
                points={pts}
                fill="none"
                stroke={trace.color}
                strokeWidth={trace.dashed ? 1.6 : 2}
                strokeDasharray={trace.dashed ? '5,4' : undefined}
                strokeLinejoin="round"
              />
            )))}
          </Svg>
        )}
        {empty && (
          <View style={styles.empty} pointerEvents="none">
            <Text style={[type.body, styles.emptyText]}>{emptyText}</Text>
          </View>
        )}
      </View>
      <View style={styles.legend}>
        {traces.map((t) => (
          <View key={t.series} style={styles.legendItem}>
            <View style={[styles.swatch, { backgroundColor: t.color }, t.dashed && styles.swatchDashed]} />
            <Text style={type.small}>{t.label}</Text>
          </View>
        ))}
      </View>
    </View>
  );
};

const styles = StyleSheet.create({
  empty: {
    ...StyleSheet.absoluteFill,
    left: PAD.left,
    bottom: PAD.bottom,
    alignItems: 'center',
    justifyContent: 'center',
    padding: space.l,
  },
  emptyText: {
    textAlign: 'center',
  },
  legend: {
    flexDirection: 'row',
    flexWrap: 'wrap',
    alignItems: 'center',
    gap: space.m,
    paddingTop: space.xs,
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
  swatchDashed: {
    width: 10,
  },
});
