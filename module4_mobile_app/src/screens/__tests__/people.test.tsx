/**
 * @file people.test.tsx
 * @brief The people dialog: errors beside the fields, choosing, changing, deleting.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { act, fireEvent, screen } from '@testing-library/react-native';
import React from 'react';
import { Alert } from 'react-native';

import { PersonRow } from '../../components/PeopleDialog';
import { NEW_PROFILE } from '../../people/profile';
import { renderWithTelemetry } from '../../testing/renderWithTelemetry';

const press = (node: Parameters<typeof fireEvent.press>[0]) => act(async () => {
  fireEvent.press(node);
});
const write = (label: string, text: string) => act(async () => {
  fireEvent.changeText(screen.getByLabelText(label), text);
});

afterEach(() => jest.restoreAllMocks());

it('shows what is wrong beside the field and saves with a decimal comma', async () => {
  const r = await renderWithTelemetry(<PersonRow />);
  expect(screen.getByText('Nobody (anonymous)')).toBeTruthy();
  await press(screen.getByTestId('person-row'));
  await press(screen.getByTestId('person-new'));
  await write('Year of birth', 'long ago');
  await write('Height', '9');
  await press(screen.getByTestId('person-save'));
  expect(screen.getByText('Enter a code, for example SUBJ_01.')).toBeTruthy();
  expect(screen.getByText('Enter a year, for example 1998.')).toBeTruthy();
  expect(screen.getByText('Height must be between 50 and 250 cm.')).toBeTruthy();

  await write('Code', 'KG-01');
  await write('Year of birth', '1998');
  await write('Height', '170,5');
  await press(screen.getByText('Left'));
  await press(screen.getByTestId('person-save'));
  expect((await r.people.list()).profiles).toEqual([
    expect.objectContaining({ code: 'KG-01', birthYear: 1998, heightCm: 170.5, affectedSide: 'left' }),
  ]);
  expect(r.telemetry().settings).toMatchObject({ subject: 'KG-01' });
});

it('asks before changes are lost', async () => {
  const alert = jest.spyOn(Alert, 'alert').mockImplementation(() => {});
  await renderWithTelemetry(<PersonRow />);
  await press(screen.getByTestId('person-row'));
  await press(screen.getByTestId('person-new'));
  await press(screen.getByLabelText('Back')); // nothing was entered
  expect(alert).not.toHaveBeenCalled();
  await press(screen.getByTestId('person-new'));
  await write('Code', 'KG-01');
  await press(screen.getByLabelText('Back'));
  expect(alert.mock.calls[0][0]).toBe('Changes not saved');
  expect(screen.getByLabelText('Code')).toHaveProp('value', 'KG-01');
  await act(async () => alert.mock.calls[0][2]?.[1].onPress?.());
  expect(screen.getByTestId('people')).toBeTruthy();
});

it('chooses, renames and deletes a person with the recordings', async () => {
  const alert = jest.spyOn(Alert, 'alert').mockImplementation(() => {});
  const r = await renderWithTelemetry(<PersonRow />);
  const person = await r.people.save({ ...NEW_PROFILE, code: 'KG-01', name: 'Ayşe' });
  await r.store.save({
    id: 'session_20261225_101500_KG-01', fileName: 'session_20261225_101500_KG-01.csv', startedAt: 1, durationMs: 0,
    sampleCount: 0, sourceKind: 'mock', deviceName: '', left: null, right: null, lostPackets: 0, truncated: false,
    subject: 'KG-01', profileId: person.id,
  }, []);
  await r.reloadPeople();
  await press(screen.getByTestId('person-row'));
  await press(screen.getByRole('radio', { name: 'KG-01' }));
  expect(screen.getByText('KG-01, Ayşe')).toBeTruthy();

  await press(screen.getByTestId('person-row'));
  await press(screen.getByLabelText('Edit KG-01'));
  await write('Code', 'KG-02');
  await press(screen.getByTestId('person-save'));
  expect(r.telemetry().settings).toMatchObject({ profileId: person.id, subject: 'KG-02' });

  await press(screen.getByLabelText('Edit KG-02'));
  await press(screen.getByTestId('person-delete'));
  expect(alert.mock.calls[0][0]).toBe('Delete KG-02 and 1 recording?');
  await act(async () => alert.mock.calls[0][2]?.[1].onPress?.());
  expect(await r.store.list()).toEqual([]);
  expect(r.telemetry().settings).toMatchObject({ profileId: null, subject: '' });
});
