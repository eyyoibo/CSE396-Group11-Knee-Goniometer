/**
 * @file transfer.test.ts
 * @brief From the simulated board to the phone: nothing is lost, whatever fails.
 *
 * The board runs the firmware's own storage code (libkg) in the simulator.
 */

import { MockEsp32Options, MockEsp32Source } from '../../data/MockEsp32Source';
import { TelemetryClient } from '../../data/TelemetryClient';
import { SessionSample, SessionSummary } from '../../recording/types';
import { MemorySessionStore } from '../../storage/SessionStore';
import { MemoryBoardFiles, parseLedger, recordingKey } from '../BoardFiles';
import { BoardError, BoardLog } from '../BoardLog';
import { deleteFromDevice, transferRecording, TransferOptions, UNKNOWN_START_TASK } from '../transfer';

beforeEach(() => {
  jest.useFakeTimers({ now: new Date(2026, 11, 25, 12, 0, 0) });
});

afterEach(() => {
  jest.clearAllTimers();
  jest.useRealTimers();
});

/** Lets the simulated time run until the promise is settled; gives its error. */
async function settle<T>(promise: Promise<T>): Promise<{ value?: T; error?: Error }> {
  let result: { value?: T; error?: Error } | null = null;
  promise.then((value) => { result = { value }; }, (error: Error) => { result = { error }; });
  for (let i = 0; i < 4000 && result === null; i += 1) {
    await jest.advanceTimersByTimeAsync(10);
  }
  if (result === null) {
    throw new Error('The promise was never settled.');
  }
  return result;
}

async function ok<T>(promise: Promise<T>): Promise<T> {
  const { value, error } = await settle(promise);
  if (error !== undefined) {
    throw error;
  }
  return value as T;
}

async function setup(options: MockEsp32Options = {}) {
  const source = new MockEsp32Source({ connectDelayMs: 0, random: () => 0.5, ...options });
  const client = new TelemetryClient(source);
  await client.connect();
  const log = new BoardLog(client);
  const files = new MemoryBoardFiles();
  const store = new MemorySessionStore();
  const transfer = (more: Partial<TransferOptions> = {}): TransferOptions => ({
    log, files, store, sourceKind: 'mock', subject: '', profileId: null, keepOnDevice: false, onProgress: () => {}, ...more,
  });
  const record = async (seconds: number) => {
    await ok(log.start());
    await jest.advanceTimersByTimeAsync(seconds * 1000);
    await ok(log.stop());
  };
  const recordings = async () => (await ok(log.list())).recordings;
  return { source, client, log, files, store, transfer, record, recordings };
}

describe('recordings on the board', () => {
  it('come to the History and leave the board', async () => {
    const t = await setup();
    await ok(t.log.setTime(Date.now()));
    const startedAt = Date.now();
    await t.record(60);
    const [recording] = await t.recordings();
    expect(recording).toMatchObject({ id: 1, end: 'stopped', active: false, missing: 0 });
    expect(recording.samples).toBeGreaterThan(2990);
    expect(Math.abs((recording.startedAt ?? 0) - startedAt)).toBeLessThan(300);

    const progress: number[] = [];
    const result = await ok(transferRecording(recording, t.transfer({ onProgress: (n) => progress.push(n), subject: 'SUBJ-07' })));
    expect(result).toEqual({ sessionIds: [expect.stringMatching(/^session_20261225_1200\d\d_SUBJ-07$/)], deleted: true, lostSamples: 0, problem: null });
    expect(progress).toEqual(Array.from({ length: recording.sectors + 1 }, (_, i) => i));

    const [summary] = await t.store.list();
    expect(summary).toMatchObject({ sampleCount: recording.samples, lostPackets: 0, sourceKind: 'mock', subject: 'SUBJ-07', task: null, deviceName: 'Device memory' });
    expect(summary.left?.max).toBeGreaterThan(60); // the knees moved
    const samples = await t.store.loadSamples(summary.id);
    expect(samples[100].timestampMs - samples[99].timestampMs).toBe(20);
    expect(samples.every((s, i) => s.seq === i && Math.abs(s.leftAngle - s.leftCount * 0.018) < 0.001)).toBe(true);

    expect(await t.recordings()).toEqual([]);
    expect(t.files.files.size).toBe(0);
    expect(await t.files.ledger()).toEqual({});
  });

  it('never get an invented start time', async () => {
    const t = await setup();
    await t.record(3); // nobody told the board the time
    const [recording] = await t.recordings();
    expect(recording.startedAt).toBeNull();
    await ok(transferRecording(recording, t.transfer()));
    const [summary] = await t.store.list();
    expect(summary.task).toBe(UNKNOWN_START_TASK);
    expect(summary.subject).toBeNull();
    expect(summary.id).toContain(UNKNOWN_START_TASK);
  });

  it('go on while the phone is away, and use the zero and the settings of the device', async () => {
    const t = await setup();
    await ok(t.log.start());
    await jest.advanceTimersByTimeAsync(2000);
    await t.client.disconnect();
    await jest.advanceTimersByTimeAsync(5000);
    await t.client.connect();
    await t.client.sendText('G2\n');
    await jest.advanceTimersByTimeAsync(2000);
    await ok(t.log.stop());
    const [recording] = await t.recordings();
    expect(recording.durationMs).toBeGreaterThan(8900);
    await ok(transferRecording(recording, t.transfer()));
    const samples = await t.store.loadSamples((await t.store.list())[0].id);
    const ratio = (s: SessionSample) => s.leftAngle / (s.leftCount * 0.018);
    expect(ratio(samples[90])).toBeCloseTo(1, 2);
    expect(ratio(samples[samples.length - 30])).toBeCloseTo(2, 2);
  });

  it('arrive complete over a link that loses frames, next to the live stream', async () => {
    let seed = 7;
    const random = () => {
      seed = (seed * 16807) % 2147483647;
      return seed / 2147483647;
    };
    const t = await setup({ packetLossRate: 0.03, random });
    const { crcErrors } = t.client.getStats();
    await t.record(40);
    await t.client.sendCommand('S');
    const [recording] = await t.recordings();
    const result = await ok(transferRecording(recording, t.transfer()));
    expect(result).toMatchObject({ deleted: true, lostSamples: 0 });
    expect((await t.store.list())[0].sampleCount).toBe(recording.samples);
    expect(t.client.getStats().crcErrors).toBe(crcErrors);
    expect(t.client.getStats().validPackets).toBeGreaterThan(10);
  });
});

describe('a transfer that fails', () => {
  it('goes on where the connection broke', async () => {
    const t = await setup();
    await t.record(120);
    const [recording] = await t.recordings();
    const first = transferRecording(recording, t.transfer({
      onProgress: (n) => { if (n === 2) { t.client.disconnect(); } },
    }));
    expect((await settle(first)).error).toMatchObject({ reason: 'link' });
    expect(await t.store.list()).toEqual([]);
    expect((await t.files.sectors(recordingKey(recording))).length).toBe(2);

    await t.client.connect();
    expect(await t.recordings()).toEqual([recording]); // all of it is still there
    const progress: number[] = [];
    expect(await ok(transferRecording(recording, t.transfer({ onProgress: (n) => progress.push(n) })))).toMatchObject({ deleted: true });
    expect(progress[0]).toBe(2);
    expect((await t.store.list())[0].sampleCount).toBe(recording.samples);
  });

  it('can be stopped by the user', async () => {
    const t = await setup();
    await t.record(120);
    const [recording] = await t.recordings();
    const { error } = await settle(transferRecording(recording, t.transfer({ onProgress: (n) => { if (n === 1) { t.log.cancel(); } } })));
    expect(error).toMatchObject({ reason: 'cancelled' });
    expect(await t.recordings()).toEqual([recording]);
    expect(await ok(transferRecording(recording, t.transfer()))).toMatchObject({ deleted: true });
  });

  it('keeps the recording on the board if the phone cannot store it', async () => {
    const t = await setup();
    await t.record(60);
    const [recording] = await t.recordings();
    const key = recordingKey(recording);

    const write = t.files.writeSector.bind(t.files);
    t.files.writeSector = async (k, index, image) => {
      if (index === 1) {
        throw new Error('disk full');
      }
      await write(k, index, image);
    };
    expect((await settle(transferRecording(recording, t.transfer()))).error?.message).toMatch(/disk full.*stays on the device/);
    expect((await t.files.sectors(key)).length).toBe(1);
    t.files.writeSector = write;

    t.store.save = async () => { throw new Error('no space for the session'); };
    expect((await settle(transferRecording(recording, t.transfer()))).error?.message).toBe('no space for the session');
    expect(await t.recordings()).toEqual([recording]);
    expect(await t.files.ledger()).toEqual({});
  });

  it('keeps the recording on the board if the saved copy is wrong', async () => {
    const t = await setup();
    await t.record(20);
    const [recording] = await t.recordings();
    const load = t.store.loadSamples.bind(t.store);
    t.store.loadSamples = async (id) => {
      const samples = await load(id);
      samples[500] = { ...samples[500], leftCount: samples[500].leftCount + 1 };
      return samples;
    };
    expect((await settle(transferRecording(recording, t.transfer()))).error?.message).toMatch(/could not read back/);
    expect(await t.store.list()).toEqual([]); // no wrong copy stays
    expect(await t.recordings()).toEqual([recording]);
  });

  it('fetches a sector again whose file is damaged', async () => {
    const t = await setup();
    await t.record(60);
    const [recording] = await t.recordings();
    const key = recordingKey(recording);
    await settle(transferRecording(recording, t.transfer({ onProgress: (n) => { if (n === 2) { t.log.cancel(); } } })));
    const file = t.files.files.get(`${key}/1`);
    if (file === undefined) {
      throw new Error('no second sector');
    }
    file[1000] ^= 1;
    const progress: number[] = [];
    expect(await ok(transferRecording(recording, t.transfer({ onProgress: (n) => progress.push(n) })))).toMatchObject({ deleted: true });
    expect(progress[0]).toBe(1);
  });
});

describe('deleting on the board', () => {
  it('waits for the user if wanted, and does not save twice', async () => {
    const t = await setup();
    await t.record(10);
    const [recording] = await t.recordings();
    expect(await ok(transferRecording(recording, t.transfer({ keepOnDevice: true })))).toMatchObject({ deleted: false, problem: null });
    expect(await t.recordings()).toEqual([recording]);
    expect(Object.keys(await t.files.ledger())).toEqual([recordingKey(recording)]);
    await ok(deleteFromDevice(recording, t.transfer()));
    expect(await t.recordings()).toEqual([]);
    expect(await t.store.list()).toHaveLength(1);
  });

  it('is refused with a wrong checksum', async () => {
    const t = await setup();
    await t.record(10);
    const [recording] = await t.recordings();
    await ok(transferRecording(recording, t.transfer({ keepOnDevice: true })));
    const key = recordingKey(recording);
    const saved = (await t.files.ledger())[key];
    await t.files.setSaved(key, { ...saved, checksum: saved.checksum ^ 1 });
    expect((await settle(deleteFromDevice(recording, t.transfer()))).error).toMatchObject({ reason: 'checksum' });
    expect(await t.recordings()).toEqual([recording]);
    expect(await t.files.ledger()).toEqual({}); // so it can be fetched again
  });

  it('does not happen if the session was removed from the History', async () => {
    const t = await setup();
    await t.record(10);
    const [recording] = await t.recordings();
    const { sessionIds } = await ok(transferRecording(recording, t.transfer({ keepOnDevice: true })));
    await t.store.remove(sessionIds[0]);
    expect((await settle(deleteFromDevice(recording, t.transfer()))).error?.message).toMatch(/not deleted/);
    expect(await t.recordings()).toEqual([recording]);
  });

  it('that breaks off leaves a saved recording that can be deleted later', async () => {
    const t = await setup();
    await t.record(10);
    const [recording] = await t.recordings();
    const save = t.files.removeSectors.bind(t.files);
    t.files.removeSectors = async (key) => {
      await save(key);
      await t.client.disconnect(); // just before the delete command
    };
    const result = await ok(transferRecording(recording, t.transfer()));
    expect(result).toMatchObject({ deleted: false });
    expect(result.problem).toMatch(/still on the device/);
    await t.client.connect();
    expect(await t.recordings()).toEqual([recording]);
    await ok(deleteFromDevice(recording, t.transfer()));
    expect(await t.recordings()).toEqual([]);
  });

  it('by another phone is no error', async () => {
    const t = await setup();
    await t.record(10);
    const [recording] = await t.recordings();
    await ok(transferRecording(recording, t.transfer({ keepOnDevice: true })));
    const { checksum } = (await t.files.ledger())[recordingKey(recording)];
    await ok(t.log.remove(recording.id, checksum));
    await ok(deleteFromDevice(recording, t.transfer()));
    expect(await t.files.ledger()).toEqual({});
  });
});

describe('the board', () => {
  it('stops when its memory is full, says so and keeps everything', async () => {
    const t = await setup();
    await ok(t.log.start());
    await jest.advanceTimersByTimeAsync(20 * 60 * 1000);
    const { status, recordings } = await ok(t.log.list());
    expect(status).toMatchObject({ full: true, free: 0, recording: false });
    expect(recordings).toEqual([expect.objectContaining({ end: 'full', sectors: status.sectors })]);
    expect((await settle(t.log.start())).error).toMatchObject({ reason: 'full' });
    expect(await ok(transferRecording(recordings[0], t.transfer()))).toMatchObject({ deleted: true });
    expect((await ok(t.log.list())).status).toMatchObject({ full: false, free: status.sectors });
  });

  it('with old firmware is recognised', async () => {
    const t = await setup({ recordsItself: false });
    const started = Date.now();
    const { error } = await settle(t.log.list());
    expect(error).toBeInstanceOf(BoardError);
    expect(error).toMatchObject({ reason: 'oldFirmware' });
    expect(Date.now() - started).toBeLessThan(8000);
  });

  it('gets no personal data', async () => {
    const t = await setup();
    const lines: string[] = [];
    const write = t.source.write.bind(t.source);
    t.source.write = async (bytes) => {
      lines.push(String.fromCharCode(...bytes));
      await write(bytes);
    };
    await ok(t.log.setTime(Date.now()));
    await t.record(5);
    const [recording] = await t.recordings();
    await ok(transferRecording(recording, t.transfer({ subject: 'SUBJ-07' })));
    expect(lines.length).toBeGreaterThan(5);
    lines.forEach((line) => expect(line).toMatch(/^([LBE]|T\d+|Q\d+,\d+,\d+|X\d+,[0-9a-f]{8})\n$/));
  });
});

it('splits a recording longer than one hour into sessions', async () => {
  const t = await setup();
  await t.record(10);
  const [recording] = await t.recordings();
  jest.resetModules();
  jest.doMock('../../config/recording', () => ({ ...jest.requireActual('../../config/recording'), MAX_RECORDING_SAMPLES: 200 }));
  // eslint-disable-next-line @typescript-eslint/no-require-imports
  const small = require('../transfer') as { transferRecording: typeof transferRecording };
  const { sessionIds } = await ok(small.transferRecording(recording, t.transfer()));
  expect(sessionIds).toHaveLength(Math.ceil(recording.samples / 200));
  const all = await t.store.list();
  expect(all.reduce((sum: number, s: SessionSummary) => sum + s.sampleCount, 0)).toBe(recording.samples);
  expect(all.map((s) => s.deviceName)).toContain(`Device memory, part 1 of ${sessionIds.length}`);
});

it('ignores a damaged ledger', () => {
  expect(parseLedger('{"1-0000')).toEqual({});
  expect(parseLedger('null')).toEqual({});
  expect(parseLedger('{"1-0000000a":{"sessionIds":[],"checksum":1},"x":{"sessionIds":["a"],"checksum":1},"2-0000000b":null}')).toEqual({});
  expect(parseLedger('{"1-0000000a":{"sessionIds":["a"],"checksum":1}}')).toEqual({ '1-0000000a': { sessionIds: ['a'], checksum: 1 } });
});
