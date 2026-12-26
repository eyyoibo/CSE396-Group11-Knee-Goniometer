/**
 * @file report.test.ts
 * @brief The reports through the real C code (WebAssembly).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { createSessionReport, reportHeader } from '../report';
import { SessionSummary } from '../types';

const session: SessionSummary = {
  id: 'session_20261225_101500_KG-01_SQUAT',
  fileName: 'session_20261225_101500_KG-01_SQUAT.csv',
  startedAt: new Date(2026, 11, 25, 10, 15, 0).getTime(),
  durationMs: 61000,
  sampleCount: 200,
  sourceKind: 'mock',
  deviceName: null,
  left: null,
  right: null,
  lostPackets: 0,
  truncated: false,
  subject: 'KG-01',
  task: 'SQUAT',
};

const csv = 'timestamp_ms,seq,left_count,right_count,left_angle,right_angle,'
  + 'camera_side,camera_angle,camera_ankle,visibility,valid_flag\n'
  + Array.from({ length: 200 }, (_, i) => (
    `${1000 + 20 * i},${i},0,0,${(i / 2).toFixed(3)},10.000,left,${(i / 2 + 2).toFixed(3)},,0.900,1\n`
  )).join('');

describe('session report', () => {
  it('writes the text with person, time and results', async () => {
    const { fileName, mimeType, data } = await createSessionReport('text', session, csv, 'Ayşe  Yılmaz\n');
    const text = new TextDecoder().decode(data);
    expect(fileName).toBe('session_20261225_101500_KG-01_SQUAT.txt');
    expect(mimeType).toBe('text/plain');
    expect(text).toMatch(/Name +Ayşe Yılmaz\r\n/);
    expect(text).toMatch(/Date and time +2026-12-25 10:15:00\r\n/);
    expect(text).toMatch(/Duration +0:01:01\r\n/);
    expect(text).toMatch(/Range of motion \(deg\) +99\.50 +0\.00\r\n/);
    expect(text).toMatch(/RMSE \(deg\) +2\.00/);
  });

  it('writes a workbook with two sheets and two charts', async () => {
    const { fileName, data } = await createSessionReport('workbook', session, csv);
    const names = new TextDecoder('latin1').decode(data);
    expect(fileName.endsWith('.xlsx')).toBe(true);
    expect(names.startsWith('PK')).toBe(true);
    ['xl/worksheets/sheet2.xml', 'xl/charts/chart1.xml', 'xl/charts/chart2.xml'].forEach((name) => (
      expect(names).toContain(name)
    ));
  });

  it('leaves the name out unless it is given', () => {
    expect(reportHeader(session)).not.toContain('Name\t');
    expect(reportHeader({ ...session, subject: '', task: null })).toContain('Profile\tAnonymous\nTask\t-\n');
  });

  it('says why a damaged recording has no report', async () => {
    await expect(createSessionReport('text', session, 'nonsense')).rejects.toThrow('not a recording');
    await expect(createSessionReport('text', session, csv)).resolves.toBeDefined(); // still usable
  });
});
