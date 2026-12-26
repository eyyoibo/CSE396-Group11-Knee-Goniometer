/**
 * @file FullScreen.tsx
 * @brief A page over the tabs, with a title and a way back.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React from 'react';
import { KeyboardAvoidingView, Modal, Platform, Pressable, StyleSheet, useWindowDimensions, View } from 'react-native';
import { SafeAreaProvider, SafeAreaView } from 'react-native-safe-area-context';

import { Text } from './Text';
import { palette, space, TOUCH, type } from '../../theme';

export const FullScreen: React.FC<{
  title: string;
  onClose: () => void;
  /** "Back" inside a flow, "Close" for the first page. */
  closeLabel?: string;
  aside?: React.ReactNode;
  children: React.ReactNode;
  testID?: string;
}> = ({ title, onClose, closeLabel = 'Close', aside, children, testID }) => {
  const { width, height } = useWindowDimensions();
  return (
    <Modal visible animationType="none" onRequestClose={onClose} supportedOrientations={['portrait', 'landscape']}>
      <SafeAreaProvider>
        <SafeAreaView style={styles.page} testID={testID}>
          <View style={[styles.head, width > height && styles.headLow]}>
            <Pressable onPress={onClose} style={styles.back} accessibilityRole="button" accessibilityLabel={closeLabel}
              hitSlop={8}>
              <Text style={styles.backText}>{`‹ ${closeLabel}`}</Text>
            </Pressable>
            <Text style={[type.title, styles.title]} numberOfLines={1} accessibilityRole="header">{title}</Text>
            <View style={styles.aside}>{aside}</View>
          </View>
          <KeyboardAvoidingView style={styles.body} behavior={Platform.OS === 'ios' ? 'padding' : undefined}>
            {children}
          </KeyboardAvoidingView>
        </SafeAreaView>
      </SafeAreaProvider>
    </Modal>
  );
};

const styles = StyleSheet.create({
  page: {
    flex: 1,
    backgroundColor: palette.base,
  },
  head: {
    flexDirection: 'row',
    alignItems: 'center',
    minHeight: TOUCH + 4,
    paddingHorizontal: space.m,
    gap: space.s,
    borderBottomWidth: 1,
    borderBottomColor: palette.line,
  },
  headLow: {
    minHeight: 40,
  },
  back: {
    minWidth: 64,
    minHeight: 40,
    justifyContent: 'center',
  },
  backText: {
    color: palette.accent,
    fontSize: 16,
    fontWeight: '600',
  },
  title: {
    flex: 1,
    textAlign: 'center',
  },
  aside: {
    minWidth: 64,
    alignItems: 'flex-end',
  },
  body: {
    flex: 1,
  },
});
