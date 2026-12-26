/**
 * @file movements.test.tsx
 * @brief The movement library as the user sees it: record, look, try, edit, exchange,
 *        delete; and the camera guide.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { act, fireEvent, screen } from '@testing-library/react-native';
import React from 'react';
import { Alert } from 'react-native';

import { MovementKind, MovementLegs } from '../../../modules/knee-goniometer';
import { CameraGuide } from '../../components/camera/CameraGuide';
import { buildMovement, Movement } from '../../movement/movement';
import { EXAMPLE_ID, MemoryMovementStore } from '../../movement/MovementStore';
import { actAsync, advance, renderWithMotion } from '../../testing/renderWithTelemetry';
import { joined, squats } from '../../testing/squats';
import { pickFile } from '../../utils/pickFile';
import { shareFile } from '../../utils/shareFile';
import { MovementsScreen } from '../MovementsScreen';

jest.mock('../../utils/pickFile', () => ({ pickFile: jest.fn() }));
jest.mock('../../utils/shareFile', () => ({ shareFile: jest.fn(async () => {}) }));

const pick = pickFile as jest.MockedFunction<typeof pickFile>;
const share = shareFile as jest.MockedFunction<typeof shareFile>;
const ID = '0f8fad5b-d9cb-469f-a165-70867728950e';
const OTHER_ID = '7c9e6679-7425-40de-944b-e07fc1f90ae7';

const made = (name: string, id = ID): Movement => buildMovement(joined(squats(3, 80)), {
  id, name, description: 'Feet apart.', kind: MovementKind.auto, legs: MovementLegs.auto, repetitions: 0, holdS: 0,
}).movement as Movement;

const press = async (id: string) => {
  await act(async () => {
    fireEvent.press(screen.getByTestId(id));
  });
  await advance(0);
};
const pressLabel = async (label: string) => {
  await act(async () => {
    fireEvent.press(screen.getByLabelText(label));
  });
  await advance(0);
};
const write = (label: string, text: string) => act(async () => {
  fireEvent.changeText(screen.getByLabelText(label), text);
});
const names = async (store: MemoryMovementStore) => (await store.list()).movements.slice(1).map((m) => m.name);

let alert: jest.SpyInstance;

beforeEach(() => {
  jest.useFakeTimers();
  jest.setSystemTime(new Date(2026, 11, 7, 10, 0, 0));
  jest.clearAllMocks();
  alert = jest.spyOn(Alert, 'alert').mockImplementation(() => {});
});

afterEach(() => {
  jest.useRealTimers();
  jest.restoreAllMocks();
});

async function show(...movements: Movement[]) {
  const store = new MemoryMovementStore();
  for (const movement of movements) {
    await store.create(movement);
  }
  const r = await renderWithMotion(<MovementsScreen store={store} />);
  await advance(0);
  return { ...r, movementStore: store };
}

it('finds movements by their text', async () => {
  await show(made('Deep squat'));
  expect(screen.getByText('Example: squat')).toBeTruthy();
  await write('Search movements', 'DEEP');
  expect(screen.queryByText('Example: squat')).toBeNull();
  expect(screen.getByText('Deep squat')).toBeTruthy();
  await write('Search movements', 'jump');
  expect(screen.getByText('No movement has this text.')).toBeTruthy();
});

it('goes on calmly when the connection is lost during a try', async () => {
  const r = await show();
  await press(`movement-${EXAMPLE_ID}`);
  await press('movement-try');
  await actAsync(() => r.telemetry().connect());
  await actAsync(() => r.source.setManualKnee(0));
  await press('movement-start-device');
  await advance(500);
  await press('try-start');
  await advance(6500);
  expect(screen.getByTestId('try-stop')).toHaveTextContent('Stop');
  await actAsync(() => r.telemetry().disconnect());
  await advance(1600);
  expect(screen.getByTestId('movement-status')).toHaveTextContent('Nothing is measured');
  await press('try-stop');
  await advance(200);
  expect(screen.getByTestId('movement-status')).toHaveTextContent('No repetition was finished');
  expect(screen.getByTestId('try-start')).toBeDisabled();
});

it('records a movement with the simulator and keeps it', async () => {
  const r = await show();
  await press('movement-record');
  expect(screen.getByTestId('movement-status')).toHaveTextContent('Connect the device or start the camera first.');
  await actAsync(() => r.telemetry().connect());
  await actAsync(() => r.source.setManualKnee(0));
  await press('movement-start-device');
  await advance(500);
  expect(screen.getByTestId('movement-status')).toHaveTextContent('Ready to record');
  await press('record-start');
  expect(screen.getByTestId('record-problem')).toHaveTextContent('Give the movement a name.');

  await write('Name', 'Squat ğ');
  await write('Repetitions', '8 x');
  await press('record-start');
  await advance(100);
  expect(screen.getByTestId('countdown')).toHaveTextContent('5');
  await advance(6200);
  expect(screen.getByTestId('movement-status')).toHaveTextContent('Recording');
  for (let i = 0; i <= 90; i += 1) { // three squats of 3 s
    await actAsync(() => r.source.setManualKnee(40 * (1 - Math.cos((2 * Math.PI * i) / 30))));
    await advance(100);
  }
  await advance(1200);

  // Leaving now would lose the recording: the app asks first.
  await pressLabel('Back');
  expect(alert.mock.calls[0].slice(0, 2)).toEqual(['Recording not saved', 'The recorded movement is not saved. Leave it?']);
  expect(screen.getByTestId('record-stop')).toBeTruthy();

  await press('record-stop');
  await advance(100);
  expect(screen.getByTestId('movement-status')).toHaveTextContent('This is what was recorded');
  await press('record-again'); // asks as well
  expect(alert.mock.calls[1][0]).toBe('Recording not saved');
  expect(screen.getByTestId('movement-status')).toHaveTextContent('This is what was recorded');
  await press('record-save');
  await advance(100);
  expect(screen.getByTestId('movement-detail')).toBeTruthy();
  const [, saved] = (await r.movementStore.list()).movements;
  expect([saved.name, saved.kind, saved.repetitions]).toEqual(['Squat ğ', MovementKind.cyclic, 8]);
}, 30_000);

it('counts down to a try, says what is measured and ends it', async () => {
  const r = await show();
  await press(`movement-${EXAMPLE_ID}`);
  expect(screen.queryByTestId('movement-delete')).toBeNull(); // the example stays
  await press('movement-try');
  expect(screen.getByTestId('try-start')).toBeDisabled();
  await actAsync(() => r.telemetry().connect());
  await actAsync(() => r.source.setManualKnee(0));
  await press('movement-start-device');
  await advance(500);
  await press('try-start');
  await advance(2000);
  expect(screen.getByTestId('countdown')).toHaveTextContent('3');
  await advance(5000);
  expect(screen.getByTestId('movement-status')).toHaveTextContent('Now repetition 1 of 5');
  await press('try-stop');
  await advance(100);
  expect(screen.getByTestId('movement-status')).toHaveTextContent('No repetition was finished');
  await pressLabel('Back');
  expect(screen.getByTestId('movement-detail')).toBeTruthy();
});

it('changes the text and refuses a name that is taken', async () => {
  const { movementStore } = await show(made('Squat'), made('Lunge', OTHER_ID));
  await press(`movement-${ID}`);
  await press('movement-edit');
  await write('Name', 'lunge');
  await press('movement-text-save');
  expect(screen.getByText('There is already a movement with this name.')).toBeTruthy();
  await write('Name', 'Deep squat');
  await press('movement-text-save');
  expect(screen.queryByTestId('movement-text')).toBeNull();
  expect(await names(movementStore)).toEqual(['Deep squat', 'Lunge']);

  await press('movement-edit');
  await write('How to do it', 'Slowly');
  await pressLabel('Cancel');
  expect(alert.mock.calls[0][0]).toBe('Changes not saved');
  await act(async () => alert.mock.calls[0][2][1].onPress());
  expect(screen.queryByTestId('movement-text')).toBeNull();
});

it('deletes after a question', async () => {
  const { movementStore } = await show(made('Squat'));
  await press(`movement-${ID}`);
  await press('movement-delete');
  expect(alert.mock.calls[0].slice(0, 2)).toEqual(['Delete movement', 'Delete "Squat"? This cannot be undone.']);
  expect(await names(movementStore)).toEqual(['Squat']);
  await act(async () => alert.mock.calls[0][2][1].onPress());
  expect(await names(movementStore)).toEqual([]);
  expect(screen.queryByTestId('movement-detail')).toBeNull();
});

it('shares a movement as a file that another phone can open', async () => {
  await show(made('Squat'));
  await press(`movement-${ID}`);
  await press('movement-share');
  const [{ fileName, data }] = share.mock.calls[0];
  expect(fileName).toBe('Squat.kgmove');
  await screen.unmount();

  const { movementStore } = await show();
  pick.mockResolvedValue({ name: fileName, data });
  await press('movement-open');
  expect(await names(movementStore)).toEqual(['Squat']);
  expect(screen.getByTestId('movement-detail')).toBeTruthy();
});

it('says why a file cannot be opened, and asks for another name if it is taken', async () => {
  const { movementStore } = await show(made('Squat'));
  pick.mockResolvedValueOnce({ name: 'photo.jpg', data: new Uint8Array(100) });
  await press('movement-open');
  expect(alert.mock.calls[0]).toEqual([
    'This file cannot be used', 'photo.jpg is damaged, or it is not a movement (.kgmove).',
  ]);
  pick.mockResolvedValueOnce({ name: 'a.kgmove', data: made('Squat').toFile() as Uint8Array });
  await press('movement-open');
  expect(alert.mock.calls[1]).toEqual(['The movement was not added', 'This movement was already saved.']);
  pick.mockResolvedValueOnce(null);
  await press('movement-open');
  expect(alert).toHaveBeenCalledTimes(2);

  pick.mockResolvedValueOnce({ name: 'b.kgmove', data: made('Squat', OTHER_ID).toFile() as Uint8Array });
  await press('movement-open');
  expect(screen.getByText('Choose another name')).toBeTruthy();
  await write('Name', 'Squat 2');
  await press('movement-text-save');
  expect(await names(movementStore)).toEqual(['Squat', 'Squat 2']);
});

it('guides to the place of the camera and to the zero of the encoders', async () => {
  await renderWithMotion(<CameraGuide onClose={() => {}} />);
  expect(screen.getByText(/2\.5 to 3 m/)).toBeTruthy();
  expect(screen.getByText(/at least shoulders to feet/)).toBeTruthy();
  await act(async () => {
    fireEvent.press(screen.getByText('Calibration'));
  });
  expect(screen.getByText('Stand with both knees straight and press Zero (Z).')).toBeTruthy();
  expect(screen.getByText('Camera: nothing to set')).toBeTruthy();
});
