/**
 * @file TryView.tsx
 * @brief Copy a movement and get points: the figure to copy, the own figure beside
 *        it, the score out of 10 and one piece of advice (movement/TryRun.ts).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { useEffect, useMemo, useRef, useState } from 'react';
import { StyleSheet, View } from 'react-native';

import { KneeCurve } from '../../components/charts/KneeCurve';
import { Figure3D, Figure3DHandle } from '../../components/figure/Figure3D';
import { SourceBar, useSources } from '../../components/movement/SourceBar';
import { CountdownChoice, CountdownSeconds, Stage } from '../../components/movement/Stage';
import { Button, Row } from '../../components/ui/primitives';
import { Text } from '../../components/ui/Text';
import { MovementKind } from '../../../modules/knee-goniometer';
import type { Movement } from '../../movement/movement';
import { MovementPlayer, personFigure } from '../../movement/MovementPlayer';
import { movementSample } from '../../movement/sample';
import { allowedBand, TryRun } from '../../movement/TryRun';
import { useMotion } from '../../state/MotionContext';
import { palette, space, type } from '../../theme';

const REFRESH_MS = 100;
const NONE = [Number.NaN, Number.NaN];

export const TryView: React.FC<{ movement: Movement }> = ({ movement }) => {
  const { subscribeBody } = useMotion();
  const sources = useSources();
  const [run] = useState(() => new TryRun(movement));
  const [countdown, setCountdown] = useState<CountdownSeconds>('5');
  const [shown, setShown] = useState(() => ({ view: run.view(sources, 0), trace: run.trace }));
  const figure = useRef<Figure3DHandle>(null);
  const band = useMemo(() => allowedBand(movement), [movement]);
  const { view, trace } = shown;
  const { device, camera } = sources;
  const live = device || camera;

  useEffect(() => {
    const player = new MovementPlayer(movement);
    return subscribeBody((update) => {
      const sample = movementSample(update);
      run.addSample(sample, update.t);
      figure.current?.show([
        player.step(update.t, 'Copy this'), personFigure(update, movement, live ? run.knees(sample) : NONE, 'You'),
      ]);
    });
  }, [live, movement, run, subscribeBody]);

  useEffect(() => {
    const refresh = () => {
      const now = Date.now();
      run.update(now);
      const { x, y } = run.trace;
      setShown({ view: run.view({ device, camera }, now), trace: { x: [...x], y: [[...y[0]], [...y[1]]] } });
    };
    refresh();
    const timer = setInterval(refresh, REFRESH_MS);
    return () => clearInterval(timer);
  }, [run, device, camera]);

  const busy = view.state === 'countdown' || view.state === 'running';
  const seconds = movement.durationS * (movement.kind === MovementKind.hold ? 1 : 1.4);
  return (
    <Stage
      figure={<Figure3D ref={figure} style={styles.fill} accessibilityLabel={`The figure to copy, ${movement.name}, and you`} />}
      countdown={view.countdown}
      status={view.status}
      buttons={busy
        ? <Button label={view.state === 'running' ? 'Stop' : 'Cancel'} onPress={() => run.stop()} style={styles.button} testID="try-stop" />
        : (
          <Button label={view.state === 'finished' ? 'Again' : 'Start'} kind="primary" disabled={!live} testID="try-start"
            onPress={() => run.start(Date.now(), Number(countdown))} style={styles.button} />
        )}
    >
      {view.state === 'running' && (
        <View style={styles.progress} accessibilityLabel="How far you are in this repetition">
          <View style={[styles.progressDone, { width: `${Math.round(view.progress * 100)}%` }]} />
        </View>
      )}
      {view.score !== '' && (
        <View style={styles.scoreRow} accessible accessibilityLabel={`Score ${view.score} ${view.caption}`}>
          <Text style={styles.score} testID="try-score">{view.score}</Text>
          <Text style={[type.body, styles.caption]}>{view.caption}</Text>
        </View>
      )}
      {view.advice !== '' && (
        <Text style={view.state === 'ready' ? type.body : styles.advice} testID="try-advice">{view.advice}</Text>
      )}
      {view.parts.length > 0 && (
        <View testID="try-parts">
          {view.parts.map((part) => <Row key={part.name} label={part.name} value={part.points} />)}
        </View>
      )}
      {view.match !== '' && (
        <Text style={[type.label, { color: view.matchBad ? palette.warn : palette.ok }]} testID="try-match">{view.match}</Text>
      )}
      {(view.state === 'running' || view.state === 'finished') && (
        <KneeCurve trace={trace} band={band} range={[0, seconds]} height={130} testID="try-curve" />
      )}
      {!busy && <SourceBar />}
      {!busy && <CountdownChoice value={countdown} onChange={setCountdown} />}
    </Stage>
  );
};

const styles = StyleSheet.create({
  fill: {
    flex: 1,
  },
  button: {
    flex: 1,
    minHeight: 52,
  },
  progress: {
    height: 8,
    borderRadius: 4,
    backgroundColor: palette.line,
    overflow: 'hidden',
  },
  progressDone: {
    height: '100%',
    backgroundColor: palette.accent,
  },
  scoreRow: {
    flexDirection: 'row',
    alignItems: 'center',
    gap: space.m,
  },
  score: {
    fontSize: 76,
    lineHeight: 82,
    fontWeight: 'bold',
    fontVariant: ['tabular-nums'],
    color: palette.text,
  },
  caption: {
    flex: 1,
    color: palette.muted,
  },
  advice: {
    fontSize: 20,
    lineHeight: 26,
    color: palette.text,
  },
});
