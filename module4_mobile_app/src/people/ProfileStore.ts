/**
 * @file ProfileStore.ts
 * @brief Keeps the people on this phone: profiles/<id>/profile.json, as on the desktop.
 *
 * The folder is named after the random id, so no name or code is in a path. A
 * file that cannot be read is left alone and reported in `problems`.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { Directory, File, Paths } from 'expo-file-system';

import { newId } from '../utils/newId';
import { cleanedProfile, Profile, profileFromJson, profileToJson, validateProfile } from './profile';

export interface ProfileList {
  /** Sorted by code. */
  profiles: Profile[];
  /** Files that were left out, as sentences for the user. */
  problems: string[];
}

export interface ProfileStore {
  list(): Promise<ProfileList>;
  /** Creates (empty id) or changes a profile. Throws if a field is not valid. */
  save(profile: Profile): Promise<Profile>;
  remove(id: string): Promise<void>;
}

const FOLDER = 'profiles';
const FILE = 'profile.json';
const UUID = /^[0-9a-f]{8}(-[0-9a-f]{4}){3}-[0-9a-f]{12}$/i;

const byCode = (a: Profile, b: Profile) => (
  a.code.localeCompare(b.code, undefined, { sensitivity: 'base' }) || (a.id < b.id ? -1 : 1)
);

/** Checks and completes a profile before it is written. */
function prepared(input: Profile, others: readonly Profile[]): Profile {
  const profile = cleanedProfile(input);
  const [problem] = Object.values(validateProfile(profile, others));
  if (problem !== undefined) {
    throw new Error(problem);
  }
  if (profile.id === '') {
    return { ...profile, id: newId(), createdAt: Date.now() };
  }
  if (!others.some((o) => o.id === profile.id)) {
    throw new Error('This person does not exist any more.');
  }
  return profile;
}

export class FileProfileStore implements ProfileStore {
  /** Resolved on first use, so constructing the store never touches the file system. */
  private folder(id?: string): Directory {
    return id === undefined ? new Directory(Paths.document, FOLDER) : new Directory(Paths.document, FOLDER, id);
  }

  async list(): Promise<ProfileList> {
    const result: ProfileList = { profiles: [], problems: [] };
    const folder = this.folder();
    if (!folder.exists) {
      return result;
    }
    for (const entry of folder.list()) {
      if (entry instanceof Directory && UUID.test(entry.name)) {
        const file = new File(entry, FILE);
        const profile = file.exists ? profileFromJson(await file.text(), entry.name) : null;
        if (profile !== null) {
          result.profiles.push(profile);
        } else if (file.exists) {
          result.problems.push(`The profile file of ${entry.name} is damaged or from a newer version. It was left out.`);
        }
      }
    }
    result.profiles.sort(byCode);
    return result;
  }

  async save(input: Profile): Promise<Profile> {
    const profile = prepared(input, (await this.list()).profiles);
    const folder = this.folder(profile.id);
    if (!folder.exists) {
      folder.create({ intermediates: true });
    }
    // An interrupted write must not damage the old file.
    const next = new File(folder, `${FILE}.tmp`);
    next.create({ overwrite: true });
    await next.write(profileToJson(profile));
    await next.move(new File(folder, FILE), { overwrite: true });
    return profile;
  }

  async remove(id: string): Promise<void> {
    if (!UUID.test(id)) {
      throw new Error('This person does not exist any more.');
    }
    const folder = this.folder(id);
    if (folder.exists) {
      folder.delete();
    }
  }
}

/** The same in memory, for the web version and the tests. */
export class MemoryProfileStore implements ProfileStore {
  constructor(private profiles: Profile[] = []) {}

  async list(): Promise<ProfileList> {
    return { profiles: [...this.profiles].sort(byCode), problems: [] };
  }

  async save(input: Profile): Promise<Profile> {
    const profile = prepared(input, this.profiles);
    this.profiles = [...this.profiles.filter((p) => p.id !== profile.id), profile];
    return profile;
  }

  async remove(id: string): Promise<void> {
    this.profiles = this.profiles.filter((p) => p.id !== id);
  }
}
