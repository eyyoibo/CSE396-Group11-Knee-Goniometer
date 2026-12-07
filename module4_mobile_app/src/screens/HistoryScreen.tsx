/**
 * @file HistoryScreen.tsx
 * @brief Saved sessions: list, detail (chart and statistics), CSV export, delete
 *
 * Sessions are recorded from the first [S] until "End & Save Session" or a
 * disconnect. Each session is stored as a CSV file; the export button hands
 * that file to the Android share sheet (e-mail, Drive, etc.).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import * as Sharing from 'expo-sharing';
import React, { useEffect, useState } from 'react';
import {
  ActivityIndicator,
  Alert,
  ScrollView,
  StyleSheet,
  Text,
  TouchableOpacity,
  useWindowDimensions,
  View,
} from 'react-native';

import { displayedLegSummary } from '../components/legGeometry';
import { SessionChart } from '../components/SessionChart';
import { LegSummary, SessionSample, SessionSummary } from '../recording/types';
import { useTelemetry } from '../state/TelemetryContext';
import { formatAngle, formatDateTime, formatDuration } from '../utils/format';

function errorMessage(error: unknown): string {
  return error instanceof Error ? error.message : String(error);
}


const sourceLabel = (s: SessionSummary) => (s.sourceKind === 'mock' ? 'Simulation' : s.deviceName ?? 'Bluetooth');

export const HistoryScreen: React.FC = () => {
  const {
    sessionStore, historyVersion, notifyHistoryChanged, settings,
  } = useTelemetry();
  const deg = (value: number | undefined) => formatAngle(value ?? Number.NaN, settings.angleUnit);
  const shownLeg = (leg: LegSummary | undefined) => (
    leg === undefined ? undefined : displayedLegSummary(leg)
  );
  const { width } = useWindowDimensions();
  const [sessions, setSessions] = useState<SessionSummary[] | null>(null);
  const [selected, setSelected] = useState<SessionSummary | null>(null);
  const [samples, setSamples] = useState<SessionSample[] | null>(null);
  const [error, setError] = useState<string | null>(null);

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

  const open = (session: SessionSummary) => {
    setError(null);
    setSamples(null);
    setSelected(session);
  };

  const exportCsv = async (session: SessionSummary) => {
    setError(null);
    try {
      if (!(await Sharing.isAvailableAsync())) {
        throw new Error('Sharing is not available on this device.');
      }
      await Sharing.shareAsync(sessionStore.fileUri(session.id), {
        mimeType: 'text/csv',
        dialogTitle: `Export ${session.fileName}`,
        UTI: 'public.comma-separated-values-text',
      });
    } catch (e) {
      setError(errorMessage(e));
    }
  };

  const confirmDelete = (session: SessionSummary) => {
    Alert.alert('Delete session?', `${session.fileName} will be removed from this phone.`, [
      { text: 'Cancel', style: 'cancel' },
      {
        text: 'Delete',
        style: 'destructive',
        onPress: async () => {
          try {
            await sessionStore.remove(session.id);
            setSelected(null);
            notifyHistoryChanged();
          } catch (e) {
            setError(errorMessage(e));
          }
        },
      },
    ]);
  };

  /* ------------------------------ Detail view ----------------------------- */
  if (selected !== null) {
    const leftLeg = shownLeg(selected.left);
    const rightLeg = shownLeg(selected.right);
    const legRow = (title: string, pick: (leg: LegSummary) => number) => (
      <View style={styles.tableRow}>
        <Text style={[styles.cell, styles.rowTitle]}>{title}</Text>
        <Text style={styles.cell}>{deg(leftLeg ? pick(leftLeg) : undefined)}</Text>
        <Text style={styles.cell}>{deg(rightLeg ? pick(rightLeg) : undefined)}</Text>
      </View>
    );
    return (
      <ScrollView style={styles.container} contentContainerStyle={styles.content}>
        <TouchableOpacity onPress={() => setSelected(null)} accessibilityRole="button">
          <Text style={styles.back}>‹ Sessions</Text>
        </TouchableOpacity>
        <Text style={styles.title}>{selected.fileName}</Text>
        <Text style={styles.subtitle}>
          {`${formatDateTime(selected.startedAt)}  ·  ${sourceLabel(selected)}`}
        </Text>

        <View style={styles.card}>
          {samples === null
            ? <ActivityIndicator color="#00B4D8" />
            : <SessionChart samples={samples} width={width - 2 * 16 - 2 * 12} />}
        </View>

        <View style={styles.card}>
          <View style={styles.tableRow}>
            <Text style={[styles.cell, styles.rowTitle]}>Angle</Text>
            <Text style={[styles.cell, styles.columnTitle]}>Left</Text>
            <Text style={[styles.cell, styles.columnTitle]}>Right</Text>
          </View>
          {legRow('Min', (l) => l.min)}
          {legRow('Max (peak)', (l) => l.max)}
          {legRow('Mean', (l) => l.mean)}
          {legRow('ROM', (l) => l.rom)}
          <Text style={styles.meta}>
            {`Duration ${formatDuration(selected.durationMs)}  ·  ${selected.sampleCount} samples`
              + `  ·  ${selected.lostPackets} lost packets`}
          </Text>
          {selected.truncated && (
            <Text style={styles.warning}>Recording reached the 1 hour limit and was cut off.</Text>
          )}
        </View>

        {error !== null && <Text style={styles.error}>{error}</Text>}

        <TouchableOpacity style={styles.primaryButton} onPress={() => exportCsv(selected)} accessibilityRole="button">
          <Text style={styles.primaryText}>Export CSV</Text>
        </TouchableOpacity>
        <TouchableOpacity style={styles.deleteButton} onPress={() => confirmDelete(selected)} accessibilityRole="button">
          <Text style={styles.deleteText}>Delete Session</Text>
        </TouchableOpacity>
      </ScrollView>
    );
  }

  /* ------------------------------- List view ------------------------------ */
  return (
    <ScrollView style={styles.container} contentContainerStyle={styles.content}>
      {error !== null && <Text style={styles.error}>{error}</Text>}
      {sessions === null && <ActivityIndicator color="#00B4D8" />}
      {sessions !== null && sessions.length === 0 && (
        <Text style={styles.empty}>
          No saved sessions yet. Press [S] on the Control tab to start recording,
          then &quot;End &amp; Save Session&quot; when you are done.
        </Text>
      )}
      {sessions?.map((s) => (
        <TouchableOpacity
          key={s.id}
          style={styles.row}
          onPress={() => open(s)}
          accessibilityRole="button"
          accessibilityLabel={`Session ${formatDateTime(s.startedAt)}`}
        >
          <View style={styles.rowMain}>
            <Text style={styles.rowDate}>{formatDateTime(s.startedAt)}</Text>
            <Text style={styles.rowMeta}>{`${formatDuration(s.durationMs)}  ·  ${sourceLabel(s)}`}</Text>
          </View>
          <View style={styles.rowRom}>
            <Text style={styles.romLabel}>Peak ROM</Text>
            <Text style={styles.romValue}>{`L ${deg(shownLeg(s.left)?.rom)}  R ${deg(shownLeg(s.right)?.rom)}`}</Text>
          </View>
        </TouchableOpacity>
      ))}
    </ScrollView>
  );
};

const styles = StyleSheet.create({
  container: {
    flex: 1,
    backgroundColor: '#121212',
  },
  content: {
    paddingBottom: 16,
  },
  empty: {
    color: '#888888',
    fontSize: 14,
    textAlign: 'center',
    marginTop: 32,
    lineHeight: 20,
  },
  row: {
    flexDirection: 'row',
    alignItems: 'center',
    backgroundColor: '#1E1E1E',
    borderRadius: 8,
    borderWidth: 1,
    borderColor: '#2D2D2D',
    padding: 12,
    marginBottom: 8,
  },
  rowMain: {
    flex: 1,
  },
  rowDate: {
    color: '#FFFFFF',
    fontSize: 15,
    fontWeight: '600',
  },
  rowMeta: {
    color: '#888888',
    fontSize: 12,
    marginTop: 2,
  },
  rowRom: {
    alignItems: 'flex-end',
  },
  romLabel: {
    color: '#757575',
    fontSize: 11,
  },
  romValue: {
    color: '#00B4D8',
    fontSize: 13,
    fontWeight: '600',
    fontVariant: ['tabular-nums'],
  },
  back: {
    color: '#00B4D8',
    fontSize: 15,
    marginBottom: 8,
  },
  title: {
    color: '#FFFFFF',
    fontSize: 16,
    fontWeight: 'bold',
  },
  subtitle: {
    color: '#888888',
    fontSize: 12,
    marginBottom: 12,
  },
  card: {
    backgroundColor: '#1E1E1E',
    borderRadius: 8,
    borderWidth: 1,
    borderColor: '#2D2D2D',
    padding: 12,
    marginBottom: 12,
  },
  tableRow: {
    flexDirection: 'row',
    paddingVertical: 6,
    borderBottomWidth: StyleSheet.hairlineWidth,
    borderBottomColor: '#2D2D2D',
  },
  cell: {
    flex: 1,
    color: '#FFFFFF',
    fontSize: 14,
    textAlign: 'right',
    fontVariant: ['tabular-nums'],
  },
  rowTitle: {
    flex: 1.4,
    color: '#B0BEC5',
    textAlign: 'left',
  },
  columnTitle: {
    color: '#00B4D8',
    fontWeight: 'bold',
  },
  meta: {
    color: '#888888',
    fontSize: 12,
    marginTop: 8,
  },
  warning: {
    color: '#FFB74D',
    fontSize: 12,
    marginTop: 4,
  },
  error: {
    color: '#EF9A9A',
    fontSize: 13,
    marginVertical: 8,
  },
  primaryButton: {
    backgroundColor: '#0077B6',
    borderRadius: 8,
    paddingVertical: 14,
    alignItems: 'center',
    marginBottom: 8,
  },
  primaryText: {
    color: '#FFFFFF',
    fontSize: 16,
    fontWeight: 'bold',
  },
  deleteButton: {
    borderRadius: 8,
    borderWidth: 1,
    borderColor: '#C62828',
    paddingVertical: 12,
    alignItems: 'center',
  },
  deleteText: {
    color: '#EF9A9A',
    fontSize: 15,
    fontWeight: '600',
  },
});
