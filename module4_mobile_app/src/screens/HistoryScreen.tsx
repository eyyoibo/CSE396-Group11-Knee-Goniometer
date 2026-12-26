/**
 * @file HistoryScreen.tsx
 * @brief Saved sessions: list, detail (chart, statistics, camera agreement),
 *        export and delete.
 *
 * A session is recorded from Start until Save or a disconnect. Each one is
 * stored as a CSV file with the same columns as the desktop logger, camera
 * columns included; Export offers it, a text report and an Excel workbook.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { useEffect, useMemo, useState } from 'react';
import { ActivityIndicator, Pressable, ScrollView, StyleSheet, View } from 'react-native';

import { BlandAltmanPlot } from '../components/charts/BlandAltmanPlot';
import { ProgressChart } from '../components/charts/ProgressChart';
import { ExportSheet } from '../components/ExportSheet';
import { displayedLegSummary } from '../components/legGeometry';
import { SessionChart } from '../components/SessionChart';
import { Button, Notice, Panel, Segmented, Stat } from '../components/ui/primitives';
import { Text } from '../components/ui/Text';
import { errorGrade } from '../comparison/agreement';
import { recordedPairs } from '../recording/sessionStats';
import { LegSummary, SessionSample, SessionSummary } from '../recording/types';
import { usePeople } from '../state/PeopleContext';
import { useTelemetry } from '../state/TelemetryContext';
import { palette, radius, space, type } from '../theme';
import { confirmDanger } from '../utils/confirm';
import { formatAngle, formatDateTime, formatDuration } from '../utils/format';

function errorMessage(error: unknown): string {
  return error instanceof Error ? error.message : String(error);
}

const GRADE_COLOR = { good: palette.ok, fair: palette.warn, poor: palette.bad, none: palette.muted } as const;

const sourceLabel = (s: SessionSummary) => (s.sourceKind === 'mock' ? 'Simulator' : s.deviceName ?? 'Bluetooth');

const labels = (s: SessionSummary) => [s.subject, s.task].filter((v): v is string => typeof v === 'string' && v !== '');

const signed = (v: number, digits = 1) => (Number.isFinite(v) ? `${v >= 0 ? '+' : '−'}${Math.abs(v).toFixed(digits)}°` : '—');
const plain = (v: number, digits = 1) => (Number.isFinite(v) ? `${v.toFixed(digits)}°` : '—');

export const HistoryScreen: React.FC = () => {
  const { sessionStore, historyVersion, notifyHistoryChanged, settings } = useTelemetry();
  const deg = (value: number | undefined) => formatAngle(value ?? Number.NaN, settings.angleUnit);
  const shownLeg = (leg: LegSummary | null | undefined) => (leg == null ? undefined : displayedLegSummary(leg));
  const [sessions, setSessions] = useState<SessionSummary[] | null>(null);
  const [selected, setSelected] = useState<SessionSummary | null>(null);
  const [samples, setSamples] = useState<SessionSample[] | null>(null);
  const [error, setError] = useState<string | null>(null);
  const [exporting, setExporting] = useState(false);
  const { person } = usePeople();
  const [onlyPerson, setOnlyPerson] = useState(false);

  useEffect(() => {
    let active = true;
    sessionStore
      .list()
      .then((list) => active && setSessions(list))
      .catch((e) => active && setError(errorMessage(e)));
    return () => {
      active = false;
    };
  }, [sessionStore, historyVersion]);

  useEffect(() => {
    if (selected === null) {
      return undefined;
    }
    let active = true;
    sessionStore
      .loadSamples(selected.id)
      .then((loaded) => active && setSamples(loaded))
      .catch((e) => active && setError(errorMessage(e)));
    return () => {
      active = false;
    };
  }, [selected, sessionStore]);

  const pairs = useMemo(() => (samples === null ? null : recordedPairs(samples)), [samples]);

  const open = (session: SessionSummary) => {
    setError(null);
    setSamples(null);
    setSelected(session);
  };

  const confirmDelete = (session: SessionSummary) => {
    confirmDanger('Delete session?', `${session.fileName} will be removed from this phone.`, 'Delete', async () => {
      try {
        await sessionStore.remove(session.id);
        setSelected(null);
        notifyHistoryChanged();
      } catch (e) {
        setError(errorMessage(e));
      }
    });
  };

  /* ------------------------------ Detail view ----------------------------- */
  if (selected !== null) {
    const leftLeg = shownLeg(selected.left);
    const rightLeg = shownLeg(selected.right);
    const cam = selected.camera ?? null;
    const legRow = (title: string, pick: (leg: LegSummary) => number) => (
      <View style={styles.tableRow} key={title}>
        <Text style={[type.label, styles.rowTitle]}>{title}</Text>
        <Text style={[type.value, styles.cell]}>{deg(leftLeg ? pick(leftLeg) : undefined)}</Text>
        <Text style={[type.value, styles.cell]}>{deg(rightLeg ? pick(rightLeg) : undefined)}</Text>
      </View>
    );
    return (
      <ScrollView contentContainerStyle={styles.content}>
        <Pressable onPress={() => setSelected(null)} accessibilityRole="button" style={styles.back} hitSlop={8}>
          <Text style={[type.body, styles.backText]}>‹ Sessions</Text>
        </Pressable>
        <Text style={type.title}>{formatDateTime(selected.startedAt)}</Text>
        <Text style={[type.small, styles.subtitle]}>
          {[sourceLabel(selected), ...labels(selected), selected.fileName].join(', ')}
        </Text>

        <Panel title="Knee angle">
          {samples === null ? <ActivityIndicator color={palette.accent} /> : <SessionChart samples={samples} />}
        </Panel>

        <Panel title="Range">
          <View style={styles.tableRow}>
            <Text style={[type.label, styles.rowTitle]} />
            <Text style={[type.label, styles.cell, { color: palette.left }]}>Left</Text>
            <Text style={[type.label, styles.cell, { color: palette.right }]}>Right</Text>
          </View>
          {legRow('Min', (l) => l.min)}
          {legRow('Peak', (l) => l.max)}
          {legRow('Mean', (l) => l.mean)}
          {legRow('Range of motion', (l) => l.rom)}
          <Text style={[type.small, styles.meta]}>
            {`${formatDuration(selected.durationMs)} streaming, ${selected.sampleCount} samples, ${selected.lostPackets} lost packets`}
          </Text>
          {selected.truncated && (
            <Notice tone="warn" text="The recording reached the 1 hour limit and was cut off." />
          )}
        </Panel>

        {cam !== null && cam.n > 0 && (
          <Panel title="Encoder and camera">
            <View style={styles.statRow} testID="history-agreement">
              <Stat label="Bias" value={signed(cam.bias, 2)} color={GRADE_COLOR[errorGrade(cam.bias)]} />
              <Stat label="RMSE" value={plain(cam.rmse, 2)} color={GRADE_COLOR[errorGrade(cam.rmse)]} />
              <Stat label="MAE" value={plain(cam.mae, 2)} color={GRADE_COLOR[errorGrade(cam.mae)]} />
            </View>
            <View style={styles.statRow}>
              <Stat label="95% limits" value={cam.n > 1 ? `${signed(cam.lowerLoa)} … ${signed(cam.upperLoa)}` : '—'} />
              <Stat label="Peak flexion" value={plain(cam.peakFlexion)} />
              <Stat label="Difference at peak" value={signed(cam.peakDiscrepancy)} />
            </View>
            <Text style={[type.small, styles.meta]}>
              {`${cam.n} latency-compensated pairs. The plot below uses the recorded CSV rows.`}
            </Text>
            {pairs !== null && <BlandAltmanPlot encoder={pairs.encoder} camera={pairs.camera} testID="history-bland-altman" />}
          </Panel>
        )}

        {error !== null && <Notice tone="bad" text={error} />}

        <Button label="Export" kind="primary" onPress={() => setExporting(true)} testID="export" />
        <Button label="Delete session" kind="danger" onPress={() => confirmDelete(selected)} style={styles.delete} />
        {exporting && <ExportSheet session={selected} onClose={() => setExporting(false)} />}
      </ScrollView>
    );
  }

  /* ------------------------------- List view ------------------------------ */
  const ofPerson = person !== null && onlyPerson;
  const shown = ofPerson ? sessions?.filter((s) => s.profileId === person.id) : sessions;
  return (
    <ScrollView contentContainerStyle={styles.content}>
      {error !== null && <Notice tone="bad" text={error} />}
      {person !== null && sessions !== null && sessions.length > 0 && (
        <View style={styles.filter}>
          <Segmented value={onlyPerson ? 'person' : 'all'} onChange={(value) => setOnlyPerson(value === 'person')} testID="history-filter"
            options={[{ value: 'all', label: 'All recordings' }, { value: 'person', label: person.code }]} />
        </View>
      )}
      {ofPerson && shown != null && (
        <Panel title="Progress">
          {shown.length > 0 && (
            <ProgressChart recordings={shown.map((s) => ({ left: shownLeg(s.left), right: shownLeg(s.right) })).reverse()} />
          )}
          <Text style={type.small}>
            {shown.length < 2 ? 'The curve starts with the second recording of this person.'
              : `From ${formatDateTime(shown[shown.length - 1].startedAt)} to ${formatDateTime(shown[0].startedAt)}, oldest first`}
          </Text>
        </Panel>
      )}
      {sessions === null && <ActivityIndicator color={palette.accent} />}
      {sessions !== null && sessions.length === 0 && (
        <View style={styles.empty}>
          <Text style={type.heading}>No saved sessions</Text>
          <Text style={[type.body, styles.emptyText]}>
            Press Record on the Dashboard tab, then Stop when you are done.
          </Text>
        </View>
      )}
      {shown?.map((s) => {
        const left = shownLeg(s.left);
        const right = shownLeg(s.right);
        const cam = s.camera ?? null;
        return (
          <Pressable
            key={s.id}
            style={({ pressed }) => [styles.row, pressed && styles.rowPressed]}
            onPress={() => open(s)}
            accessibilityRole="button"
            accessibilityLabel={`Session ${formatDateTime(s.startedAt)}`}
          >
            <View style={styles.rowMain}>
              <Text style={type.heading}>{formatDateTime(s.startedAt)}</Text>
              <Text style={type.small} numberOfLines={1}>
                {[formatDuration(s.durationMs), sourceLabel(s), ...labels(s)].join(', ')}
              </Text>
              {cam !== null && cam.n > 0 && (
                <Text style={[type.small, { color: palette.camera }]}>{`Camera RMSE ${plain(cam.rmse)}`}</Text>
              )}
            </View>
            <View style={styles.rowRom}>
              <Text style={type.small}>Range of motion</Text>
              <Text style={type.value}>
                <Text style={{ color: palette.left }}>{deg(left?.rom)}</Text>
                <Text style={{ color: palette.faint }}>{'  '}</Text>
                <Text style={{ color: palette.right }}>{deg(right?.rom)}</Text>
              </Text>
            </View>
          </Pressable>
        );
      })}
    </ScrollView>
  );
};

const styles = StyleSheet.create({
  content: {
    padding: space.l,
    paddingBottom: space.xxl,
  },
  filter: {
    marginBottom: space.m,
  },
  empty: {
    marginTop: space.xxl,
    alignItems: 'center',
    gap: space.s,
  },
  emptyText: {
    color: palette.muted,
    textAlign: 'center',
    maxWidth: 320,
  },
  row: {
    flexDirection: 'row',
    alignItems: 'center',
    backgroundColor: palette.surface,
    borderRadius: radius.panel,
    borderWidth: 1,
    borderColor: palette.line,
    padding: space.m,
    marginBottom: space.s,
    gap: space.m,
  },
  rowPressed: {
    backgroundColor: palette.surfaceHigh,
  },
  rowMain: {
    flex: 1,
    gap: 2,
  },
  rowRom: {
    alignItems: 'flex-end',
  },
  back: {
    flexDirection: 'row',
    alignItems: 'center',
    alignSelf: 'flex-start',
    minHeight: 44,
    gap: 2,
  },
  backText: {
    color: palette.accent,
    fontWeight: '600',
  },
  subtitle: {
    marginBottom: space.m,
  },
  tableRow: {
    flexDirection: 'row',
    paddingVertical: 6,
    borderBottomWidth: StyleSheet.hairlineWidth,
    borderBottomColor: palette.line,
  },
  cell: {
    flex: 1,
    textAlign: 'right',
  },
  rowTitle: {
    flex: 1.4,
  },
  meta: {
    marginTop: space.s,
  },
  statRow: {
    flexDirection: 'row',
    flexWrap: 'wrap',
    gap: space.l,
    marginBottom: space.s,
  },
  delete: {
    marginTop: space.s,
  },
});
