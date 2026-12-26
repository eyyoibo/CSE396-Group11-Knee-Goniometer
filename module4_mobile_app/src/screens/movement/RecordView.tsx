/**
 * @file RecordView.tsx
 * @brief Record a new movement: name and kind, countdown, recording, preview
 *        (movement/RecordRun.ts).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { useEffect, useRef, useState } from 'react';
import { StyleSheet, View } from 'react-native';

import {
  MOVEMENT_MAX_HOLD_S, MOVEMENT_MAX_REPETITIONS, MovementKind, MovementLegs, Sample,
} from '../../../modules/knee-goniometer';
import { KneeCurve } from '../../components/charts/KneeCurve';
import { Figure3D, Figure3DHandle } from '../../components/figure/Figure3D';
import { MovementDemo } from '../../components/movement/MovementDemo';
import { SourceBar, useSources } from '../../components/movement/SourceBar';
import { CountdownChoice, CountdownSeconds, Stage } from '../../components/movement/Stage';
import { Button, Field, Notice, Segmented } from '../../components/ui/primitives';
import { Text } from '../../components/ui/Text';
import type { Movement } from '../../movement/movement';
import { personFigure } from '../../movement/MovementPlayer';
import { kindName } from '../../movement/movementText';
import { formProblem, NEW_FORM, RecordForm, RecordRun } from '../../movement/RecordRun';
import { movementSample } from '../../movement/sample';
import { useMotion } from '../../state/MotionContext';
import { space, type } from '../../theme';
import { confirmDanger } from '../../utils/confirm';

const REFRESH_MS = 100;
const CURVE_S = 15;

const KINDS = [MovementKind.auto, MovementKind.cyclic, MovementKind.hold, MovementKind.single]
  .map((kind) => ({ value: String(kind), label: kindName(kind) }));
const LEGS = [
  { value: String(MovementLegs.auto), label: 'The legs that move' },
  { value: String(MovementLegs.both), label: 'Both legs' },
  { value: String(MovementLegs.left), label: 'Left leg' },
  { value: String(MovementLegs.right), label: 'Right leg' },
];

/** Digits only, at most `limit`; empty = 0 = as recorded. */
const wholeNumber = (text: string, limit: number) => Math.min(limit, Number(text.replace(/\D/g, '')) || 0);

export const RecordView: React.FC<{
  movements: readonly Movement[];
  /** Saves a movement; throws with the reason. */
  onSave: (movement: Movement) => Promise<void>;
  /** Whether a recording would be lost. */
  onUnsaved: (unsaved: boolean) => void;
}> = ({ movements, onSave, onUnsaved }) => {
  const { subscribeBody } = useMotion();
  const { device, camera } = useSources();
  const live = device || camera;
  const [run] = useState(() => new RecordRun());
  const [form, setForm] = useState<RecordForm>(NEW_FORM);
  const formNow = useRef(form);
  const [countdown, setCountdown] = useState<CountdownSeconds>('5');
  const [problem, setProblem] = useState<string | null>(null);
  const [saving, setSaving] = useState(false);
  const [shown, setShown] = useState(() => ({ view: run.view({ device, camera }, 0), trace: run.trace, movement: run.movement }));
  const figure = useRef<Figure3DHandle>(null);
  const { view, trace, movement } = shown;
  const { state } = view;

  const change = (next: Partial<RecordForm>) => {
    const all = { ...form, ...next };
    formNow.current = all;
    setForm(all);
    setProblem(null);
    if (Object.keys(next).some((key) => key !== 'name' && key !== 'description')) {
      run.build(all);
    }
  };

  useEffect(() => subscribeBody((update) => {
    const sample = movementSample(update);
    run.addSample(sample, update.t, formNow.current);
    const knees = live ? [sample[Sample.leftKnee], sample[Sample.rightKnee]] : [Number.NaN, Number.NaN];
    figure.current?.show([personFigure(update, null, knees, 'You')]);
  }), [live, run, subscribeBody]);

  useEffect(() => {
    const refresh = () => {
      const now = Date.now();
      run.update(now);
      const { x, y } = run.trace;
      setShown({
        view: run.view({ device, camera }, now), trace: { x: [...x], y: [[...y[0]], [...y[1]]] }, movement: run.movement,
      });
    };
    refresh();
    const timer = setInterval(refresh, REFRESH_MS);
    return () => clearInterval(timer);
  }, [run, device, camera]);

  const unsaved = state === 'recording' || (state === 'preview' && movement !== null);
  useEffect(() => onUnsaved(unsaved), [onUnsaved, unsaved]);

  const start = () => {
    const found = formProblem(form, movements);
    setProblem(found);
    if (found === null) {
      run.start(Date.now(), Number(countdown));
    }
  };

  const save = async () => {
    const found = formProblem(form, movements);
    setProblem(found);
    const named = movement?.withText(form.name, form.description).movement ?? null;
    if (found !== null || named === null) {
      return;
    }
    setSaving(true);
    try {
      await onSave(named);
    } catch (e) {
      setProblem(e instanceof Error ? e.message : String(e));
      setSaving(false);
    }
  };

  const again = () => {
    if (unsaved) {
      confirmDanger('Recording not saved', 'The recorded movement is not saved. Record again and lose it?', 'Record again', () => run.reset());
    } else {
      run.reset();
    }
  };

  const busy = state === 'countdown' || state === 'recording';
  const [from, end] = [Math.max(0, view.seconds - CURVE_S), Math.max(CURVE_S, view.seconds)];

  const texts = (
    <>
      <View style={styles.fields}>
        <Field label="Name" value={form.name} onChangeText={(name) => change({ name })}
          placeholder="Squat with the arms in front" invalid={problem !== null} />
      </View>
      <View style={styles.fields}>
        <Field label="How to do it" value={form.description} onChangeText={(description) => change({ description })} multiline
          placeholder="What somebody else has to know to do it the same way" style={styles.multiline} />
      </View>
    </>
  );
  const choices = (
    <>
      <View style={styles.choice}>
        <Text style={type.label}>Kind</Text>
        <Segmented columns={2} options={KINDS} value={String(form.kind)} onChange={(kind) => change({ kind: Number(kind) })}
          testID="record-kind" />
        <Text style={type.small}>
          Down and up again: a squat. Hold a pose: sitting against a wall. Once from start to end: standing up from a chair.
        </Text>
      </View>
      <View style={styles.choice}>
        <Text style={type.label}>Legs</Text>
        <Segmented columns={2} options={LEGS} value={String(form.legs)} onChange={(legs) => change({ legs: Number(legs) })} />
      </View>
      <View style={styles.fields}>
        <Field label="Repetitions" keyboardType="number-pad" placeholder="as recorded"
          value={form.repetitions === 0 ? '' : String(form.repetitions)}
          onChangeText={(text) => change({ repetitions: wholeNumber(text, MOVEMENT_MAX_REPETITIONS) })} />
        <Field label="Hold for" unit="s" keyboardType="number-pad" placeholder="as recorded"
          value={form.holdS === 0 ? '' : String(form.holdS)}
          onChangeText={(text) => change({ holdS: wholeNumber(text, MOVEMENT_MAX_HOLD_S) })} />
      </View>
    </>
  );

  return (
    <Stage
      figure={busy ? <Figure3D ref={figure} style={styles.fill} accessibilityLabel="You, as a 3D figure" />
        : state === 'preview' && movement !== null ? <MovementDemo movement={movement} title="The recorded movement" /> : null}
      countdown={view.countdown}
      status={view.status}
      buttons={(
        <>
          {state === 'form' && (
            <Button label="Start" kind="primary" disabled={!live} onPress={start} style={styles.button} testID="record-start" />
          )}
          {busy && (
            <Button label={state === 'recording' ? 'Stop' : 'Cancel'} onPress={() => run.stop(form)} style={styles.button}
              testID="record-stop" />
          )}
          {state === 'preview' && (
            <>
              <Button label="Record again" onPress={again} disabled={saving} style={styles.button} testID="record-again" />
              <Button label="Save" kind="primary" disabled={movement === null} busy={saving} onPress={save} style={styles.button}
                testID="record-save" />
            </>
          )}
        </>
      )}
    >
      {view.details.map((text) => <Text key={text} style={busy ? styles.large : type.body}>{text}</Text>)}
      {state === 'recording' && <Text style={type.readoutSmall}>{`${view.seconds.toFixed(0)} s`}</Text>}
      {problem !== null && <Notice tone="warn" text={problem} testID="record-problem" />}
      {state === 'form' && <SourceBar />}
      {!busy && texts}
      {!busy && choices}
      {state === 'form' && <CountdownChoice value={countdown} onChange={setCountdown} />}
      {(state === 'recording' || state === 'preview') && (
        <KneeCurve trace={trace} range={state === 'recording' ? [from, end] : undefined} height={130} testID="record-curve" />
      )}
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
  multiline: {
    minHeight: 72,
    paddingTop: space.s,
    textAlignVertical: 'top',
  },
  choice: {
    gap: space.xs,
  },
  fields: {
    flexDirection: 'row',
    gap: space.m,
  },
  large: {
    ...type.body,
    fontSize: 18,
    lineHeight: 24,
  },
});
