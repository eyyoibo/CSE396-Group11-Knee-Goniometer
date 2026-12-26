/**
 * @file library.test.ts
 * @brief Movements, their texts and the store of the library.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import * as FileSystem from 'expo-file-system';

import {
  Advice, BuildResult, Built, Info, Match, MOVEMENT_FILE_CAPACITY, MovementKind, MovementLegs, Status,
} from '../../../modules/knee-goniometer';
import type { Disk } from '../../testing/fakeFileSystem';
import { joined, squats } from '../../testing/squats';
import { buildMovement, checkText, exampleMovement, Movement, movementFromFile } from '../movement';
import {
  EXAMPLE_ID, FileMovementStore, isNameFree, MemoryMovementStore, sharedFileName, textProblem,
} from '../MovementStore';
import { adviceText, buildProblem, facts, matchText, scoreText, summaryText } from '../movementText';

jest.mock('expo-file-system', () => jest.requireActual('../../testing/fakeFileSystem').fakeFileSystem());

const { disk } = FileSystem as unknown as { disk: Disk };
const FOLDER = 'file:///Doğan app/files/movements';
const ID_A = '0f8fad5b-d9cb-469f-a165-70867728950e';
const ID_B = '7c9e6679-7425-40de-944b-e07fc1f90ae7';

function made(name: string, id = ID_A, camera = false): Movement {
  const { movement, result } = buildMovement(joined(squats(4, 80, { camera })), {
    id, name, description: 'Slowly.', kind: MovementKind.auto, legs: MovementLegs.auto, repetitions: 0, holdS: 0,
  });
  expect(result).toBe(BuildResult.ok);
  return movement as Movement;
}

describe('a movement', () => {
  it('knows the values of its recording', () => {
    const movement = made('Çömelme ğ');
    expect([movement.name, movement.description, movement.kind, movement.repetitions])
      .toEqual(['Çömelme ğ', 'Slowly.', MovementKind.cyclic, 4]);
    expect(movement.durationS).toBeCloseTo(3, 0);
    expect(movement.sitting).toBe(false);
    expect(movement.checkedByCamera).toBe(false);
    expect(made('x', ID_A, true).checkedByCamera).toBe(true);
    expect(summaryText(movement)).toBe(`Down and up again, 4 × ${movement.durationS.toFixed(1)} s`);
    expect(facts(movement)).toEqual(expect.arrayContaining([
      'Do it 4 times', 'Knee bent up to: left 80°, right 80°', 'Average of 4 recorded repetitions, knees from the device',
      'Without camera check: at most 6.0 of 10',
    ]));
  });

  it('goes into a file and back, a damaged file does not', () => {
    const movement = made('Squat');
    const file = movement.toFile() as Uint8Array;
    const copy = movementFromFile(file) as Movement;
    expect([copy.id, copy.name, copy.description]).toEqual([ID_A, 'Squat', 'Slowly.']);
    copy.info.forEach((value, i) => expect(Math.abs(value - movement.info[i])).toBeLessThan(0.01)); // two decimals in the file
    expect(movementFromFile(file.subarray(0, file.length / 2))).toBeNull();
    expect(movementFromFile(new Uint8Array(0))).toBeNull();
    expect(movementFromFile(new Uint8Array(MOVEMENT_FILE_CAPACITY + 1))).toBeNull();
  });

  it('refuses texts that cannot be saved', () => {
    expect(checkText('Squat', 'Feet apart.\nSlowly.')).toBe(Status.ok);
    expect(checkText(' ', '')).toBe(Status.size);
    expect(checkText('x'.repeat(121), '')).toBe(Status.size);
    expect(checkText('a\0b', '')).toBe(Status.format);
    expect(textProblem(Status.ok, 'a')).toBeNull();
    expect(textProblem(Status.size, ' ')).toBe('Enter a name.');
    expect(textProblem(Status.size, 'long')).toBe('The text is too long.');
    expect(textProblem(Status.format, 'a')).toBe('The text has characters that cannot be saved.');
  });

  it('has the sentences of the desktop program', () => {
    expect(scoreText(87.4)).toBe('8.7');
    expect(scoreText(130)).toBe('10.0');
    expect(adviceText(Advice.bendDeeper, 12.4)).toBe('Bend your knees about 12° more.');
    expect(adviceText(Advice.slower, 0)).toBe('Slower: take about 0.1 s longer.');
    Object.values(Advice).forEach((kind) => expect(adviceText(kind, 5)).not.toBe(''));
    expect(matchText(Match.notChecked, exampleMovement()))
      .toBe('Movement not checked, it was recorded without a camera: at most 6.0 of 10');
    expect(matchText(Match.notChecked, made('x', ID_A, true)))
      .toBe('Movement not checked, the camera was off or did not see you: at most 6.0 of 10');
    const report = new Float64Array(Built.values);
    Object.values(BuildResult).filter((r) => r !== BuildResult.ok)
      .forEach((result) => expect(buildProblem(result, report)).not.toBe(''));
  });

  it('gets a file name that says nothing about a person and is allowed everywhere', () => {
    expect(sharedFileName(made('Squat: 1/2 "slow"'))).toBe('Squat 1 2 slow.kgmove');
    expect(sharedFileName(made('Çömelme ğ'))).toBe('Çömelme ğ.kgmove');
    expect(sharedFileName(made('...'))).toBe('movement.kgmove');
  });
});

describe.each([['files', () => new FileMovementStore()], ['memory', () => new MemoryMovementStore()]])('store in %s', (_, make) => {
  beforeEach(() => disk.clear());

  it('keeps movements sorted behind the example', async () => {
    const store = make();
    expect((await store.list()).movements.map((m) => m.id)).toEqual([EXAMPLE_ID]);
    await store.create(made('b'));
    await store.create(made('A', ID_B));
    expect((await store.list()).movements.slice(1).map((m) => m.name)).toEqual(['A', 'b']);
  });

  it('refuses a name or a movement twice', async () => {
    const store = make();
    await store.create(made('Squat'));
    await expect(store.create(made('Squat'))).rejects.toThrow('This movement was already saved.');
    await expect(store.create(made(' SQUAT', ID_B))).rejects.toThrow('There is already a movement with this name.');
    expect(isNameFree((await store.list()).movements, 'squat', ID_A)).toBe(true);
  });

  it('changes texts and counts the version', async () => {
    const store = make();
    await store.create(made('Squat'));
    await store.setText(ID_A, 'Deep squat', '');
    const [, movement] = (await store.list()).movements;
    expect([movement.name, movement.description, movement.info[Info.version]]).toEqual(['Deep squat', '', 2]);
    await expect(store.setText(ID_A, ' ', '')).rejects.toThrow('Enter a name.');
    await expect(store.setText(ID_B, 'x', '')).rejects.toThrow('does not exist any more');
    await expect(store.setText(EXAMPLE_ID, 'x', '')).rejects.toThrow('The example cannot be changed.');
  });

  it('deletes, but not the example', async () => {
    const store = make();
    await store.create(made('Squat'));
    await store.remove(ID_A);
    expect((await store.list()).movements).toHaveLength(1);
    await expect(store.remove(ID_A)).rejects.toThrow('does not exist any more');
    await expect(store.remove(EXAMPLE_ID)).rejects.toThrow('The example cannot be deleted.');
  });
});

describe('the files of the store', () => {
  beforeEach(() => disk.clear());

  it('are named by the id, without the name of the movement', async () => {
    await new FileMovementStore().create(made('Squat'));
    expect([...disk.keys()]).toEqual([`${FOLDER}/${ID_A}.kgmove`]);
  });

  it('are left out with the reason if they are damaged or renamed, and not deleted', async () => {
    const store = new FileMovementStore();
    await store.create(made('Squat'));
    const good = disk.get(`${FOLDER}/${ID_A}.kgmove`) as Uint8Array;
    disk.set(`${FOLDER}/${ID_B}.kgmove`, good);
    disk.set(`${FOLDER}/broken.kgmove`, good.slice(0, 50));
    disk.set(`${FOLDER}/huge.kgmove`, new Uint8Array(MOVEMENT_FILE_CAPACITY + 1));
    const { movements, problems } = await store.list();
    expect(movements.map((m) => m.id)).toEqual([EXAMPLE_ID, ID_A]);
    expect([...problems].sort()).toEqual([
      `${ID_B}.kgmove was left out: the file was renamed.`, 'broken.kgmove was left out: the file is damaged.',
      'huge.kgmove was left out: the file is damaged.',
    ].sort());
    expect(disk.size).toBe(4);
  });
});
