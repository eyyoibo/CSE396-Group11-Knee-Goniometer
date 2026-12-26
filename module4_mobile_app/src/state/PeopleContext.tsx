/**
 * @file PeopleContext.tsx
 * @brief The people who are measured and the one who is measured now.
 *
 * The chosen person is kept in the settings as profileId and subject (the code),
 * which the recording writes into the file name and the metadata.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { createContext, useCallback, useContext, useEffect, useMemo, useState } from 'react';
import { Platform } from 'react-native';

import { Profile } from '../people/profile';
import { FileProfileStore, MemoryProfileStore, ProfileList, ProfileStore } from '../people/ProfileStore';
import { useTelemetry } from './TelemetryContext';

export interface PeopleContextValue extends ProfileList {
  /** Who is measured; null = nobody was chosen, the recording is anonymous. */
  person: Profile | null;
  select: (person: Profile | null) => void;
  /** Creates or changes a person. Throws if a field is not valid. */
  save: (person: Profile) => Promise<Profile>;
  reload: () => Promise<void>;
  /** Deletes a person with all recordings. */
  remove: (person: Profile) => Promise<void>;
}

const PeopleContext = createContext<PeopleContextValue | null>(null);

export const PeopleProvider: React.FC<{ children: React.ReactNode; store?: ProfileStore }> = ({ children, store }) => {
  const { settings, updateSettings, sessionStore, notifyHistoryChanged } = useTelemetry();
  const [files] = useState<ProfileStore>(() => (
    store ?? (Platform.OS === 'web' ? new MemoryProfileStore() : new FileProfileStore())
  ));
  const [list, setList] = useState<ProfileList>({ profiles: [], problems: [] });

  const reload = useCallback(async () => setList(await files.list()), [files]);

  useEffect(() => {
    let active = true;
    files.list()
      .then((loaded) => active && setList(loaded))
      .catch((e: unknown) => active && setList({
        profiles: [], problems: [`The people cannot be read: ${e instanceof Error ? e.message : String(e)}`],
      }));
    return () => {
      active = false;
    };
  }, [files]);

  const select = useCallback((person: Profile | null) => {
    updateSettings({ profileId: person?.id ?? null, subject: person?.code ?? '' });
  }, [updateSettings]);

  const save = useCallback(async (person: Profile) => {
    const saved = await files.save(person);
    if (saved.id === settings.profileId) {
      select(saved); // the code may be a new one
    }
    await reload();
    return saved;
  }, [files, reload, select, settings.profileId]);

  const remove = useCallback(async (person: Profile) => {
    const own = (await sessionStore.list()).filter((s) => s.profileId === person.id);
    for (const session of own) {
      await sessionStore.remove(session.id);
    }
    await files.remove(person.id);
    if (person.id === settings.profileId) {
      select(null);
    }
    notifyHistoryChanged();
    await reload();
  }, [files, notifyHistoryChanged, reload, select, sessionStore, settings.profileId]);

  const value = useMemo(() => ({
    ...list,
    person: list.profiles.find((p) => p.id === settings.profileId) ?? null,
    select,
    save,
    remove,
    reload,
  }), [list, reload, remove, save, select, settings.profileId]);

  return <PeopleContext.Provider value={value}>{children}</PeopleContext.Provider>;
};

export function usePeople(): PeopleContextValue {
  const value = useContext(PeopleContext);
  if (value === null) {
    throw new Error('usePeople must be used inside PeopleProvider.');
  }
  return value;
}
