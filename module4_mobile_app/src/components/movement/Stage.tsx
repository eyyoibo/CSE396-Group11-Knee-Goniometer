/**
 * @file Stage.tsx
 * @brief Page of a try or a recording: figures on one side, texts and buttons on the
 *        other. It is read from 2 to 3 m away, so the figures and texts are large;
 *        a phone held sideways has the texts beside the figures.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React from 'react';
import { ScrollView, StyleSheet, useWindowDimensions, View } from 'react-native';

import { useMotion } from '../../state/MotionContext';
import { palette, radius, space, type } from '../../theme';
import { useKeepAwake } from '../../utils/keepAwake';
import { CameraView } from '../camera/CameraView';
import { Segmented } from '../ui/primitives';
import { Text } from '../ui/Text';

export type CountdownSeconds = '3' | '5' | '10';

const CAMERA = { width: 108, height: 81 };
const CAMERA_LOW = { width: 76, height: 57 };

export const Stage: React.FC<{
  /** null = no figure on this page. */
  figure: React.ReactNode;
  /** Seconds left; 0 = none. */
  countdown: number;
  status: string;
  children: React.ReactNode;
  buttons: React.ReactNode;
}> = ({ figure, countdown, status, children, buttons }) => {
  const { width, height } = useWindowDimensions();
  const { source } = useMotion();
  const awake = useKeepAwake('movement');
  const wide = width > height;
  const camera = wide ? CAMERA_LOW : CAMERA;
  return (
    <View style={[styles.page, wide && styles.pageWide]}>
      {figure !== null && (
        <View style={wide ? styles.stageWide : { height: Math.round(height * 0.46) }}>
          {figure}
          {countdown > 0 && (
            <View style={styles.countdown} pointerEvents="none">
              <Text style={styles.countdownText} testID="countdown">{countdown}</Text>
            </View>
          )}
        </View>
      )}
      <View style={[styles.side, wide && figure !== null && styles.sideWide]}>
        <ScrollView contentContainerStyle={[styles.texts, wide && styles.textsWide]} keyboardShouldPersistTaps="handled">
          <View style={styles.top}>
            <Text style={styles.status} testID="movement-status" accessibilityLiveRegion="polite">{status}</Text>
            {source !== 'off' && (
              <View style={[styles.camera, camera]}><CameraView height={camera.height} compact /></View>
            )}
          </View>
          {children}
          {!awake && (
            <Text style={type.small}>
              This phone may switch its screen off during the movement. Choose a longer screen timeout in its settings.
            </Text>
          )}
        </ScrollView>
        <View style={[styles.buttons, wide && styles.buttonsWide]}>{buttons}</View>
      </View>
    </View>
  );
};

/** Time to walk from the phone to the start pose. */
export const CountdownChoice: React.FC<{ value: CountdownSeconds; onChange: (value: CountdownSeconds) => void }> = (
  { value, onChange },
) => (
  <View style={styles.choice}>
    <Text style={type.label}>Time to get into place</Text>
    <Segmented<CountdownSeconds> value={value} onChange={onChange}
      options={[{ value: '3', label: '3 s' }, { value: '5', label: '5 s' }, { value: '10', label: '10 s' }]} />
  </View>
);

const styles = StyleSheet.create({
  page: {
    flex: 1,
  },
  pageWide: {
    flexDirection: 'row',
  },
  stageWide: {
    flex: 3,
  },
  side: {
    flex: 1,
  },
  sideWide: {
    flex: 2,
    borderLeftWidth: 1,
    borderLeftColor: palette.line,
  },
  texts: {
    padding: space.l,
    gap: space.m,
  },
  /** Score and advice have to fit without scrolling. */
  textsWide: {
    padding: space.m,
    gap: space.s,
  },
  buttonsWide: {
    padding: space.s,
  },
  top: {
    flexDirection: 'row',
    alignItems: 'flex-start',
    gap: space.m,
  },
  status: {
    flex: 1,
    fontSize: 24,
    lineHeight: 30,
    fontWeight: 'bold',
    color: palette.text,
  },
  camera: {
    borderRadius: radius.control,
    borderWidth: 1,
    borderColor: palette.line,
    overflow: 'hidden',
  },
  countdown: {
    position: 'absolute', top: 0, right: 0, bottom: 0, left: 0,
    alignItems: 'center',
    justifyContent: 'center',
    backgroundColor: 'rgba(18,18,18,0.55)',
  },
  countdownText: {
    fontSize: 170,
    lineHeight: 190,
    fontWeight: 'bold',
    color: palette.text,
  },
  buttons: {
    flexDirection: 'row',
    gap: space.m,
    padding: space.m,
    borderTopWidth: 1,
    borderTopColor: palette.line,
  },
  choice: {
    gap: space.xs,
  },
});
