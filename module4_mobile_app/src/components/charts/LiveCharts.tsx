/**
 * @file LiveCharts.tsx
 * @brief The charts of a running measurement; "Large" shows one of them over the whole screen.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { useEffect, useState } from 'react';
import { StyleSheet, useWindowDimensions, View } from 'react-native';

import { useMotion } from '../../state/MotionContext';
import { useTelemetry } from '../../state/TelemetryContext';
import { palette, space } from '../../theme';
import { FullScreen } from '../ui/FullScreen';
import { Button, Panel, Segmented } from '../ui/primitives';
import { BlandAltmanPlot } from './BlandAltmanPlot';
import { Trace, TraceChart } from './TraceChart';

/** The charts of the desktop program, with the same names, colours and units. */
type TraceKind = 'angles' | 'difference' | 'ankle' | 'counts' | 'speed';
type ChartKind = TraceKind | 'agreement';

const CHARTS: Record<TraceKind, { traces: Trace[]; yLabel: string; zero?: boolean; minSpan: number }> = {
  angles: {
    traces: [
      { series: 'leftAngle', label: 'Left', color: palette.left },
      { series: 'rightAngle', label: 'Right', color: palette.right },
      { series: 'cameraAngle', label: 'Camera', color: palette.camera, dashed: true },
    ],
    yLabel: 'Knee angle (degrees)',
    minSpan: 30,
  },
  difference: {
    traces: [{ series: 'difference', label: 'Camera', color: palette.camera }],
    yLabel: 'Camera minus encoder (degrees)',
    zero: true,
    minSpan: 8,
  },
  ankle: {
    traces: [{ series: 'cameraAnkle', label: 'Camera', color: palette.camera }],
    yLabel: 'Ankle (degrees): + toes up, − toes down',
    minSpan: 20,
  },
  counts: {
    traces: [
      { series: 'leftCount', label: 'Left', color: palette.left },
      { series: 'rightCount', label: 'Right', color: palette.right },
    ],
    yLabel: 'Counts',
    minSpan: 200,
  },
  speed: {
    traces: [
      { series: 'leftVelocity', label: 'Left', color: palette.left },
      { series: 'rightVelocity', label: 'Right', color: palette.right },
    ],
    yLabel: 'Counts per packet',
    minSpan: 20,
  },
};

const PAIRS_MS = 1000;

/** The agreement goes over all pairs, so it is drawn only once a second. */
const LiveAgreement: React.FC<{ height: number }> = ({ height }) => {
  const { sessionPairs } = useMotion();
  const [pairs, setPairs] = useState(sessionPairs);
  useEffect(() => {
    const timer = setInterval(() => setPairs(sessionPairs()), PAIRS_MS);
    return () => clearInterval(timer);
  }, [sessionPairs]);
  return <BlandAltmanPlot encoder={pairs.encoder} camera={pairs.camera} height={height} testID="live-agreement" />;
};

const OPTIONS: { value: ChartKind; label: string }[] = [
  { value: 'angles', label: 'Angles' },
  { value: 'difference', label: 'Difference' },
  { value: 'ankle', label: 'Ankle' },
  { value: 'counts', label: 'Counts' },
  { value: 'speed', label: 'Speed' },
  { value: 'agreement', label: 'Bland-Altman' },
];

const HEIGHT = 260;
/** Axis title and legend above and below a chart. */
const TEXT_HEIGHT = 48;

/** `active`: the page is on the screen; otherwise nothing is drawn. */
export const LiveCharts: React.FC<{ active: boolean }> = ({ active }) => {
  const { series, connectionState, isStreaming } = useTelemetry();
  const { source } = useMotion();
  const { width, height } = useWindowDimensions();
  const [chart, setChart] = useState<ChartKind>('angles');
  const [large, setLarge] = useState(false);
  const [room, setRoom] = useState(0);

  const board = connectionState !== 'CONNECTED' ? 'connect the board or the simulator' : isStreaming ? null : 'press Start';
  const camera = source === 'off' ? 'start the camera on the Camera page' : null;
  const missing = { angles: [board], counts: [board], speed: [board], ankle: [camera], difference: [board, camera], agreement: [] }[chart]
    .filter((text) => text !== null).join(' and ');
  const emptyText = missing === '' ? 'No values yet.' : `No values yet: ${missing}.`;

  const tabs = <Segmented<ChartKind> columns={large && width > height ? 6 : 3} value={chart} onChange={setChart} options={OPTIONS} />;
  const draw = (size: number) => (chart === 'agreement'
    ? <LiveAgreement height={size} />
    : <TraceChart key={chart} store={series} {...CHARTS[chart]} height={size} emptyText={emptyText} testID="live-chart" />);

  return (
    <Panel title="Charts" aside={<Button label="Large" kind="quiet" onPress={() => setLarge(true)} testID="chart-large" />}>
      {!large && tabs}
      <View style={styles.chart}>{active && !large && draw(HEIGHT)}</View>
      {large && (
        <FullScreen title="Charts" onClose={() => setLarge(false)} testID="chart-page">
          <View style={styles.page}>
            {tabs}
            <View style={styles.room} onLayout={(e) => setRoom(e.nativeEvent.layout.height)} testID="chart-room">
              {active && room > TEXT_HEIGHT && draw(room - TEXT_HEIGHT)}
            </View>
          </View>
        </FullScreen>
      )}
    </Panel>
  );
};

const styles = StyleSheet.create({
  chart: {
    marginTop: space.m,
  },
  page: {
    flex: 1,
    padding: space.m,
    gap: space.m,
  },
  room: {
    flex: 1,
    overflow: 'hidden',
  },
});
