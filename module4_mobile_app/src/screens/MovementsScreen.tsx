/**
 * @file MovementsScreen.tsx
 * @brief The movement library: look at a movement, try it for points, record a new
 *        one, exchange movements as files.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { useCallback, useEffect, useRef, useState } from 'react';
import { Platform, Pressable, ScrollView, StyleSheet, useWindowDimensions, View } from 'react-native';

import { MOVEMENT_FILE_CAPACITY } from '../../modules/knee-goniometer';
import { MovementDemo } from '../components/movement/MovementDemo';
import { MovementThumb } from '../components/movement/MovementThumb';
import { FullScreen } from '../components/ui/FullScreen';
import { Button, Field, Notice } from '../components/ui/primitives';
import { Text } from '../components/ui/Text';
import { Sheet } from '../components/ui/Sheet';
import { Movement, movementFromFile } from '../movement/movement';
import {
  EXAMPLE_ID, FileMovementStore, isNameFree, MemoryMovementStore, MovementList, MovementStore, sharedFileName,
} from '../movement/MovementStore';
import { facts, summaryText } from '../movement/movementText';
import { palette, radius, space, type } from '../theme';
import { confirmDanger, inform } from '../utils/confirm';
import { leaveForm } from '../utils/leaveForm';
import { pickFile } from '../utils/pickFile';
import { shareFile } from '../utils/shareFile';
import { RecordView } from './movement/RecordView';
import { TryView } from './movement/TryView';

const reason = (e: unknown) => (e instanceof Error ? e.message : String(e));

/** Asks for the texts of a movement that exists, or of a received one whose name is taken. */
const TextSheet: React.FC<{
  title: string;
  note?: string;
  movement: Movement;
  /** Throws with the reason. */
  onSave: (name: string, description: string) => Promise<void>;
  onClose: () => void;
}> = ({ title, note, movement, onSave, onClose }) => {
  const [name, setName] = useState(movement.name);
  const [description, setDescription] = useState(movement.description);
  const [problem, setProblem] = useState<string | null>(null);
  const [busy, setBusy] = useState(false);
  const save = async () => {
    setBusy(true);
    try {
      await onSave(name, description);
    } catch (e) {
      setProblem(reason(e));
      setBusy(false);
    }
  };
  return (
    <Sheet title={title} testID="movement-text"
      onClose={() => leaveForm(name !== movement.name || description !== movement.description, onClose)}
      action={{ label: 'Save', kind: 'primary', busy, onPress: save, testID: 'movement-text-save' }}>
      {note !== undefined && <Text style={type.small}>{note}</Text>}
      <View style={styles.tools}>
        <Field label="Name" value={name} invalid={problem !== null} onChangeText={(text) => {
          setName(text);
          setProblem(null);
        }} />
      </View>
      <View style={styles.tools}>
        <Field label="How to do it" value={description} onChangeText={setDescription} multiline style={styles.multiline} />
      </View>
      {problem !== null && <Notice tone="warn" text={problem} />}
    </Sheet>
  );
};

const Detail: React.FC<{
  movement: Movement;
  onTry: () => void;
  onEdit: () => void;
  onDelete: () => void;
  onShare: () => void;
}> = ({ movement, onTry, onEdit, onDelete, onShare }) => {
  const { width, height } = useWindowDimensions();
  const wide = width > height;
  const own = movement.id !== EXAMPLE_ID;
  return (
    <View style={[styles.fill, wide && styles.wide]}>
      <View style={wide ? styles.figureWide : { height: Math.round(height * 0.44) }}>
        <MovementDemo movement={movement} />
      </View>
      <View style={[styles.fill, wide && styles.sideWide]}>
        <ScrollView contentContainerStyle={styles.detail}>
          {movement.description !== '' && <Text style={type.body}>{movement.description}</Text>}
          <View style={styles.facts}>
            {facts(movement).map((fact) => <Text key={fact} style={styles.fact}>{fact}</Text>)}
          </View>
          {own && (
            <View style={styles.tools}>
              <Button label="Edit text" onPress={onEdit} style={styles.tool} testID="movement-edit" />
              <Button label="Share" onPress={onShare} style={styles.tool} testID="movement-share" />
              <Button label="Delete" kind="danger" onPress={onDelete} style={styles.tool} testID="movement-delete" />
            </View>
          )}
        </ScrollView>
        <View style={styles.main}>
          <Button label="Try it" kind="primary" onPress={onTry} style={styles.big} testID="movement-try" />
        </View>
      </View>
    </View>
  );
};

type Page =
  | { name: 'library' }
  | { name: 'detail' | 'try'; id: string }
  | { name: 'record' };

type Texts = { kind: 'edit' | 'received'; movement: Movement } | null;

export const MovementsScreen: React.FC<{ store?: MovementStore }> = ({ store }) => {
  const [files] = useState<MovementStore>(() => (
    store ?? (Platform.OS === 'web' ? new MemoryMovementStore() : new FileMovementStore())
  ));
  const [list, setList] = useState<MovementList>({ movements: [], problems: [] });
  const [search, setSearch] = useState('');
  const [page, setPage] = useState<Page>({ name: 'library' });
  const [texts, setTexts] = useState<Texts>(null);
  const unsaved = useRef(false);

  const reload = useCallback(async () => setList(await files.list()), [files]);

  useEffect(() => {
    let active = true;
    files.list()
      .then((loaded) => active && setList(loaded))
      .catch((e: unknown) => active && setList({
        movements: [], problems: [`The movements cannot be read: ${reason(e)}`],
      }));
    return () => {
      active = false;
    };
  }, [files]);

  const wanted = search.trim().toLocaleLowerCase();
  const shown = list.movements.filter((m) => `${m.name}\n${m.description}`.toLocaleLowerCase().includes(wanted));
  const current = 'id' in page ? list.movements.find((m) => m.id === page.id) : undefined;

  const keep = async (movement: Movement) => {
    await files.create(movement);
    await reload();
    setPage({ name: 'detail', id: movement.id });
  };

  const open = async () => {
    try {
      const picked = await pickFile(MOVEMENT_FILE_CAPACITY);
      if (picked === null) {
        return;
      }
      const movement = movementFromFile(picked.data);
      if (movement === null) {
        inform('This file cannot be used', `${picked.name} is damaged, or it is not a movement (.kgmove).`);
      } else if (list.movements.some((m) => m.id === movement.id) || isNameFree(list.movements, movement.name)) {
        await keep(movement);
      } else {
        setTexts({ kind: 'received', movement });
      }
    } catch (e) {
      inform('The movement was not added', reason(e));
    }
  };

  const saveTexts = async (name: string, description: string) => {
    if (texts?.kind === 'received') {
      const { movement } = texts.movement.withText(name, description);
      if (movement === null) {
        throw new Error(name.trim() === '' ? 'Enter a name.' : 'The text is too long, or it has characters that cannot be saved.');
      }
      await keep(movement);
    } else if (texts !== null) {
      await files.setText(texts.movement.id, name, description);
      await reload();
    }
    setTexts(null);
  };

  const share = async (movement: Movement) => {
    const data = movement.toFile();
    try {
      if (data === null) {
        throw new Error('A value of the movement is outside its limits.');
      }
      await shareFile({ fileName: sharedFileName(movement), mimeType: 'application/octet-stream', data });
    } catch (e) {
      inform('The movement was not shared', reason(e));
    }
  };

  const remove = (movement: Movement) => confirmDanger(
    'Delete movement', `Delete "${movement.name}"? This cannot be undone.`, 'Delete', async () => {
      try {
        await files.remove(movement.id);
        setPage({ name: 'library' });
        await reload();
      } catch (e) {
        inform('Delete movement', reason(e));
      }
    },
  );

  const leaveRecording = () => {
    const leave = () => {
      unsaved.current = false;
      setPage({ name: 'library' });
    };
    if (unsaved.current) {
      confirmDanger('Recording not saved', 'The recorded movement is not saved. Leave it?', 'Leave without saving', leave);
    } else {
      leave();
    }
  };

  const sheet = texts !== null && (
    <TextSheet key={texts.movement.id} movement={texts.movement} onSave={saveTexts} onClose={() => setTexts(null)}
      title={texts.kind === 'edit' ? 'Edit text' : 'Choose another name'}
      note={texts.kind === 'edit' ? undefined : 'There is already a movement with this name. Every movement has its own name.'} />
  );

  return (
    <>
      <ScrollView contentContainerStyle={styles.content} keyboardShouldPersistTaps="handled">
        <Text style={type.small}>Choose a movement, or record a new one</Text>
        <View style={styles.tools}>
          <Button label="Record new" kind="primary" onPress={() => setPage({ name: 'record' })} style={styles.tool}
            accessibilityHint="Do a movement yourself and keep it here" testID="movement-record" />
          <Button label="Open file" onPress={open} style={styles.tool}
            accessibilityHint="Add a movement that somebody shared" testID="movement-open" />
        </View>
        {list.movements.length > 1 && (
          <View style={styles.tools}>
            <Field label="Search movements" value={search} onChangeText={setSearch} placeholder="Name or description" />
          </View>
        )}
        {list.problems.map((text) => <Notice key={text} tone="warn" text={text} />)}
        {shown.map((m) => (
          <Pressable key={m.id} onPress={() => setPage({ name: 'detail', id: m.id })} testID={`movement-${m.id}`}
            style={({ pressed }) => [styles.item, pressed && styles.itemPressed]} accessibilityRole="button"
            accessibilityLabel={`${m.name}. ${summaryText(m)}`}>
            <MovementThumb movement={m} />
            <View style={styles.itemText}>
              <Text style={type.heading} numberOfLines={2}>{m.name}</Text>
              <Text style={type.small} numberOfLines={1}>{summaryText(m)}</Text>
            </View>
            <Text style={styles.arrow}>›</Text>
          </Pressable>
        ))}
        {wanted !== '' && shown.length === 0 && <Text style={type.body}>No movement has this text.</Text>}
        {list.movements.length === 1 && (
          <Text style={type.small}>
            Movements you record appear here. They stay on this phone until you share one as a file; the file holds the
            course of the joints and the texts, nothing about you.
          </Text>
        )}
      </ScrollView>

      {page.name === 'detail' && current !== undefined && (
        <FullScreen title={current.name} closeLabel="Back" onClose={() => setPage({ name: 'library' })} testID="movement-detail">
          <Detail movement={current} onTry={() => setPage({ name: 'try', id: current.id })}
            onEdit={() => setTexts({ kind: 'edit', movement: current })} onShare={() => share(current)}
            onDelete={() => remove(current)} />
          {sheet}
        </FullScreen>
      )}
      {page.name === 'try' && current !== undefined && (
        <FullScreen title={current.name} closeLabel="Back" onClose={() => setPage({ name: 'detail', id: current.id })}
          testID="movement-try-page">
          <TryView movement={current} />
        </FullScreen>
      )}
      {page.name === 'record' && (
        <FullScreen title="Record a movement" closeLabel="Back" onClose={leaveRecording} testID="movement-record-page">
          <RecordView movements={list.movements} onSave={keep} onUnsaved={(value) => {
            unsaved.current = value;
          }} />
        </FullScreen>
      )}
      {page.name === 'library' && sheet}
    </>
  );
};

const styles = StyleSheet.create({
  fill: {
    flex: 1,
  },
  content: {
    padding: space.l,
    gap: space.m,
    width: '100%',
    maxWidth: 640,
    alignSelf: 'center',
  },
  multiline: {
    minHeight: 72,
    paddingTop: space.s,
    textAlignVertical: 'top',
  },
  wide: {
    flexDirection: 'row',
  },
  figureWide: {
    flex: 1,
  },
  sideWide: {
    borderLeftWidth: 1,
    borderLeftColor: palette.line,
  },
  detail: {
    padding: space.l,
    gap: space.m,
  },
  facts: {
    gap: space.xs,
  },
  fact: {
    ...type.body,
    color: palette.muted,
  },
  tools: {
    flexDirection: 'row',
    gap: space.s,
  },
  tool: {
    flex: 1,
  },
  main: {
    padding: space.m,
    borderTopWidth: 1,
    borderTopColor: palette.line,
  },
  big: {
    minHeight: 52,
  },
  item: {
    flexDirection: 'row',
    alignItems: 'center',
    minHeight: 68,
    gap: space.m,
    paddingHorizontal: space.m,
    paddingVertical: space.s,
    borderRadius: radius.panel,
    borderWidth: 1,
    borderColor: palette.line,
    backgroundColor: palette.surface,
  },
  itemPressed: {
    backgroundColor: palette.surfaceHigh,
  },
  itemText: {
    flex: 1,
    gap: 2,
  },
  arrow: {
    color: palette.muted,
    fontSize: 24,
  },
});
