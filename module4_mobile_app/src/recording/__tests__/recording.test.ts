/**
 * @file recording.test.ts
 * @brief CSV format, session statistics, downsampling and the recorder.
 */

import { TelemetryData } from '../../protocol/packet';
import { CSV_COLUMNS, csvToSamples, samplesToCsv, sessionId } from '../csv';
import { SessionRecorder } from '../SessionRecorder';
import { DEFAULT_MOTION, simulateKneeAngles } from '../../data/motion';
import { minMaxDecimate } from '../sessionStats';
import { agreementSummary, calculateSummary, legSummary } from '../summary';
import { SessionSample } from '../types';

const sample = (i: number, left = i, right = i / 2): SessionSample => ({
  timestampMs: i * 20,
  seq: i,
  leftCount: Math.round(left / 0.018),
  rightCount: Math.round(right / 0.018),
  leftAngle: left,
  rightAngle: right,
});

const packet = (i: number, left: number, right: number): TelemetryData => ({
  sequenceNumber: i,
  timestampMs: i * 20,
  leftCount: i,
  rightCount: -i,
  leftAngle: left,
  rightAngle: right,
});

describe('session CSV', () => {
  it('uses the same columns as the desktop logger, camera columns included', () => {
    expect(CSV_COLUMNS).toEqual([
      'timestamp_ms', 'seq', 'left_count', 'right_count', 'left_angle', 'right_angle',
      'camera_side', 'camera_angle', 'camera_ankle', 'visibility', 'valid_flag',
    ]);
  });

  it('writes a header and one row per sample with 3-decimal angles', () => {
    const csv = samplesToCsv([sample(0, 0, 0), { ...sample(1), leftAngle: 45.123456, rightAngle: -0.018 }]);
    expect(csv).toBe(
      'timestamp_ms,seq,left_count,right_count,left_angle,right_angle,camera_side,camera_angle,camera_ankle,visibility,valid_flag\n'
      + '0,0,0,0,0.000,0.000,,,,,0\n'
      + '20,1,56,28,45.123,-0.018,,,,,0\n',
    );
  });

  it('writes and reads the camera columns', () => {
    const withCamera: SessionSample = {
      ...sample(2, 30, 31),
      cameraSide: 'left', cameraAngle: 32.4567, cameraAnkle: -4.5, visibility: 0.876, validFlag: 1,
    };
    const csv = samplesToCsv([withCamera]);
    expect(csv.split('\n')[1]).toBe('40,2,1667,1722,30.000,31.000,left,32.457,-4.500,0.876,1');
    expect(csvToSamples(csv)).toEqual([{ ...withCamera, cameraAngle: 32.457 }]);
  });

  it('writes a long session in time order, a negative zero as 0.000 and no value as an empty cell', () => {
    const samples = Array.from({ length: 1300 }, (_, i) => sample(i, -0, Number.NaN));
    const lines = samplesToCsv(samples).split('\n');
    expect(lines).toHaveLength(1302);
    expect(lines[1300]).toBe(`${1299 * 20},1299,0,${samples[1299].rightCount | 0},0.000,,,,,,0`);
    expect(csvToSamples(lines.join('\n')).map((s) => s.seq)).toEqual(samples.map((s) => s.seq));
  });

  it('still reads encoder-only files from older app versions', () => {
    const old = 'timestamp_ms,seq,left_count,right_count,left_angle,right_angle\n0,0,0,0,1.500,2.500\n';
    expect(csvToSamples(old)).toEqual([
      { timestampMs: 0, seq: 0, leftCount: 0, rightCount: 0, leftAngle: 1.5, rightAngle: 2.5 },
    ]);
  });

  it('round-trips through the parser (Windows line endings too)', () => {
    const samples = [sample(0, 10.5, 9.25), sample(1, 99.999, 0)];
    expect(csvToSamples(samplesToCsv(samples).replace(/\n/g, '\r\n'))).toEqual(samples);
  });

  it('rejects files that are not session CSVs', () => {
    expect(() => csvToSamples('a,b,c\n1,2,3\n')).toThrow('unexpected header');
  });

  it('names sessions session_YYYYMMDD_HHMMSS in local time', () => {
    expect(sessionId(new Date(2026, 10, 28, 9, 5, 7).getTime())).toBe('session_20261128_090507');
  });
});

describe('results of libkg', () => {
  const camera = (i: number, angle: number, validFlag: 0 | 1 = 1): SessionSample => (
    { ...sample(i, 10 * i), cameraSide: 'left', cameraAngle: angle, cameraAnkle: 0, visibility: 1, validFlag });

  it('has min, max, mean and ROM of a leg, without invalid values', () => {
    const results = calculateSummary([10, 100, Number.NaN, 40].map((left, i) => sample(i, left, Number.NaN)));
    expect(legSummary(results, 0)).toEqual({ min: 10, max: 100, mean: 50, rom: 90 });
    expect(legSummary(results, 1)).toBeNull();
    expect(legSummary(calculateSummary([]), 0)).toBeNull();
  });

  it('compares the camera with the encoder of the measured leg', () => {
    const stats = agreementSummary(calculateSummary([camera(1, 12), camera(2, 23), camera(3, 99, 0)]));
    expect(stats).toMatchObject({ n: 2, bias: 2.5, peakFlexion: 20, peakDiscrepancy: 3 });
    expect(agreementSummary(calculateSummary([sample(1)]))).toBeNull();
  });
});

describe('minMaxDecimate', () => {
  const left = (s: SessionSample) => s.leftAngle;

  it('returns short series unchanged (as chart points)', () => {
    const samples = [sample(0, 1), sample(1, 2), sample(2, 3)];
    expect(minMaxDecimate(samples, left, 10)).toEqual([
      { timestampMs: 0, value: 1 }, { timestampMs: 20, value: 2 }, { timestampMs: 40, value: 3 },
    ]);
  });

  it('skips invalid values', () => {
    const samples = [sample(0, 1), sample(1, Number.NaN), sample(2, 3)];
    expect(minMaxDecimate(samples, left, 10).map((p) => p.value)).toEqual([1, 3]);
  });

  it('keeps the full range of a long squat session (regression: flat chart)', () => {
    // 10 minutes at 50 Hz: 150 squat cycles of 0..100 degrees.
    const samples = Array.from({ length: 30_000 }, (_, i) => {
      const { left: angle } = simulateKneeAngles(i * 20, DEFAULT_MOTION, () => 0.5);
      return sample(i, angle, 0);
    });
    const points = minMaxDecimate(samples, left, 300);
    const values = points.map((p) => p.value);

    expect(points.length).toBeLessThanOrEqual(300);
    expect(Math.min(...values)).toBeLessThan(1);
    expect(Math.max(...values)).toBeGreaterThan(99);
    // Both valleys and peaks appear throughout, not just at the ends.
    expect(values.filter((v) => v < 10).length).toBeGreaterThan(100);
    expect(values.filter((v) => v > 90).length).toBeGreaterThan(100);
    // Points stay in time order.
    points.slice(1).forEach((p, i) => expect(p.timestampMs).toBeGreaterThan(points[i].timestampMs));
  });
});

describe('SessionRecorder', () => {
  const info = { startedAt: new Date(2026, 10, 28, 14, 0, 0).getTime(), sourceKind: 'mock' as const, deviceName: 'Simulation' };

  it('ignores packets until started', () => {
    const recorder = new SessionRecorder();
    recorder.add(packet(0, 1, 1));
    expect(recorder.isActive).toBe(false);
    expect(recorder.sampleCount).toBe(0);
  });

  it('records packets and builds the summary on finish', () => {
    const recorder = new SessionRecorder();
    recorder.start(info);
    recorder.add(packet(0, 5, 3));
    recorder.add(packet(1, 95, 80));
    recorder.add(packet(2, 50, 40));
    const result = recorder.finish(60_000, 2)!;

    expect(recorder.isActive).toBe(false);
    expect(result.samples).toHaveLength(3);
    expect(result.summary).toMatchObject({
      id: 'session_20261128_140000',
      fileName: 'session_20261128_140000.csv',
      durationMs: 60_000,
      sampleCount: 3,
      sourceKind: 'mock',
      deviceName: 'Simulation',
      lostPackets: 2,
      truncated: false,
      left: { min: 5, max: 95, rom: 90 },
      right: { min: 3, max: 80, rom: 77 },
    });
  });

  it('returns null for an empty session', () => {
    const recorder = new SessionRecorder();
    recorder.start(info);
    expect(recorder.finish(1000, 0)).toBeNull();
  });

  it('stops adding samples at the limit and flags the session', () => {
    const recorder = new SessionRecorder(2);
    recorder.start(info);
    [0, 1, 2, 3].forEach((i) => recorder.add(packet(i, i, i)));
    const result = recorder.finish(1000, 0)!;
    expect(result.samples).toHaveLength(2);
    expect(result.summary.truncated).toBe(true);
  });

  it('discard drops the session', () => {
    const recorder = new SessionRecorder();
    recorder.start(info);
    recorder.add(packet(0, 1, 1));
    recorder.discard();
    expect(recorder.finish(1000, 0)).toBeNull();
  });
});
