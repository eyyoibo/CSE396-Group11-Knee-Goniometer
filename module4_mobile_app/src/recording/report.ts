/**
 * @file report.ts
 * @brief The report of a session as text or as an Excel workbook.
 *
 * The desktop program makes its reports with the same C code (core/report), so
 * both have the same sheets, results and charts. This file only writes the lines
 * above the results.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { createReport, ReportKind } from '../../modules/session-report';
import { SessionSummary } from './types';

export interface ReportFile {
  fileName: string;
  mimeType: string;
  data: Uint8Array;
}

const FILES = {
  text: { kind: ReportKind.text, ending: '.txt', mimeType: 'text/plain' },
  workbook: {
    kind: ReportKind.workbook,
    ending: '.xlsx',
    mimeType: 'application/vnd.openxmlformats-officedocument.spreadsheetml.sheet',
  },
} as const;

const two = (value: number) => String(value).padStart(2, '0');

function dateAndTime(epochMs: number): string {
  const d = new Date(epochMs);
  return `${d.getFullYear()}-${two(d.getMonth() + 1)}-${two(d.getDate())} `
    + `${two(d.getHours())}:${two(d.getMinutes())}:${two(d.getSeconds())}`;
}

function duration(ms: number): string {
  const s = Math.round(ms / 1000);
  return `${Math.floor(s / 3600)}:${two(Math.floor(s / 60) % 60)}:${two(s % 60)}`;
}

/** One line for each value; a value keeps to its line and is never empty. */
function section(title: string, values: [string, string | null | undefined][]): string {
  const lines = values.map(([label, value]) => `${label}\t${(value ?? '').replace(/\s+/g, ' ').trim() || '-'}\n`);
  return `# ${title}\n${lines.join('')}`;
}

export function reportHeader(session: SessionSummary, personName?: string | null): string {
  const name: [string, string][] = personName?.trim() ? [['Name', personName]] : [];
  return section('Session', [
    ['Profile', session.subject?.trim() || 'Anonymous'],
    ...name,
    ['Task', session.task],
    ['Date and time', dateAndTime(session.startedAt)],
    ['Duration', duration(session.durationMs)],
    ['Recording', session.fileName],
  ]) + section('Device', [['Source', session.deviceName ?? session.sourceKind]]);
}

/**
 * @param csv        The text of the recording.
 * @param personName Written into the report only if it is given.
 */
export async function createSessionReport(
  format: keyof typeof FILES, session: SessionSummary, csv: string, personName?: string | null,
): Promise<ReportFile> {
  const { kind, ending, mimeType } = FILES[format];
  return {
    fileName: session.fileName.replace(/\.csv$/i, '') + ending,
    mimeType,
    data: await createReport(kind, csv, reportHeader(session, personName)),
  };
}
