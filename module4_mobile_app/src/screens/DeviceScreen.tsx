/**
 * @file DeviceScreen.tsx
 * @brief Connection, live device settings (R / F / G / D / C) and link health.
 *
 * The settings panel is Module 2's "Device settings": the values that used to
 * be #defines in config.h are tried on the running firmware without a
 * reflash. Nothing is stored on the ESP32; a power cycle returns to the
 * config.h defaults, so values that prove right belong back in that file.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { useState } from 'react';
import { ScrollView, StyleSheet, View } from 'react-native';

import { Button, Field, Notice, Panel, Row, Segmented, ToggleRow } from '../components/ui/primitives';
import { Text } from '../components/ui/Text';
import {
  DEFAULT_DEVICE_SETTINGS,
  DeviceSettings,
  Direction,
  FILTER_MAX_NS,
  RATE_MAX_HZ,
  RATE_MIN_HZ,
  RATIO_MAX,
  RATIO_MIN,
  validateSettings,
} from '../protocol/deviceCommands';
import { useTelemetry } from '../state/TelemetryContext';
import { palette, space, type } from '../theme';
import { BoardRecordingsPanel } from './device/BoardRecordingsPanel';
import { ConnectionPanel } from './device/ConnectionPanel';

interface Draft {
  rateHz: string;
  filterNs: string;
  ratio: string;
  leftDirection: Direction;
  rightDirection: Direction;
  clamp: boolean;
}

const toDraft = (s: DeviceSettings): Draft => ({
  rateHz: String(s.rateHz),
  filterNs: String(s.filterNs),
  ratio: String(s.ratio),
  leftDirection: s.leftDirection,
  rightDirection: s.rightDirection,
  clamp: s.clamp,
});

/** Parses the form; text that is not a number becomes NaN and fails validation. */
export function parseDraft(d: Draft): DeviceSettings {
  const num = (t: string) => (t.trim() === '' ? Number.NaN : Number(t.replace(',', '.')));
  return {
    rateHz: num(d.rateHz),
    filterNs: num(d.filterNs),
    ratio: num(d.ratio),
    leftDirection: d.leftDirection,
    rightDirection: d.rightDirection,
    clamp: d.clamp,
  };
}

const DeviceSettingsPanel: React.FC = () => {
  const { settings, updateSettings, deviceSettings, applyDeviceSettings, connectionState, isRecording, isZeroing } = useTelemetry();
  /** What the user typed; null follows the stored values (they load after the first render). */
  const [edits, setEdits] = useState<Draft | null>(null);
  const [busy, setBusy] = useState(false);
  const [result, setResult] = useState<{ ok: boolean; text: string } | null>(null);
  const connected = connectionState === 'CONNECTED';
  const draft = edits ?? toDraft(settings.device);

  const parsed = parseDraft(draft);
  const problem = validateSettings(parsed);
  const set = (patch: Partial<Draft>) => {
    setEdits((prev) => ({ ...(prev ?? toDraft(settings.device)), ...patch }));
    setResult(null);
  };

  const apply = async () => {
    if (problem !== null) {
      return;
    }
    setBusy(true);
    try {
      await applyDeviceSettings(parsed);
      updateSettings({ device: parsed });
      setEdits(null);
      setResult({
        ok: true,
        text: `Applied: ${parsed.rateHz} Hz, filter ${parsed.filterNs} ns, ratio ${parsed.ratio}. The app sends them again after every connection. Stand with both knees straight and press Zero.`,
      });
    } catch (e) {
      setResult({ ok: false, text: e instanceof Error ? e.message : String(e) });
    } finally {
      setBusy(false);
    }
  };

  const changedFilter = parsed.filterNs !== deviceSettings.filterNs;

  return (
    <Panel title="Device settings">
      <View style={styles.fields}>
        <Field label="Stream rate" unit="Hz" keyboardType="number-pad" value={draft.rateHz}
          invalid={!Number.isInteger(parsed.rateHz) || parsed.rateHz < RATE_MIN_HZ || parsed.rateHz > RATE_MAX_HZ}
          onChangeText={(rateHz) => set({ rateHz })} />
        <Field label="Glitch filter" unit="ns" keyboardType="number-pad" value={draft.filterNs}
          invalid={!Number.isInteger(parsed.filterNs) || parsed.filterNs < 0 || parsed.filterNs > FILTER_MAX_NS}
          onChangeText={(filterNs) => set({ filterNs })} />
        <Field label="Brace ratio" keyboardType="decimal-pad" value={draft.ratio}
          invalid={!(parsed.ratio >= RATIO_MIN && parsed.ratio <= RATIO_MAX)}
          onChangeText={(ratio) => set({ ratio })} />
      </View>
      <Text style={[type.small, styles.help]}>
        {`Rate ${RATE_MIN_HZ}–${RATE_MAX_HZ} Hz. Filter 0–${FILTER_MAX_NS} ns, 0 turns it off. Ratio ${RATIO_MIN}–${RATIO_MAX}: knee angle per encoder turn, 1 for a hinge, 2 for a geared brace.`}
      </Text>
      <View style={styles.directions}>
        {(['leftDirection', 'rightDirection'] as const).map((key) => (
          <View key={key} style={styles.direction}>
            <Text style={[type.label, { color: key === 'leftDirection' ? palette.left : palette.right }]}>
              {key === 'leftDirection' ? 'Left direction' : 'Right direction'}
            </Text>
            <Segmented<'1' | '-1'>
              value={String(draft[key]) as '1' | '-1'}
              onChange={(v) => set({ [key]: Number(v) as Direction } as Partial<Draft>)}
              options={[{ value: '1', label: '+1' }, { value: '-1', label: '−1' }]}
            />
          </View>
        ))}
      </View>
      <ToggleRow label="Clamp angle to 0–180°" value={draft.clamp} onChange={(clamp) => set({ clamp })} />
      {problem !== null && <Text style={[type.small, styles.problem]}>{problem}</Text>}
      {changedFilter && problem === null && (
        <Text style={type.small}>Changing the glitch filter restarts the counters, so the angle can jump. Zero again afterwards.</Text>
      )}
      <View style={styles.actions}>
        <Button label="Defaults" kind="secondary" onPress={() => set(toDraft(DEFAULT_DEVICE_SETTINGS))} style={styles.flex} />
        <Button label="Apply to device" kind="primary" onPress={apply} busy={busy}
          disabled={!connected || problem !== null || isRecording || isZeroing} style={styles.flex2} testID="apply-settings" />
      </View>
      {!connected && <Text style={[type.small, styles.help]}>Connect first; the values are sent to the running firmware.</Text>}
      {isRecording && <Text style={[type.small, styles.help]}>Not while recording: the angles would change in the middle of the file.</Text>}
      {result !== null && (
        <View style={styles.result}>
          <Notice tone={result.ok ? 'ok' : 'bad'} text={result.text} testID="apply-result" />
        </View>
      )}
      <Text style={[type.small, styles.help]}>
        {`Device now: ${deviceSettings.rateHz} Hz, filter ${deviceSettings.filterNs} ns, ratio ${deviceSettings.ratio}, `
          + `L ${deviceSettings.leftDirection > 0 ? '+1' : '−1'} R ${deviceSettings.rightDirection > 0 ? '+1' : '−1'}, clamp ${deviceSettings.clamp ? 'on' : 'off'}`}
      </Text>
    </Panel>
  );
};

const fmt = (v: number, digits = 0, suffix = '') => (Number.isFinite(v) ? `${v.toFixed(digits)}${suffix}` : '—');

const LinkHealthPanel: React.FC = () => {
  const { metrics, deviceSettings, connectionState } = useTelemetry();
  const { link } = metrics;
  const expectedDt = 1000 / deviceSettings.rateHz;
  const dtOk = Number.isFinite(link.deviceDtMeanMs) && Math.abs(link.deviceDtMeanMs - expectedDt) < 1.5;
  const loss = link.lossPercent;
  return (
    <Panel title="Link health">
      <Row label="Packet rate" value={`${fmt(link.rateHz, 1)} of ${deviceSettings.rateHz} Hz`} testID="health-rate" />
      <Row label="Received" value={fmt(link.received)} />
      <Row label="Lost" value={`${fmt(link.lost)} (${fmt(loss, 2, ' %')})`} color={loss < 1 ? palette.text : loss < 5 ? palette.warn : palette.bad} />
      <Row label="CRC errors" value={fmt(metrics.crcErrors)} color={metrics.crcErrors > 0 ? palette.warn : palette.text} />
      <Row label="Bytes skipped" value={fmt(metrics.discardedBytes)} />
      <Row label="Device restarts" value={fmt(link.restarts)} color={link.restarts > 0 ? palette.warn : palette.text} />
      <Row label="Device Δt" value={`${fmt(link.deviceDtMeanMs, 1)} ms mean, ${fmt(link.deviceDtMaxMs, 0)} max`}
        color={Number.isFinite(link.deviceDtMeanMs) ? (dtOk ? palette.ok : palette.warn) : palette.text} />
      <Row label="Last packet" value={connectionState === 'CONNECTED' && Number.isFinite(link.ageS) ? `${fmt(link.ageS, 1)} s ago` : '—'} />
      <Text style={[type.small, styles.help]}>
        {`Bench target: rate ≈ ${deviceSettings.rateHz} Hz, Δt ≈ ${expectedDt.toFixed(0)} ms, no loss, no CRC errors, no restarts.`}
      </Text>
    </Panel>
  );
};

export const DeviceScreen: React.FC = () => (
  <ScrollView contentContainerStyle={styles.content}>
    <ConnectionPanel />
    <BoardRecordingsPanel />
    <DeviceSettingsPanel />
    <LinkHealthPanel />
  </ScrollView>
);

const styles = StyleSheet.create({
  content: {
    padding: space.l,
    paddingBottom: space.xxl,
  },
  fields: {
    flexDirection: 'row',
    gap: space.s,
  },
  help: {
    marginTop: space.s,
  },
  directions: {
    flexDirection: 'row',
    gap: space.m,
    marginTop: space.m,
    marginBottom: space.s,
  },
  direction: {
    flex: 1,
    gap: space.xs,
  },
  problem: {
    color: palette.bad,
    marginTop: space.xs,
  },
  actions: {
    flexDirection: 'row',
    gap: space.s,
    marginTop: space.m,
  },
  result: {
    marginTop: space.m,
  },
  flex: {
    flex: 1,
  },
  flex2: {
    flex: 2,
  },
});
