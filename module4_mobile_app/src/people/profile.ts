/**
 * @file profile.ts
 * @brief A person who is measured: the fields, their limits and the JSON file.
 *
 * File, limits and messages are those of the desktop program
 * (module2_desktop/src/session/profile_store.cpp), so both can read a profile.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

export const SEXES = ['', 'female', 'male', 'other'] as const;
export const AFFECTED_SIDES = ['', 'none', 'left', 'right', 'both'] as const;

export type Sex = (typeof SEXES)[number];
export type AffectedSide = (typeof AFFECTED_SIDES)[number];

export type NumberKey = 'heightCm' | 'weightKg' | 'thighCm' | 'shankCm';

export interface Profile {
  /** UUID; empty until the profile is saved. */
  id: string;
  /** Short name without the person's identity; part of the file names. */
  code: string;
  name: string;
  birthYear: number | null;
  sex: Sex;
  heightCm: number | null;
  weightKg: number | null;
  thighCm: number | null;
  shankCm: number | null;
  affectedSide: AffectedSide;
  notes: string;
  /** Epoch ms. */
  createdAt: number;
}

export const NEW_PROFILE: Profile = {
  id: '',
  code: '',
  name: '',
  birthYear: null,
  sex: '',
  heightCm: null,
  weightKg: null,
  thighCm: null,
  shankCm: null,
  affectedSide: '',
  notes: '',
  createdAt: 0,
};

/** The numbers of the form with their limits. */
export const NUMBERS: { key: NumberKey; label: string; unit: string; low: number; high: number }[] = [
  { key: 'heightCm', label: 'Height', unit: 'cm', low: 50, high: 250 },
  { key: 'weightKg', label: 'Weight', unit: 'kg', low: 10, high: 350 },
  { key: 'thighCm', label: 'Thigh length', unit: 'cm', low: 10, high: 80 },
  { key: 'shankCm', label: 'Shank length', unit: 'cm', low: 10, high: 80 },
];

const SCHEMA = 1;
const MAX_CODE = 40;
const MAX_NAME = 100;
const MAX_NOTES = 4000;

export type FieldErrors = Partial<Record<'code' | 'name' | 'birthYear' | 'notes' | NumberKey, string>>;

export const cleanedProfile = (p: Profile): Profile => ({
  ...p, code: p.code.trim(), name: p.name.trim(), notes: p.notes.trim(),
});

/** What is wrong with each field; empty if the profile can be saved. */
export function validateProfile(input: Profile, others: readonly Profile[]): FieldErrors {
  const profile = cleanedProfile(input);
  const thisYear = new Date().getFullYear();
  const errors: FieldErrors = {};
  if (profile.code === '') {
    errors.code = 'Enter a code, for example SUBJ_01.';
  } else if (profile.code.length > MAX_CODE) {
    errors.code = `The code can have at most ${MAX_CODE} characters.`;
  } else if (/[<>:"/\\|?*\p{Cc}]/u.test(profile.code) || profile.code.endsWith('.')) {
    errors.code = 'The code cannot contain < > : " / \\ | ? * or end with a full stop, because it is part of the file names.';
  } else if (others.some((o) => o.id !== profile.id && o.code.toLowerCase() === profile.code.toLowerCase())) {
    errors.code = 'Another profile already has this code.';
  }
  if (profile.name.length > MAX_NAME) {
    errors.name = `The name can have at most ${MAX_NAME} characters.`;
  }
  const year = profile.birthYear;
  if (year !== null && !(Number.isInteger(year) && year >= 1900 && year <= thisYear)) {
    errors.birthYear = `The birth year must be between 1900 and ${thisYear}.`;
  }
  NUMBERS.forEach(({ key, label, unit, low, high }) => {
    const value = profile[key];
    if (value !== null && !(value >= low && value <= high)) {
      errors[key] = `${label} must be between ${low} and ${high} ${unit}.`;
    }
  });
  if (profile.notes.length > MAX_NOTES) {
    errors.notes = `The notes can have at most ${MAX_NOTES} characters.`;
  }
  return errors;
}

export function profileToJson(profile: Profile): string {
  const json: Record<string, unknown> = {
    schema: SCHEMA,
    id: profile.id,
    code: profile.code,
    name: profile.name,
    sex: profile.sex,
    affectedSide: profile.affectedSide,
    notes: profile.notes,
    createdAt: new Date(profile.createdAt).toISOString(),
  };
  (['birthYear', ...NUMBERS.map((n) => n.key)] as const).forEach((key) => {
    if (profile[key] !== null) {
      json[key] = profile[key];
    }
  });
  return `${JSON.stringify(json, null, 4)}\n`;
}

/** The profile of a file, or null if the file is damaged or from a newer version. */
export function profileFromJson(text: string, id: string): Profile | null {
  let json: Record<string, unknown>;
  try {
    json = JSON.parse(text) as Record<string, unknown>;
  } catch {
    return null;
  }
  if (typeof json !== 'object' || json === null || json.schema !== SCHEMA) {
    return null;
  }
  const words = (key: string) => (typeof json[key] === 'string' ? json[key] as string : '');
  const number = (key: string) => (typeof json[key] === 'number' ? json[key] as number : null);
  const oneOf = <T extends string>(allowed: readonly T[], key: string) => (
    allowed.find((entry) => entry === json[key]) ?? allowed[0]
  );
  const created = Date.parse(words('createdAt'));
  const profile: Profile = {
    id,
    code: words('code').trim(),
    name: words('name'),
    birthYear: number('birthYear'),
    sex: oneOf(SEXES, 'sex'),
    heightCm: number('heightCm'),
    weightKg: number('weightKg'),
    thighCm: number('thighCm'),
    shankCm: number('shankCm'),
    affectedSide: oneOf(AFFECTED_SIDES, 'affectedSide'),
    notes: words('notes'),
    createdAt: Number.isFinite(created) ? created : 0,
  };
  return profile.code === '' ? null : profile;
}

/** "KG-01, Ayşe Yılmaz", or only the code. */
export const profileTitle = (p: Pick<Profile, 'code' | 'name'>) => (p.name === '' ? p.code : `${p.code}, ${p.name}`);
