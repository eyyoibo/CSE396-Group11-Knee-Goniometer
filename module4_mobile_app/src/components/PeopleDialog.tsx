/**
 * @file PeopleDialog.tsx
 * @brief The people who are measured: choose one, add one, change or delete one.
 *
 * Fields, limits and texts are those of the desktop program.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { useCallback, useEffect, useRef, useState } from 'react';
import { Pressable, ScrollView, StyleSheet, View } from 'react-native';

import {
  AffectedSide, FieldErrors, NEW_PROFILE, NumberKey, NUMBERS, Profile, profileTitle, Sex, validateProfile,
} from '../people/profile';
import { usePeople } from '../state/PeopleContext';
import { useTelemetry } from '../state/TelemetryContext';
import { palette, radius, space, type } from '../theme';
import { confirmDanger } from '../utils/confirm';
import { leaveForm } from '../utils/leaveForm';
import { Button, Field, Notice, Segmented } from './ui/primitives';
import { Text } from './ui/Text';
import { FullScreen } from './ui/FullScreen';

/** Text of a number field while it is edited. */
type Numbers = Record<NumberKey | 'birthYear', string>;

const NUMBER_HINTS: Partial<Record<NumberKey, string>> = {
  thighCm: 'Hip joint to knee joint.',
  shankCm: 'Knee joint to ankle.',
};

const asText = (value: number | null) => (value === null ? '' : String(value));

/** Accepts a comma as decimal point; undefined = not a number. */
function asNumber(text: string): number | null | undefined {
  const clean = text.trim().replace(',', '.');
  if (clean === '') {
    return null;
  }
  return /^\d+(\.\d+)?$/.test(clean) ? Number(clean) : undefined;
}

const numbersOf = (p: Profile): Numbers => ({
  birthYear: asText(p.birthYear),
  heightCm: asText(p.heightCm),
  weightKg: asText(p.weightKg),
  thighCm: asText(p.thighCm),
  shankCm: asText(p.shankCm),
});

const PersonForm: React.FC<{
  start: Profile;
  onSaved: (person: Profile) => void;
  onDeleted: () => void;
  /** Whether something would be lost. */
  onChanged: (changed: boolean) => void;
}> = ({ start, onSaved, onDeleted, onChanged }) => {
  const { profiles, save, remove } = usePeople();
  const { sessionStore, isRecording } = useTelemetry();
  const [person, setPerson] = useState(start);
  const [numbers, setNumbers] = useState(() => numbersOf(start));
  const [errors, setErrors] = useState<FieldErrors>({});
  const [problem, setProblem] = useState<string | null>(null);
  const [busy, setBusy] = useState(false);

  const changed = JSON.stringify([person, numbers]) !== JSON.stringify([start, numbersOf(start)]);
  useEffect(() => onChanged(changed), [onChanged, changed]);

  const set = (change: Partial<Profile>) => setPerson((p) => ({ ...p, ...change }));

  const submit = async () => {
    const unread: FieldErrors = {};
    const next = { ...person };
    (Object.keys(numbers) as (keyof Numbers)[]).forEach((key) => {
      const value = asNumber(numbers[key]);
      if (value === undefined) {
        unread[key] = key === 'birthYear' ? 'Enter a year, for example 1998.' : 'Enter a number or leave it empty.';
      } else {
        next[key] = value;
      }
    });
    const found = { ...validateProfile(next, profiles), ...unread };
    setErrors(found);
    if (Object.keys(found).length > 0) {
      return;
    }
    setBusy(true);
    try {
      onSaved(await save(next));
    } catch (e) {
      setProblem(e instanceof Error ? e.message : String(e));
      setBusy(false);
    }
  };

  const confirmDelete = async () => {
    const count = (await sessionStore.list()).filter((s) => s.profileId === start.id).length;
    confirmDanger(
      `Delete ${start.code} and ${count} recording${count === 1 ? '' : 's'}?`,
      'They are deleted from this phone. This cannot be undone.',
      'Delete person',
      async () => {
        try {
          await remove(start);
          onDeleted();
        } catch (e) {
          setProblem(e instanceof Error ? e.message : String(e));
        }
      },
    );
  };

  const error = (key: keyof FieldErrors) => (
    errors[key] === undefined ? null : <Text style={styles.error} accessibilityRole="alert">{errors[key]}</Text>
  );
  const number = (key: keyof Numbers, label: string, unit?: string, hint?: string) => (
    <View key={key} style={styles.half}>
      <Field label={label} unit={unit} value={numbers[key]} keyboardType="decimal-pad" invalid={errors[key] !== undefined}
        onChangeText={(text) => setNumbers((n) => ({ ...n, [key]: text }))} />
      {error(key) ?? (hint !== undefined && <Text style={type.small}>{hint}</Text>)}
    </View>
  );

  /** Repeated beside the button, because the field may be out of sight. */
  const first = Object.values(errors)[0];

  return (
    <ScrollView contentContainerStyle={styles.content} keyboardShouldPersistTaps="handled">
      <View style={styles.block}>
        <Field label="Code" value={person.code} placeholder="SUBJ_01" autoCapitalize="characters" autoCorrect={false}
          onChangeText={(code) => set({ code })} invalid={errors.code !== undefined} />
        {error('code') ?? <Text style={type.small}>Required. It is part of the file names, so do not use the name.</Text>}
      </View>
      <View style={styles.block}>
        <Field label="Name (optional)" value={person.name} autoCapitalize="words" autoCorrect={false}
          onChangeText={(name) => set({ name })} invalid={errors.name !== undefined} />
        {error('name') ?? <Text style={type.small}>Leave it empty to keep the person anonymous.</Text>}
      </View>
      <View style={styles.block}>
        <Text style={type.label}>Affected knee</Text>
        <Segmented<AffectedSide> value={person.affectedSide} onChange={(affectedSide) => set({ affectedSide })} options={[
          { value: '', label: 'Not given' }, { value: 'none', label: 'None' }, { value: 'left', label: 'Left' },
          { value: 'right', label: 'Right' }, { value: 'both', label: 'Both' },
        ]} />
      </View>
      <View style={styles.block}>
        <Text style={type.label}>Sex</Text>
        <Segmented<Sex> value={person.sex} onChange={(sex) => set({ sex })} options={[
          { value: '', label: 'Not given' }, { value: 'female', label: 'Female' },
          { value: 'male', label: 'Male' }, { value: 'other', label: 'Other' },
        ]} />
      </View>
      <View style={styles.grid}>
        {number('birthYear', 'Year of birth')}
        {NUMBERS.map((n) => number(n.key, n.label, n.unit, NUMBER_HINTS[n.key]))}
      </View>
      <View style={styles.block}>
        <Field label="Notes" value={person.notes} onChangeText={(notes) => set({ notes })} multiline style={styles.notes}
          invalid={errors.notes !== undefined} />
        {error('notes')}
      </View>
      <Text style={type.small}>Everything entered here stays on this phone.</Text>
      {problem !== null && <Notice tone="bad" text={problem} />}
      {first !== undefined && <Text style={styles.error} accessibilityRole="alert" testID="person-problem">{`Not saved. ${first}`}</Text>}
      <Button label="Save" kind="primary" onPress={submit} busy={busy} testID="person-save" />
      {start.id !== '' && (
        <Button label="Delete person" kind="danger" onPress={confirmDelete} disabled={isRecording} testID="person-delete" />
      )}
    </ScrollView>
  );
};

export const PeopleDialog: React.FC<{ onClose: () => void }> = ({ onClose }) => {
  const { profiles, problems, person, select } = usePeople();
  const { isRecording } = useTelemetry();
  const [editing, setEditing] = useState<Profile | null>(null);
  const [search, setSearch] = useState('');
  const unsaved = useRef(false);
  const noteChanged = useCallback((changed: boolean) => {
    unsaved.current = changed;
  }, []);

  if (editing !== null) {
    return (
      <FullScreen title={editing.id === '' ? 'New person' : editing.code} closeLabel="Back"
        onClose={() => leaveForm(unsaved.current, () => setEditing(null))}>
        <PersonForm start={editing} onChanged={noteChanged} onDeleted={() => setEditing(null)} onSaved={(saved) => {
          if (editing.id === '' && !isRecording) {
            select(saved);
          }
          setEditing(null);
        }} />
      </FullScreen>
    );
  }

  const wanted = search.trim().toLocaleLowerCase();
  const shown = profiles.filter((p) => profileTitle(p).toLocaleLowerCase().includes(wanted));
  const choose = (next: Profile | null) => {
    select(next);
    onClose();
  };
  const entry = (key: string, title: string, detail: string, chosen: boolean, onPress: () => void, onEdit?: () => void) => (
    <View key={key} style={[styles.person, chosen && styles.personOn]}>
      <Pressable style={styles.personText} onPress={onPress} disabled={isRecording} accessibilityRole="radio"
        accessibilityState={{ checked: chosen, disabled: isRecording }} accessibilityLabel={title}>
        <Text style={type.heading} numberOfLines={1}>{title}</Text>
        {detail !== '' && <Text style={type.small} numberOfLines={1}>{detail}</Text>}
      </Pressable>
      {onEdit !== undefined && <Button label="Edit" kind="quiet" onPress={onEdit} accessibilityLabel={`Edit ${title}`} />}
    </View>
  );

  return (
    <FullScreen title="People" onClose={onClose} testID="people">
      <ScrollView contentContainerStyle={styles.content} keyboardShouldPersistTaps="handled">
        <Text style={type.small}>
          {isRecording
            ? 'A recording is running. Another person can be chosen when it has ended.'
            : 'Tap the person who is measured now. New recordings belong to this person.'}
        </Text>
        {profiles.length > 5 && (
          <View style={styles.grid}>
            <Field label="Search" value={search} placeholder="Code or name" onChangeText={setSearch} />
          </View>
        )}
        {problems.map((text) => <Notice key={text} tone="warn" text={text} />)}
        {wanted === '' && entry('', 'Nobody', 'Recordings are anonymous', person === null, () => choose(null))}
        {shown.map((p) => entry(p.id, p.code, p.name, p.id === person?.id, () => choose(p), () => setEditing(p)))}
        {wanted !== '' && shown.length === 0 && <Text style={type.body}>Nobody has this code or name.</Text>}
        <Button label="New person" kind="primary" onPress={() => setEditing(NEW_PROFILE)} testID="person-new" />
      </ScrollView>
    </FullScreen>
  );
};

/** Shows who is measured and opens the list. */
export const PersonRow: React.FC<{ label?: string }> = ({ label = 'Person' }) => {
  const { person } = usePeople();
  const [open, setOpen] = useState(false);
  return (
    <>
      <Pressable style={styles.row} onPress={() => setOpen(true)} accessibilityRole="button" testID="person-row"
        accessibilityLabel={`${label}: ${person === null ? 'nobody, anonymous' : profileTitle(person)}. Change`}>
        <View style={styles.personText}>
          <Text style={type.label}>{label}</Text>
          <Text style={type.heading} numberOfLines={1}>{person === null ? 'Nobody (anonymous)' : profileTitle(person)}</Text>
        </View>
        <Text style={styles.change}>{person === null ? 'Choose' : 'Change'}</Text>
      </Pressable>
      {open && <PeopleDialog onClose={() => setOpen(false)} />}
    </>
  );
};

const styles = StyleSheet.create({
  content: {
    padding: space.l,
    gap: space.m,
    width: '100%',
    maxWidth: 640,
    alignSelf: 'center',
  },
  block: {
    gap: 4,
  },
  grid: {
    flexDirection: 'row',
    flexWrap: 'wrap',
    gap: space.m,
  },
  half: {
    flexGrow: 1,
    flexBasis: '45%',
    gap: 4,
  },
  notes: {
    minHeight: 72,
    textAlignVertical: 'top',
  },
  error: {
    ...type.small,
    color: palette.bad,
  },
  person: {
    flexDirection: 'row',
    alignItems: 'center',
    minHeight: 60,
    paddingHorizontal: space.m,
    borderRadius: radius.panel,
    borderWidth: 1,
    borderColor: palette.line,
    backgroundColor: palette.surface,
  },
  personOn: {
    borderColor: palette.accent,
  },
  personText: {
    flex: 1,
    gap: 2,
    paddingVertical: space.s,
  },
  row: {
    flexDirection: 'row',
    alignItems: 'center',
    borderRadius: radius.control,
    borderWidth: 1,
    borderColor: palette.line,
    backgroundColor: palette.base,
    paddingHorizontal: space.m,
    gap: space.m,
    marginBottom: space.m,
  },
  change: {
    color: palette.accent,
    fontSize: 15,
    fontWeight: 'bold',
  },
});
