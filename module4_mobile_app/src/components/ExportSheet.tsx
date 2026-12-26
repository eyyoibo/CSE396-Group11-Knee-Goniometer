/**
 * @file ExportSheet.tsx
 * @brief Export of a session: the CSV file, or a report as text or Excel.
 *
 * The choices and their texts are those of the desktop's export dialog.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { useState } from 'react';

import { createSessionReport } from '../recording/report';
import { SessionSummary } from '../recording/types';
import { usePeople } from '../state/PeopleContext';
import { useTelemetry } from '../state/TelemetryContext';
import { shareFile, SharedFile } from '../utils/shareFile';
import { Notice, ToggleRow } from './ui/primitives';
import { RadioList, Sheet } from './ui/Sheet';

type Format = 'workbook' | 'text' | 'csv';

const FORMATS: { value: Format; label: string; hint: string }[] = [
  { value: 'workbook', label: 'Excel', hint: 'With data, results and charts' },
  { value: 'text', label: 'Text', hint: 'A report with results and data' },
  { value: 'csv', label: 'CSV', hint: 'The recording as it is' },
];

export const ExportSheet: React.FC<{ session: SessionSummary; onClose: () => void }> = ({ session, onClose }) => {
  const { sessionStore } = useTelemetry();
  const { profiles } = usePeople();
  const [format, setFormat] = useState<Format>('workbook');
  const [withName, setWithName] = useState(true);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const name = profiles.find((p) => p.id === session.profileId)?.name ?? '';

  const run = async () => {
    setBusy(true);
    setError(null);
    try {
      const csv = await sessionStore.loadCsv(session.id);
      const file: SharedFile = format === 'csv'
        ? { fileName: session.fileName, mimeType: 'text/csv', data: new TextEncoder().encode(csv) }
        : await createSessionReport(format, session, csv, withName && name !== '' ? name : null);
      await shareFile(file);
      onClose();
    } catch (e) {
      setError(e instanceof Error ? e.message : String(e));
      setBusy(false);
    }
  };

  return (
    <Sheet title="Export recording" onClose={onClose} testID="export-sheet"
      action={{ label: 'Export', onPress: run, busy, testID: 'export-run' }}>
      <RadioList options={FORMATS} value={format} onChange={setFormat} />
      {name !== '' && (
        <ToggleRow
          label="Write the name of the person into the report"
          hint="Text and Excel only. Without it the report contains the code of the person."
          value={withName && format !== 'csv'}
          onChange={setWithName}
          disabled={format === 'csv'}
        />
      )}
      {error !== null && <Notice tone="bad" text={error} />}
    </Sheet>
  );
};
