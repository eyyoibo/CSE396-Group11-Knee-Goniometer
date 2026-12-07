/**
 * @file MotionScreen.tsx
 * @brief Camera, 2D / 3D simulation and the encoder-camera comparison.
 *
 * The camera picture (with the MediaPipe HUD), the 2D figure and the 3D
 * character all move from the same pose: every landmark follows the camera,
 * the knee angle is measured. Below them, Module 2's comparison panel:
 * current encoder and camera angle of the measured leg, MAE / RMSE / bias
 * over the last 5 s, session Bland-Altman bias and limits of agreement,
 * the peak discrepancy at maximum flexion and the ankle angle.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { useState } from 'react';
import { ScrollView, StyleSheet, Text, useWindowDimensions, View } from 'react-native';

import { CameraView } from '../components/camera/CameraView';
import { BlandAltmanPlot } from '../components/charts/BlandAltmanPlot';
import { Model3DView } from '../components/sim/Model3DView';
import { StickFigure2D } from '../components/sim/StickFigure2D';
import { Button, Notice, Panel, Segmented, Stat, ToggleRow } from '../components/ui/primitives';
import { errorGrade } from '../comparison/agreement';
import { SMOOTHING_LABELS, Smoothing } from '../pose/filters';
import { LATENCY_MAX_MS } from '../settings/settings';
import { CameraSource, useMotion } from '../state/MotionContext';
import { useTelemetry } from '../state/TelemetryContext';
import { palette, space, type } from '../theme';

const STATE_TEXT = { idle: 'Waiting for the camera page', loading: 'Starting', ready: '', error: 'Stopped by an error', stopped: 'Stopped' } as const;

const GRADE_COLOR = { good: palette.ok, fair: palette.warn, poor: palette.bad, none: palette.muted } as const;

const deg = (v: number, signed = false, digits = 1) => {
  if (!Number.isFinite(v)) {
    return '—';
  }
  const s = `${Math.abs(v).toFixed(digits)}°`;
  if (!signed) {
    return v < 0 ? `−${s}` : s;
  }
  return `${v >= 0 ? '+' : '−'}${s}`;
};

export const MotionScreen: React.FC<{ active: boolean }> = ({ active }) => {
  const { source, setSource, snapshot, camera, updateCamera, resetComparison, sessionPairs, status } = useMotion();
  const { connectionState, isStreaming, client, setManualKnee } = useTelemetry();
  const { width } = useWindowDimensions();
  const [simView, setSimView] = useState<'2d' | '3d'>('3d');
  const [showPlot, setShowPlot] = useState(false);
  const [showOptions, setShowOptions] = useState(false);

  const stageHeight = Math.round(Math.min(420, (width - 2 * space.l) * 0.75));
  const { latest, window: win, session } = snapshot;
  const cameraAngle = latest?.kneeSmooth ?? Number.NaN;
  const diff = snapshot.pairedDiff;
  const connected = connectionState === 'CONNECTED';
  const pairs = showPlot ? sessionPairs() : null;

  return (
    <ScrollView contentContainerStyle={styles.content}>
      <Segmented<CameraSource>
        testID="camera-source"
        value={source}
        onChange={setSource}
        options={[
          { value: 'off', label: 'Off' },
          { value: 'phone', label: 'Phone camera', icon: 'camera' },
          { value: 'simulated', label: 'Simulated' },
        ]}
      />
      {source !== 'off' && !(connected && isStreaming) && (
        <Notice tone="info" text="Start the encoder stream on the Live tab to compare the camera with the encoders." />
      )}

      <Panel flush style={styles.stage}>
        {active ? <CameraView height={stageHeight} /> : <View style={{ height: stageHeight }} />}
        {source !== 'off' && (
          <View style={styles.stageFooter}>
            <Text style={type.small} testID="stage-footer">
              {status.state === 'ready'
                ? `${snapshot.fps.toFixed(0)} fps${Number.isFinite(snapshot.inferenceMs) ? `, pose ${snapshot.inferenceMs.toFixed(0)} ms` : ''}`
                  + `${latest !== null ? `, ${latest.side} leg, visibility ${(latest.visibility * 100).toFixed(0)}%` : ''}`
                : STATE_TEXT[status.state]}
            </Text>
            {source === 'simulated' && <Text style={type.small}>{status.message}</Text>}
          </View>
        )}
      </Panel>

      <Panel
        flush
        title="Simulation"
        aside={(
          <View style={styles.simSwitch}>
            <Segmented<'2d' | '3d'>
              value={simView}
              onChange={setSimView}
              options={[{ value: '2d', label: '2D', icon: 'figure' }, { value: '3d', label: '3D', icon: 'cube' }]}
            />
          </View>
        )}
      >
        {active && simView === '2d' && (
          <StickFigure2D height={stageHeight} onDragKnee={connected && client.supportsManualKnee ? setManualKnee : undefined} />
        )}
        {active && simView === '3d' && <Model3DView height={stageHeight} testID="sim-3d" />}
        {!active && <View style={{ height: stageHeight }} />}
      </Panel>

      <Panel title="Encoder and camera" aside={<Button label="Reset" kind="quiet" icon="refresh" onPress={resetComparison} />}>
        <View style={styles.compareRow} testID="compare-now">
          <Stat label={`Encoder ${latest?.side ?? ''}`.trim()} value={deg(snapshot.encoderNow)}
            color={latest?.side === 'right' ? palette.right : palette.left} />
          <Stat label="Camera" value={deg(cameraAngle)} color={palette.camera} />
          <Stat label="Difference" value={deg(diff, true)} color={GRADE_COLOR[errorGrade(diff)]} />
          <Stat label="Ankle" value={deg(latest?.ankle ?? Number.NaN, true, 0)} />
        </View>
        <Text style={type.small}>Difference: camera minus encoder at the same instant, latency compensated.</Text>
        <Text style={[type.label, styles.subhead]}>Last 5 seconds</Text>
        <View style={styles.compareRow} testID="compare-window">
          <Stat label="MAE" value={deg(win.mae)} color={GRADE_COLOR[errorGrade(win.mae)]} />
          <Stat label="RMSE" value={deg(win.rmse)} color={GRADE_COLOR[errorGrade(win.rmse)]} />
          <Stat label="Bias" value={deg(win.bias, true)} color={GRADE_COLOR[errorGrade(win.bias)]} />
          <Stat label="Valid pairs" value={win.n === 0 ? '—' : `${(win.validFraction * 100).toFixed(0)}%`} />
        </View>
        <Text style={[type.label, styles.subhead]}>{`Session, ${session.n} pairs`}</Text>
        <View style={styles.compareRow} testID="compare-session">
          <Stat label="Bias" value={deg(session.bias, true, 2)} />
          <Stat label="95% limits" value={session.n > 1 ? `${deg(session.lowerLoa, true)} … ${deg(session.upperLoa, true)}` : '—'} />
          <Stat label="RMSE" value={deg(session.rmse, false, 2)} />
        </View>
        <View style={styles.compareRow}>
          <Stat label="Peak flexion" value={deg(session.peakFlexion)} />
          <Stat label="Difference at peak" value={deg(session.discrepancy, true)} color={GRADE_COLOR[errorGrade(session.discrepancy)]} />
        </View>
        <Text style={[type.small, styles.subhead]}>
          Green under 3°, amber 3–6°, red over 6°. Metrics use the
          {camera.metricsOn === 'raw' ? ' raw camera angle.' : ' smoothed camera angle (raise the latency by about 100 ms).'}
        </Text>
        <Button label={showPlot ? 'Hide Bland–Altman plot' : 'Show Bland–Altman plot'} onPress={() => setShowPlot((v) => !v)}
          style={styles.plotButton} />
        {pairs !== null && <BlandAltmanPlot encoder={pairs.encoder} camera={pairs.camera} testID="bland-altman" />}
      </Panel>

      <Panel title="Camera options" aside={(
        <Button label={showOptions ? 'Hide' : 'Show'} kind="quiet" onPress={() => setShowOptions((v) => !v)} />
      )}>
        {showOptions ? (
          <View style={styles.options}>
            <Text style={type.label}>Measured leg</Text>
            <Segmented
              value={camera.legMode}
              onChange={(legMode) => updateCamera({ legMode })}
              options={[{ value: 'auto', label: 'Auto' }, { value: 'left', label: 'Left' }, { value: 'right', label: 'Right' }]}
            />
            <Text style={type.small}>Auto measures the leg facing the camera and only switches after the other leg is clearly more visible for 15 frames.</Text>
            <Text style={type.label}>Smoothing</Text>
            <Segmented<Smoothing>
              value={camera.smoothing}
              onChange={(smoothing) => updateCamera({ smoothing })}
              options={(Object.keys(SMOOTHING_LABELS) as Smoothing[]).map((s) => ({ value: s, label: SMOOTHING_LABELS[s].split(' ')[0] }))}
            />
            <Text style={type.small}>{`${SMOOTHING_LABELS[camera.smoothing]}: a 5-frame median, then a low-pass filter.`}</Text>
            <Text style={type.label}>{`Latency compensation: ${camera.latencyMs} ms`}</Text>
            <View style={styles.stepper}>
              {[-20, -5, 5, 20].map((d) => (
                <Button key={d} label={`${d > 0 ? '+' : '−'}${Math.abs(d)}`} kind="secondary" style={styles.stepButton}
                  onPress={() => updateCamera({ latencyMs: Math.max(0, Math.min(LATENCY_MAX_MS, camera.latencyMs + d)) })} />
              ))}
            </View>
            <Text style={type.small}>Set it to the value with the lowest RMSE during a smooth movement (about 40 ms for the simulator).</Text>
            <Text style={type.label}>Metrics on</Text>
            <Segmented
              value={camera.metricsOn}
              onChange={(metricsOn) => updateCamera({ metricsOn })}
              options={[{ value: 'raw', label: 'Raw angle' }, { value: 'smoothed', label: 'Smoothed angle' }]}
            />
            <Text style={type.label}>Phone camera</Text>
            <Segmented
              value={camera.facing}
              onChange={(facing) => updateCamera({ facing })}
              options={[{ value: 'environment', label: 'Back' }, { value: 'user', label: 'Front' }]}
            />
            <Segmented
              value={camera.model}
              onChange={(model) => updateCamera({ model })}
              options={[{ value: 'lite', label: 'Lite model (faster)' }, { value: 'full', label: 'Full model' }]}
            />
            <ToggleRow
              label="Knees from the encoders"
              hint="The 2D and 3D figures bend their knees by the encoder angle while the body follows the camera."
              value={camera.kneesFromEncoder}
              onChange={(kneesFromEncoder) => updateCamera({ kneesFromEncoder })}
            />
          </View>
        ) : (
          <Text style={type.small}>
            {`${camera.legMode === 'auto' ? 'Auto leg' : `${camera.legMode} leg`}, ${SMOOTHING_LABELS[camera.smoothing].toLowerCase()} smoothing, `
              + `${camera.latencyMs} ms latency, ${camera.facing === 'user' ? 'front' : 'back'} camera, ${camera.model} model`}
          </Text>
        )}
      </Panel>
    </ScrollView>
  );
};

const styles = StyleSheet.create({
  content: {
    padding: space.l,
    paddingBottom: space.xxl,
    gap: space.m,
  },
  stage: {
    marginBottom: 0,
  },
  stageFooter: {
    paddingHorizontal: space.m,
    paddingVertical: space.s,
    borderTopWidth: StyleSheet.hairlineWidth,
    borderTopColor: palette.line,
  },
  simSwitch: {
    width: 150,
  },
  compareRow: {
    flexDirection: 'row',
    flexWrap: 'wrap',
    gap: space.l,
    marginBottom: space.s,
  },
  subhead: {
    marginTop: space.s,
    marginBottom: space.xs,
  },
  plotButton: {
    marginTop: space.m,
    marginBottom: space.s,
  },
  options: {
    gap: space.s,
  },
  stepper: {
    flexDirection: 'row',
    gap: space.s,
  },
  stepButton: {
    flex: 1,
    paddingHorizontal: 0,
  },
});
