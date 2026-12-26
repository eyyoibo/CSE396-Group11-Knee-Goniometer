/**
 * @file metadata.test.ts
 * @brief The JSON file beside a recording: format of the desktop, no name, no NaN.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { DEFAULT_DEVICE_SETTINGS } from '../../protocol/deviceCommands';
import { DEFAULT_SETTINGS } from '../../settings/settings';
import { isoLocal, metadataJson, readMetadata } from '../metadata';
import { SessionSample, SessionSummary } from '../types';

const SESSION: SessionSummary = {
  id: 'session_20261225_101500_KG-01_SQUAT',
  fileName: 'session_20261225_101500_KG-01_SQUAT.csv',
  startedAt: new Date(2026, 11, 25, 10, 15).getTime(),
  durationMs: 1980,
  sampleCount: 100,
  sourceKind: 'mock',
  deviceName: 'Simulation',
  left: null,
  right: null,
  lostPackets: 0,
  truncated: false,
  subject: 'KG-01',
  profileId: 'b7c1',
  task: 'SQUAT',
};

const SAMPLES: SessionSample[] = Array.from({ length: 100 }, (_, i) => ({
  timestampMs: i * 20, seq: i, leftCount: 0, rightCount: 0, leftAngle: i, rightAngle: 10,
  cameraSide: 'left', cameraAngle: i + 2, cameraAnkle: 0, visibility: 0.9, validFlag: 1,
}));

describe('metadataJson', () => {
  it('writes the fields of the desktop program', () => {
    const json = JSON.parse(metadataJson(SESSION, SAMPLES, {
      device: DEFAULT_DEVICE_SETTINGS,
      camera: { ...DEFAULT_SETTINGS.camera, source: 'simulated' },
    }));
    expect(Object.keys(json)).toEqual(['schema', 'file', 'complete', 'profile', 'task', 'start', 'device', 'camera', 'summary']);
    expect(json).toMatchObject({
      schema: 1, file: SESSION.fileName, complete: true, profile: { id: 'b7c1', code: 'KG-01' }, task: 'SQUAT',
      start: expect.stringMatching(/^2026-12-25T10:15:00[+-]\d\d:\d\d$/),
      device: { port: 'Simulation', rateHz: DEFAULT_DEVICE_SETTINGS.rateHz },
      camera: { source: 'simulated' },
    });
    expect(json.summary).toMatchObject({
      rows: 100, durationS: 1.98, rateHz: 50, lostPackets: 0, restarts: 0,
      left: { values: 100, min: 0, max: 99, rom: 99 },
      right: { min: 10, max: 10, rom: 0 },
      agreement: { mae: 2, bias: 2, leg: 'left', peakFlexion: 99 },
    });
  });

  it('writes null for what is unknown, and nothing for a person who was not chosen', () => {
    const text = metadataJson({ ...SESSION, profileId: null, subject: null, task: null }, []);
    const json = JSON.parse(text);
    expect(json.profile).toBeNull();
    expect(json.device).toBeUndefined();
    expect(json.summary.left.max).toBeNull();
    expect(json.summary.agreement).toMatchObject({ pairs: 0, mae: null, leg: '' });
    expect(text).not.toContain('NaN');
  });

  it('is read back for a rebuilt index', () => {
    expect(readMetadata(metadataJson(SESSION, SAMPLES))).toEqual({ subject: 'KG-01', profileId: 'b7c1', task: 'SQUAT' });
    expect(readMetadata('damaged')).toEqual({ subject: null, profileId: null, task: null });
  });

  it('writes the distance from UTC', () => {
    const shift = jest.spyOn(Date.prototype, 'getTimezoneOffset').mockReturnValue(-330);
    expect(isoLocal(SESSION.startedAt)).toMatch(/\+05:30$/);
    shift.mockReturnValue(210);
    expect(isoLocal(SESSION.startedAt)).toMatch(/-03:30$/);
    shift.mockRestore();
  });
});
