/**
 * @file metadata.ts
 * @brief The JSON file beside a recording: person, task, start, settings and results.
 *
 * The format is that of the desktop program (module2_desktop/src/session/
 * session_store.cpp). It holds the code of the person but never the name.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { SideIndex, Summary } from '../../modules/knee-goniometer';
import { DeviceSettings } from '../protocol/deviceCommands';
import { CameraSettings } from '../settings/settings';
import { calculateSummary } from './summary';
import { SessionSample, SessionSummary } from './types';

const SCHEMA = 1;

/** How a session was recorded; known only when it is saved. */
export interface SessionDetails {
  device?: DeviceSettings;
  camera?: CameraSettings & { source: string };
}

/** JSON has no NaN; null means "no value". */
const value = (x: number) => (Number.isFinite(x) ? x : null);

function summaryJson(samples: readonly SessionSample[]) {
  const s = calculateSummary(samples);
  const side = s[Summary.cameraSide];
  const leg = (place: number) => ({
    values: s[place],
    min: value(s[place + 1]),
    max: value(s[place + 2]),
    mean: value(s[place + 3]),
    rom: value(s[place + 4]),
    cameraPairs: s[place + 5],
  });
  const [pairs, mae, rmse, bias, sd, upperLoa, lowerLoa, peakFlexion, peakDiscrepancy, peakAbsDiscrepancy] = (
    Array.from(s.subarray(Summary.agreement, Summary.values), value)
  );
  return {
    rows: s[Summary.rows],
    durationS: s[Summary.durationS],
    rateHz: value(s[Summary.rateHz]),
    lostPackets: s[Summary.lost],
    lossPercent: s[Summary.lossPercent],
    restarts: s[Summary.restarts],
    left: leg(Summary.legs),
    right: leg(Summary.legs + 6),
    agreement: {
      pairs, mae, rmse, bias, sd, upperLoa, lowerLoa, peakFlexion, peakDiscrepancy, peakAbsDiscrepancy,
      leg: side === SideIndex.left ? 'left' : side === SideIndex.right ? 'right' : '',
    },
  };
}

const two = (n: number) => String(Math.floor(Math.abs(n))).padStart(2, '0');

/** Local time with its distance from UTC: 2026-12-25T10:15:00+03:00. */
export function isoLocal(epochMs: number): string {
  const d = new Date(epochMs);
  const offset = -d.getTimezoneOffset();
  return `${d.getFullYear()}-${two(d.getMonth() + 1)}-${two(d.getDate())}T${two(d.getHours())}:${two(d.getMinutes())}`
    + `:${two(d.getSeconds())}${offset < 0 ? '-' : '+'}${two(offset / 60)}:${two(offset % 60)}`;
}

export function metadataJson(session: SessionSummary, samples: readonly SessionSample[], details: SessionDetails = {}): string {
  const { device, camera } = details;
  return `${JSON.stringify({
    schema: SCHEMA,
    file: session.fileName,
    complete: true,
    profile: session.profileId ? { id: session.profileId, code: session.subject ?? '' } : null,
    task: session.task ?? '',
    start: isoLocal(session.startedAt),
    ...(device === undefined ? {} : {
      device: {
        port: session.deviceName ?? '',
        rateHz: device.rateHz,
        filterNs: device.filterNs,
        ratio: device.ratio,
        leftDirection: device.leftDirection,
        rightDirection: device.rightDirection,
        clamp: device.clamp,
      },
    }),
    ...(camera === undefined ? {} : {
      camera: {
        source: camera.source,
        leg: camera.legMode,
        latencyMs: camera.latencyMs,
        smoothing: camera.smoothing,
        exposure: '',
        backend: camera.model,
        rotation: 0,
      },
    }),
    summary: summaryJson(samples),
  }, null, 4)}\n`;
}

/** Person and task of a metadata file; empty values if there is none to read. */
export function readMetadata(text: string): Pick<SessionSummary, 'subject' | 'task' | 'profileId'> {
  const word = (x: unknown) => (typeof x === 'string' && x !== '' ? x : null);
  try {
    const json = JSON.parse(text) as { profile?: { id?: unknown; code?: unknown } | null; task?: unknown };
    return { subject: word(json.profile?.code), profileId: word(json.profile?.id), task: word(json.task) };
  } catch {
    return { subject: null, profileId: null, task: null };
  }
}
