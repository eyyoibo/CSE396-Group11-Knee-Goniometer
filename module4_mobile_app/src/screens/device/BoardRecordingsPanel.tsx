/**
 * @file BoardRecordingsPanel.tsx
 * @brief "Recordings on the device": what the board recorded on its own.
 *
 * The device records without the phone (BOOT button or the button here). Fetch
 * stores a recording in the History and, once the copy has been read back and
 * checked, lets the device delete it (src/board/transfer.ts).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { useCallback, useEffect, useRef, useState } from 'react';
import { Platform, StyleSheet, Text, View } from 'react-native';

import { BoardFiles, FileBoardFiles, Ledger, MemoryBoardFiles, recordingKey } from '../../board/BoardFiles';
import { BoardError, BoardList, BoardLog, BoardRecording } from '../../board/BoardLog';
import { deleteFromDevice, transferRecording, TransferResult } from '../../board/transfer';
import { Button, Field, Notice, Panel, Row, Tone, ToggleRow } from '../../components/ui/primitives';
import { sanitizeLabel } from '../../recording/csv';
import { useTelemetry } from '../../state/TelemetryContext';
import { palette, radius, space, type } from '../../theme';
import { formatBytes, formatDateTime, formatDuration } from '../../utils/format';

const SECTOR_BYTES = 4096;

const ENDS: Record<BoardRecording['end'], string> = {
  stopped: '',
  full: 'Ended because the memory was full.',
  error: 'Ended by an error of the memory.',
  interrupted: 'Interrupted: the device lost power. Up to the last second is there.',
};

interface Message {
  tone: Tone;
  text: string;
}

const failure = (e: unknown): Message => ({
  tone: e instanceof BoardError && (e.reason === 'cancelled' || e.reason === 'oldFirmware') ? 'warn' : 'bad',
  text: e instanceof Error ? e.message : String(e),
});

function resultMessage(result: TransferResult): Message {
  const { sessionIds, deleted, lostSamples, problem } = result;
  const saved = sessionIds.length > 1 ? `Saved in the History as ${sessionIds.length} sessions.` : sessionIds.length === 1 ? 'Saved in the History.' : '';
  const lost = lostSamples > 0 ? `${lostSamples} samples could not be read on the device.` : '';
  const end = deleted ? 'Checked, and deleted from the device.' : problem ?? 'It is also still on the device.';
  return { tone: problem === null && lostSamples === 0 ? 'ok' : 'warn', text: [saved, lost, end].filter((t) => t !== '').join(' ') };
}

export const BoardRecordingsPanel: React.FC<{ files?: BoardFiles }> = ({ files: givenFiles }) => {
  const { client, connectionState, sourceKind, sessionStore, notifyHistoryChanged } = useTelemetry();
  const [files] = useState<BoardFiles>(() => givenFiles ?? (Platform.OS === 'web' ? new MemoryBoardFiles() : new FileBoardFiles()));
  const logRef = useRef<BoardLog | null>(null);
  const [list, setList] = useState<BoardList | null>(null);
  const [ledger, setLedger] = useState<Ledger>({});
  const [busy, setBusy] = useState(false);
  const [message, setMessage] = useState<Message | null>(null);
  const [progress, setProgress] = useState<{ key: string; done: number; total: number } | null>(null);
  const [keep, setKeep] = useState(false);
  const [subject, setSubject] = useState('');
  const connected = connectionState === 'CONNECTED';

  /** Actions run one after the other, also across a lost connection: a copy is still being saved then. */
  const queueRef = useRef<Promise<void>>(Promise.resolve());
  const waitingRef = useRef(0);

  const perform = useCallback(async (action: (log: BoardLog) => Promise<Message | null>) => {
    const log = logRef.current;
    if (log === null) {
      return;
    }
    let result: Message | null = null;
    let answers = true;
    try {
      result = await action(log);
    } catch (e) {
      result = failure(e);
      answers = !(e instanceof BoardError && e.reason === 'oldFirmware');
    }
    setProgress(null);
    if (result !== null) {
      setMessage(result);
    }
    if (logRef.current !== log) {
      return; // disconnected meanwhile
    }
    try {
      setLedger(await files.ledger());
      setList(answers ? await log.list() : null);
    } catch (e) {
      setList(null);
      setMessage((shown) => shown ?? failure(e));
    }
  }, [files]);

  const enqueue = useCallback((action: (log: BoardLog) => Promise<Message | null>) => {
    waitingRef.current += 1;
    setBusy(true);
    queueRef.current = queueRef.current.then(() => perform(action)).finally(() => {
      waitingRef.current -= 1;
      setBusy(waitingRef.current > 0);
    });
  }, [perform]);

  /** For the buttons: a second press while something runs does nothing. */
  const run = (action: (log: BoardLog) => Promise<Message | null>) => {
    if (waitingRef.current === 0) {
      setMessage(null);
      enqueue(action);
    }
  };

  // With every connection: tell the device the time, then read its list.
  useEffect(() => {
    if (!connected) {
      return undefined;
    }
    const log = new BoardLog(client);
    logRef.current = log;
    const timer = setTimeout(() => enqueue(async () => {
      try {
        await log.setTime(Date.now());
      } catch (e) {
        if (!(e instanceof BoardError && e.reason === 'refused')) {
          throw e; // refused: this phone has no useful clock; the list works without
        }
      }
      return null;
    }), 0);
    return () => {
      clearTimeout(timer);
      logRef.current = null;
      log.dispose();
      setList(null);
    };
  }, [client, connected, enqueue]);

  const fetchOne = (recording: BoardRecording) => run(async (log) => {
    const key = recordingKey(recording);
    try {
      const result = await transferRecording(recording, {
        log,
        files,
        store: sessionStore,
        sourceKind,
        subject: sanitizeLabel(subject),
        keepOnDevice: keep,
        onProgress: (done, total) => setProgress({ key, done, total }),
      });
      return resultMessage(result);
    } catch (e) {
      if (e instanceof BoardError && e.reason === 'link') {
        return { tone: 'warn', text: `${e.message} Connect again and press Fetch: it goes on where it stopped.` };
      }
      throw e;
    } finally {
      notifyHistoryChanged();
    }
  });

  const deleteOne = (recording: BoardRecording) => run(async (log) => {
    await deleteFromDevice(recording, { log, files, store: sessionStore });
    return { tone: 'ok', text: 'Deleted from the device. The copy in the History stays.' };
  });

  const status = list?.status;
  const recordings = list?.recordings ?? [];

  return (
    <Panel title="Recordings on the device">
      <Text style={[type.small, styles.help]}>
        The device can record both knee angles without the phone: press its BOOT button, or start it here. The phone fetches the recordings later.
      </Text>
      {message !== null && <Notice tone={message.tone} text={message.text} testID="board-message" />}
      {!connected && <Text style={type.small}>Connect first to see the recordings.</Text>}
      {connected && status === undefined && busy && <Text style={type.small}>Asking the device…</Text>}
      {status !== undefined && (
        <>
          {status.full && (
            <Notice tone="warn" testID="board-full"
              text="The memory of the device is full, it cannot record. Fetch recordings to make room; nothing is overwritten." />
          )}
          <Row label="Memory free" testID="board-memory" color={status.full ? palette.warn : palette.text}
            value={`${formatBytes(status.free * SECTOR_BYTES)} of ${formatBytes(status.sectors * SECTOR_BYTES)}`} />
          {status.damaged > 0 && <Row label="Unreadable memory" value={formatBytes(status.damaged * SECTOR_BYTES)} color={palette.warn} />}
          <View style={styles.actions}>
            <Button label={status.recording ? 'Stop recording' : 'Record on the device'} testID="board-record"
              kind={status.recording ? 'danger' : 'primary'} disabled={busy || (status.full && !status.recording)} style={styles.wide}
              onPress={() => run(async (log) => {
                await (status.recording ? log.stop() : log.start());
                return null;
              })} />
            <Button label="Refresh" disabled={busy} style={styles.flex} onPress={() => run(async () => null)} />
          </View>
          {recordings.length === 0 && <Text style={type.small}>No recordings on the device.</Text>}
          {recordings.map((r) => {
            const key = recordingKey(r);
            const saved = ledger[key] !== undefined;
            const running = progress !== null && progress.key === key ? progress : null;
            return (
              <View key={key} style={styles.recording} testID={`board-recording-${r.id}`}>
                <View style={styles.text}>
                  <Text style={type.body}>{r.startedAt === null ? 'Start time unknown' : formatDateTime(r.startedAt)}</Text>
                  <Text style={type.small}>
                    {r.active
                      ? `No. ${r.id}`
                      : `No. ${r.id}, ${formatDuration(r.durationMs)}, ${r.samples} samples${saved ? ', saved on this phone' : ''}`}
                  </Text>
                  {r.active && <Text style={[type.small, { color: palette.bad }]}>Recording now</Text>}
                  {!r.active && ENDS[r.end] !== '' && <Text style={[type.small, { color: palette.warn }]}>{ENDS[r.end]}</Text>}
                  {r.missing > 0 && (
                    <Text style={[type.small, { color: palette.warn }]}>{`${r.missing} of ${r.sectors} parts cannot be read any more.`}</Text>
                  )}
                  {running !== null && (
                    <>
                      <View style={styles.track} accessibilityRole="progressbar">
                        <View style={[styles.bar, { width: `${(100 * running.done) / Math.max(1, running.total)}%` }]} />
                      </View>
                      <Text style={type.small} testID="board-progress">{`${running.done} of ${running.total} parts`}</Text>
                    </>
                  )}
                </View>
                {running !== null && running.done < running.total && (
                  <Button label="Stop" onPress={() => logRef.current?.cancel()} testID="board-cancel" />
                )}
                {running === null && !r.active && !saved && (
                  <Button label="Fetch" kind="primary" disabled={busy} onPress={() => fetchOne(r)} testID={`board-fetch-${r.id}`} />
                )}
                {running === null && !r.active && saved && (
                  <Button label="Delete there" kind="danger" disabled={busy} onPress={() => deleteOne(r)}
                    accessibilityLabel="Delete from the device" testID={`board-delete-${r.id}`} />
                )}
              </View>
            );
          })}
          {recordings.length > 0 && (
            <View style={styles.options}>
              <Field label="Subject for fetched recordings" placeholder="Anonymous" value={subject} autoCapitalize="characters"
                onChangeText={(t) => setSubject(t.slice(0, 24))} editable={!busy} />
              <Text style={[type.small, styles.hint]}>A code such as SUBJ-01, no name. It stays on the phone; the device never gets it.</Text>
              <ToggleRow label="Keep on the device" value={keep} onChange={setKeep} disabled={busy}
                hint="Otherwise the device deletes a recording once the phone has checked its copy." />
            </View>
          )}
        </>
      )}
      {connected && status === undefined && !busy && (
        <Button label="Try again" onPress={() => run(async () => null)} testID="board-retry" />
      )}
    </Panel>
  );
};

const styles = StyleSheet.create({
  help: {
    marginBottom: space.s,
  },
  hint: {
    marginVertical: space.s,
  },
  actions: {
    flexDirection: 'row',
    gap: space.s,
    marginVertical: space.m,
  },
  flex: {
    flex: 1,
  },
  wide: {
    flex: 2,
  },
  recording: {
    flexDirection: 'row',
    alignItems: 'center',
    gap: space.m,
    paddingVertical: space.s,
    borderTopWidth: StyleSheet.hairlineWidth,
    borderTopColor: palette.line,
  },
  text: {
    flex: 1,
    gap: 2,
  },
  track: {
    height: 6,
    borderRadius: radius.control,
    backgroundColor: palette.line,
    overflow: 'hidden',
    marginTop: space.xs,
  },
  bar: {
    height: 6,
    backgroundColor: palette.accent,
  },
  options: {
    marginTop: space.m,
  },
});
