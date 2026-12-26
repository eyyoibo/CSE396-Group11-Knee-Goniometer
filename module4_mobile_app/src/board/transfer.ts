/**
 * @file transfer.ts
 * @brief From the board into the app's sessions, and only then off the board.
 *
 * The order is what makes it safe:
 *   1. every sector is stored on the phone as it arrives,
 *   2. the sessions are saved,
 *   3. sectors and sessions are read back from the phone and compared,
 *   4. the ledger notes that the recording is saved,
 *   5. the board is asked to delete, with the checksum of what was read back.
 * Whatever fails, the recording is still on the board or complete on the phone.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { libkg, LOG_SECTOR_SAMPLES, PACKET_VALUES } from '../../modules/knee-goniometer';
import { MAX_RECORDING_SAMPLES } from '../config/recording';
import { DataSourceKind } from '../data/DataSource';
import { sessionId } from '../recording/csv';
import { SessionSample } from '../recording/types';
import { summaryFromSamples } from '../storage/sessionIndex';
import { SessionStore } from '../storage/SessionStore';
import { BoardFiles, crcOf, recordingKey } from './BoardFiles';
import { BoardError, BoardLog, BoardRecording } from './BoardLog';

/** Task shown for a recording whose start time nobody knows; its date is that of the transfer. */
export const UNKNOWN_START_TASK = 'start-unknown';

export interface TransferOptions {
  log: BoardLog;
  files: BoardFiles;
  store: SessionStore;
  sourceKind: DataSourceKind;
  /** Code and profile of the person; empty and null = anonymous. Never sent to the board. */
  subject: string;
  profileId: string | null;
  keepOnDevice: boolean;
  onProgress: (sectors: number, total: number) => void;
}

export interface TransferResult {
  sessionIds: string[];
  /** The board has confirmed the deletion. */
  deleted: boolean;
  /** Samples the board could not deliver. */
  lostSamples: number;
  /** Why the recording is still on the device although it should not be. */
  problem: string | null;
}

export function decodeSectors(sectors: readonly Uint8Array[]): SessionSample[] {
  const values = new Float64Array(LOG_SECTOR_SAMPLES * PACKET_VALUES);
  const out: SessionSample[] = [];
  sectors.forEach((image) => {
    const count = image.length > 0 ? libkg.logDecode(image, image.length, values) : 0;
    for (let i = 0; i < count; i += 1) {
      const [seq, timestampMs, leftCount, rightCount, leftAngle, rightAngle] = values.subarray(i * PACKET_VALUES);
      out.push({ timestampMs, seq, leftCount, rightCount, leftAngle, rightAngle });
    }
  });
  return out;
}

export const checksumOf = (sectors: readonly Uint8Array[]) => sectors.reduce(
  (sum, image, index) => libkg.logChecksum(sum, index, image.length, crcOf(image)), 0,
);

/** The file keeps three decimals of an angle, everything else exactly. */
function sameSamples(a: readonly SessionSample[], b: readonly SessionSample[]): boolean {
  return a.length === b.length && a.every((s, i) => (
    s.seq === b[i].seq && s.timestampMs === b[i].timestampMs
    && s.leftCount === b[i].leftCount && s.rightCount === b[i].rightCount
    && Math.abs(s.leftAngle - b[i].leftAngle) < 0.001 && Math.abs(s.rightAngle - b[i].rightAngle) < 0.001
  ));
}

const unreadable = () => new Error('The phone could not read back what it saved. The recording stays on the device; check the free storage and fetch it again.');

async function fetchSectors(recording: BoardRecording, options: TransferOptions): Promise<Uint8Array[]> {
  const { log, files, onProgress } = options;
  const key = recordingKey(recording);
  const first = Math.min((await files.sectors(key)).length, recording.sectors);
  let stored = first;
  let failed: unknown = null;
  let writing: Promise<void> = Promise.resolve();

  onProgress(first, recording.sectors);
  try {
    await log.fetch(recording, first, (index, image) => {
      writing = writing.then(async () => {
        if (failed !== null) {
          return; // a later sector must not be stored behind a gap
        }
        try {
          await files.writeSector(key, index, image);
          stored += 1;
          onProgress(stored, recording.sectors);
        } catch (e) {
          failed = e;
          log.cancel();
        }
      });
    });
  } catch (e) {
    await writing; // what has arrived is kept for the next attempt
    if (failed === null) {
      throw e;
    }
  }
  await writing;
  if (failed !== null) {
    throw new Error(`The phone could not store the recording (${failed instanceof Error ? failed.message : String(failed)}). It stays on the device.`);
  }
  const sectors = await files.sectors(key);
  if (sectors.length < recording.sectors) {
    throw unreadable();
  }
  return sectors.slice(0, recording.sectors);
}

/** Saves the samples as sessions of at most one hour and reads each back. */
async function saveSessions(recording: BoardRecording, samples: readonly SessionSample[], options: TransferOptions): Promise<string[]> {
  const { store, sourceKind, subject, profileId } = options;
  const parts = Math.max(1, Math.ceil(samples.length / MAX_RECORDING_SAMPLES));
  const fetchedAt = Date.now();
  const ids: string[] = [];
  try {
    for (let part = 0; part < parts; part += 1) {
      const rows = samples.slice(part * MAX_RECORDING_SAMPLES, (part + 1) * MAX_RECORDING_SAMPLES);
      const offset = rows.length > 0 ? rows[0].timestampMs : 0;
      const startedAt = recording.startedAt === null ? fetchedAt : recording.startedAt + (part === 0 ? 0 : offset);
      const task = recording.startedAt === null ? UNKNOWN_START_TASK : null;
      const id = sessionId(startedAt, subject, task);
      const saved = await store.save({
        ...summaryFromSamples(id, rows),
        startedAt,
        sourceKind,
        subject: subject || null,
        profileId,
        task,
        deviceName: parts > 1 ? `Device memory, part ${part + 1} of ${parts}` : 'Device memory',
      }, rows);
      ids.push(saved.id);
      if (!sameSamples(rows, await store.loadSamples(saved.id))) {
        throw unreadable();
      }
    }
  } catch (e) {
    // Half a recording in the History would look like a whole one.
    for (const id of ids) {
      await store.remove(id).catch(() => {});
    }
    throw e;
  }
  return ids;
}

/** True if every session of a saved recording can still be read. */
export async function isStillSaved(sessionIds: readonly string[], store: SessionStore): Promise<boolean> {
  try {
    const known = new Set((await store.list()).map((s) => s.id));
    for (const id of sessionIds) {
      if (!known.has(id) || (await store.loadSamples(id)).length === 0) {
        return false;
      }
    }
    return true;
  } catch {
    return false;
  }
}

/** Asks the board to delete a recording that is saved on the phone. */
export async function deleteFromDevice(
  recording: BoardRecording,
  { log, files, store }: Pick<TransferOptions, 'log' | 'files' | 'store'>,
): Promise<void> {
  const key = recordingKey(recording);
  const saved = (await files.ledger())[key];
  if (saved === undefined || !(await isStillSaved(saved.sessionIds, store))) {
    await files.setSaved(key, null);
    throw new Error('This recording is no longer in the History of the phone, so it was not deleted. Fetch it again.');
  }
  try {
    await log.remove(recording.id, saved.checksum);
  } catch (e) {
    if (e instanceof BoardError && e.reason === 'checksum') {
      await files.setSaved(key, null); // can be fetched again
    }
    if (!(e instanceof BoardError && e.reason === 'notFound')) {
      throw e;
    }
  }
  await files.setSaved(key, null);
}

/** Fetches, saves, checks and deletes one recording. See the order above. */
export async function transferRecording(recording: BoardRecording, options: TransferOptions): Promise<TransferResult> {
  const { files, keepOnDevice } = options;
  const key = recordingKey(recording);
  const sectors = await fetchSectors(recording, options);
  const samples = decodeSectors(sectors);
  const lostSamples = Math.max(0, recording.samples - samples.length);
  const sessionIds = samples.length > 0 ? await saveSessions(recording, samples, options) : [];
  if (sessionIds.length === 0) {
    return { sessionIds, deleted: false, lostSamples, problem: 'The device could not read any sample of this recording. It stays on the device.' };
  }
  await files.setSaved(key, { sessionIds, checksum: checksumOf(sectors) });
  await files.removeSectors(key);

  if (keepOnDevice) {
    return { sessionIds, deleted: false, lostSamples, problem: null };
  }
  if (lostSamples > 0) {
    return {
      sessionIds, deleted: false, lostSamples, problem: 'Because a part could not be read, it stays on the device until you delete it there.',
    };
  }
  try {
    await deleteFromDevice(recording, options);
    return { sessionIds, deleted: true, lostSamples, problem: null };
  } catch (e) {
    return {
      sessionIds, deleted: false, lostSamples, problem: `It is still on the device: ${e instanceof Error ? e.message : String(e)}`,
    };
  }
}
