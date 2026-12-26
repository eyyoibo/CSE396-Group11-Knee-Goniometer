/**
 * @file Sheet.tsx
 * @brief A dialog over the screen: a question, a few choices or a short form.
 *
 * It lies at the bottom of an upright phone, where the thumb is, and in the
 * middle of a wide screen.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React from 'react';
import {
  KeyboardAvoidingView, Modal, Platform, Pressable, ScrollView, StyleSheet, useWindowDimensions, View,
} from 'react-native';
import { useSafeAreaInsets } from 'react-native-safe-area-context';

import { palette, radius, space, type } from '../../theme';
import { Button, ButtonKind } from './primitives';
import { Text } from './Text';

export interface SheetAction {
  label: string;
  onPress: () => void;
  kind?: ButtonKind;
  disabled?: boolean;
  busy?: boolean;
  testID?: string;
}

export const Sheet: React.FC<{
  title: string;
  onClose: () => void;
  /** Shown beside Cancel. */
  action: SheetAction;
  closeLabel?: string;
  children?: React.ReactNode;
  testID?: string;
}> = ({ title, onClose, action, closeLabel = 'Cancel', children, testID }) => {
  const { width, height } = useWindowDimensions();
  const insets = useSafeAreaInsets();
  const wide = width > height;
  return (
    <Modal transparent visible animationType="fade" onRequestClose={onClose} supportedOrientations={['portrait', 'landscape']}>
      <KeyboardAvoidingView behavior={Platform.OS === 'ios' ? 'padding' : undefined}
        style={[styles.screen, wide && styles.screenWide]}>
        <Pressable style={StyleSheet.absoluteFill} onPress={onClose} accessibilityLabel="Close" />
        <View style={[styles.sheet, wide ? styles.sheetWide : { paddingBottom: space.l + insets.bottom }]} testID={testID}
          accessibilityViewIsModal>
          <Text style={type.title} accessibilityRole="header">{title}</Text>
          <ScrollView style={{ maxHeight: height * 0.6 }} contentContainerStyle={styles.body} keyboardShouldPersistTaps="handled">
            {children}
          </ScrollView>
          <View style={styles.buttons}>
            <Button label={closeLabel} onPress={onClose} style={styles.button} />
            <Button {...action} kind={action.kind ?? 'primary'} style={styles.button} />
          </View>
        </View>
      </KeyboardAvoidingView>
    </Modal>
  );
};

/** A choice among a few, one line each with an explanation. */
export function RadioList<T extends string>({ options, value, onChange }: {
  options: { value: T; label: string; hint?: string }[];
  value: T;
  onChange: (value: T) => void;
}) {
  return (
    <View accessibilityRole="radiogroup">
      {options.map((o) => {
        const checked = o.value === value;
        return (
          <Pressable key={o.value} onPress={() => onChange(o.value)} style={styles.radioRow}
            accessibilityRole="radio" accessibilityState={{ checked }} accessibilityLabel={o.label}>
            <View style={[styles.radio, checked && styles.radioOn]}>{checked && <View style={styles.radioDot} />}</View>
            <View style={styles.radioText}>
              <Text style={type.body}>{o.label}</Text>
              {o.hint !== undefined && <Text style={type.small}>{o.hint}</Text>}
            </View>
          </Pressable>
        );
      })}
    </View>
  );
}

const styles = StyleSheet.create({
  screen: {
    flex: 1,
    justifyContent: 'flex-end',
    backgroundColor: 'rgba(0,0,0,0.6)',
  },
  screenWide: {
    justifyContent: 'center',
    alignItems: 'center',
    padding: space.l,
  },
  sheet: {
    backgroundColor: palette.surface,
    borderTopLeftRadius: 16,
    borderTopRightRadius: 16,
    borderWidth: 1,
    borderColor: palette.line,
    padding: space.l,
    gap: space.m,
  },
  sheetWide: {
    width: '100%',
    maxWidth: 480,
    borderRadius: 16,
  },
  body: {
    gap: space.m,
  },
  buttons: {
    flexDirection: 'row',
    gap: space.m,
  },
  button: {
    flex: 1,
  },
  radioRow: {
    flexDirection: 'row',
    alignItems: 'center',
    minHeight: 52,
    gap: space.m,
  },
  radio: {
    width: 22,
    height: 22,
    borderRadius: radius.pill,
    borderWidth: 2,
    borderColor: palette.muted,
    alignItems: 'center',
    justifyContent: 'center',
  },
  radioOn: {
    borderColor: palette.accent,
  },
  radioDot: {
    width: 10,
    height: 10,
    borderRadius: radius.pill,
    backgroundColor: palette.accent,
  },
  radioText: {
    flex: 1,
    gap: 2,
  },
});
