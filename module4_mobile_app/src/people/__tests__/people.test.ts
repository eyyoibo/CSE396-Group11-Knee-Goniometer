/**
 * @file people.test.ts
 * @brief Profiles: checks of the form, the JSON file and the two stores.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import * as FileSystem from 'expo-file-system';

import type { Disk } from '../../testing/fakeFileSystem';
import { NEW_PROFILE, Profile, profileFromJson, profileTitle, profileToJson, validateProfile } from '../profile';
import { FileProfileStore, MemoryProfileStore, ProfileStore } from '../ProfileStore';

jest.mock('expo-file-system', () => jest.requireActual('../../testing/fakeFileSystem').fakeFileSystem());

const { disk } = FileSystem as unknown as { disk: Disk };
const FOLDER = 'file:///Doğan app/files/profiles';

const AYSE: Profile = {
  ...NEW_PROFILE,
  code: ' KG-01 ',
  name: 'Ayşe Yılmaz',
  birthYear: 1998,
  sex: 'female',
  thighCm: 42.5,
  affectedSide: 'left',
  notes: 'After surgery\n',
};

describe('validateProfile', () => {
  const problem = (change: Partial<Profile>, others: Profile[] = []) => validateProfile({ ...AYSE, ...change }, others);

  it('accepts a complete and a minimal profile', () => {
    expect(problem({})).toEqual({});
    expect(validateProfile({ ...NEW_PROFILE, code: 'A' }, [])).toEqual({});
  });

  it.each([
    [{ code: '  ' }, { code: 'Enter a code, for example SUBJ_01.' }],
    [{ code: 'x'.repeat(41) }, { code: 'The code can have at most 40 characters.' }],
    [{ code: 'a/b' }, { code: expect.stringContaining('The code cannot contain') }],
    [{ code: 'a.' }, { code: expect.stringContaining('end with a full stop') }],
    [{ name: 'x'.repeat(101) }, { name: 'The name can have at most 100 characters.' }],
    [{ birthYear: 1899 }, { birthYear: expect.stringMatching(/^The birth year must be between 1900 and \d{4}\.$/) }],
    [{ heightCm: 251 }, { heightCm: 'Height must be between 50 and 250 cm.' }],
    [{ weightKg: 9 }, { weightKg: 'Weight must be between 10 and 350 kg.' }],
    [{ thighCm: 5 }, { thighCm: 'Thigh length must be between 10 and 80 cm.' }],
    [{ shankCm: 81 }, { shankCm: 'Shank length must be between 10 and 80 cm.' }],
    [{ notes: 'x'.repeat(4001) }, { notes: 'The notes can have at most 4000 characters.' }],
  ] as [Partial<Profile>, object][])('refuses %j', (change, expected) => {
    expect(problem(change)).toEqual(expected);
  });

  it('refuses the code of another person, whatever its case', () => {
    const other = { ...NEW_PROFILE, id: 'other', code: 'kg-01' };
    expect(problem({}, [other])).toEqual({ code: 'Another profile already has this code.' });
    expect(problem({ id: 'other' }, [other])).toEqual({});
  });
});

describe('the JSON file', () => {
  it('keeps every field and leaves out numbers that were not given', () => {
    const profile = { ...AYSE, id: 'x', code: 'KG-01', createdAt: Date.UTC(2026, 11, 25, 10) };
    const text = profileToJson(profile);
    expect(JSON.parse(text)).toEqual({
      schema: 1, id: 'x', code: 'KG-01', name: 'Ayşe Yılmaz', sex: 'female', affectedSide: 'left',
      notes: 'After surgery\n', createdAt: '2026-12-25T10:00:00.000Z', birthYear: 1998, thighCm: 42.5,
    });
    expect(profileFromJson(text, 'x')).toEqual(profile);
  });

  it('refuses damaged files and files of a newer version', () => {
    ['', '[]', 'null', '{"schema": 2, "code": "A"}', '{"schema": 1, "code": " "}'].forEach((text) => {
      expect(profileFromJson(text, 'x')).toBeNull();
    });
    expect(profileFromJson('{"schema": 1, "code": "A", "sex": "?", "heightCm": "tall"}', 'x'))
      .toEqual({ ...NEW_PROFILE, id: 'x', code: 'A' });
  });

  it('shows the code first', () => {
    expect(profileTitle({ code: 'KG-01', name: 'Ayşe' })).toBe('KG-01, Ayşe');
    expect(profileTitle({ code: 'KG-01', name: '' })).toBe('KG-01');
  });
});

describe.each<[string, () => ProfileStore]>([
  ['FileProfileStore', () => new FileProfileStore()],
  ['MemoryProfileStore', () => new MemoryProfileStore()],
])('%s', (_, create) => {
  beforeEach(() => disk.clear());

  it('creates, sorts, changes and deletes', async () => {
    const store = create();
    const b = await store.save({ ...NEW_PROFILE, code: 'b' });
    const a = await store.save(AYSE);
    expect(a).toMatchObject({ code: 'KG-01', notes: 'After surgery' });
    expect(a.id).toMatch(/^[0-9a-f-]{36}$/);
    await store.save({ ...NEW_PROFILE, code: 'A' });
    expect((await store.list()).profiles.map((p) => p.code)).toEqual(['A', 'b', 'KG-01']);

    await store.save({ ...b, code: 'C' });
    await expect(store.save({ ...b, code: 'kg-01' })).rejects.toThrow('already has this code');
    await store.remove(a.id);
    expect((await store.list()).profiles.map((p) => p.code)).toEqual(['A', 'C']);
    await expect(store.save(a)).rejects.toThrow('does not exist any more');
  });
});

describe('FileProfileStore files', () => {
  beforeEach(() => disk.clear());

  it('never puts the code or the name into a path', async () => {
    const { id } = await new FileProfileStore().save(AYSE);
    expect([...disk.keys()]).toEqual([`${FOLDER}/${id}/profile.json`]);
  });

  it('leaves a damaged file alone and reports it', async () => {
    const store = new FileProfileStore();
    const { id } = await store.save(AYSE);
    const path = `${FOLDER}/${id}/profile.json`;
    disk.set(path, new TextEncoder().encode('{'));
    const list = await store.list();
    expect(list.profiles).toEqual([]);
    expect(list.problems).toEqual([expect.stringContaining('damaged or from a newer version')]);
    expect(disk.has(path)).toBe(true);
  });

  it('does not delete anything for an id that is none', async () => {
    await expect(new FileProfileStore().remove('../sessions')).rejects.toThrow();
  });
});
