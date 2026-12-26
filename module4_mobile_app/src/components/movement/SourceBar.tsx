/**
 * @file SourceBar.tsx
 * @brief What measures now, with buttons for what is missing: a movement can only
 *        be recorded or tried with the device or the camera.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React from 'react';
import { StyleSheet, View } from 'react-native';

import type { Sources } from '../../movement/sample';
import { useMotion } from '../../state/MotionContext';
import { useTelemetry } from '../../state/TelemetryContext';
import { palette, space, type } from '../../theme';
import { inform } from '../../utils/confirm';
import { Button, Dot } from '../ui/primitives';
import { Text } from '../ui/Text';

export function useSources(): Sources {
  const { source } = useMotion();
  const { connectionState, isStreaming } = useTelemetry();
  return { device: connectionState === 'CONNECTED' && isStreaming, camera: source !== 'off' };
}

export const SourceBar: React.FC = () => {
  const { source, setSource } = useMotion();
  const { connectionState, sourceKind, sendCommand, isRecording } = useTelemetry();
  const { device, camera } = useSources();
  const connected = connectionState === 'CONNECTED';
  const start = () => sendCommand('S').catch((e: unknown) => (
    inform('The device did not start', e instanceof Error ? e.message : String(e))
  ));
  const line = (on: boolean, text: string) => (
    <View style={styles.source}>
      <Dot color={on ? palette.ok : palette.faint} />
      <Text style={type.label}>{text}</Text>
    </View>
  );
  return (
    <View style={styles.bar}>
      <View style={styles.row}>
        {line(device, device ? 'Device measures' : connected ? 'Device paused' : 'Device not connected')}
        {connected && !device && <Button label="Start device" onPress={start} kind="quiet" testID="movement-start-device" />}
      </View>
      <View style={styles.row}>
        {line(camera, camera ? (source === 'simulated' ? 'Simulated camera on' : 'Camera on') : 'Camera off')}
        {camera ? <Button label="Stop camera" kind="quiet" disabled={isRecording} onPress={() => setSource('off')} />
          : (
            <>
              <Button label="Start camera" kind="quiet" disabled={isRecording} onPress={() => setSource('phone')} testID="movement-camera" />
              {sourceKind === 'mock' && (
                <Button label="Simulated" kind="quiet" disabled={isRecording} onPress={() => setSource('simulated')} testID="movement-simulated" />
              )}
            </>
          )}
      </View>
      {isRecording && <Text style={type.small}>The camera of a running recording cannot be changed.</Text>}
    </View>
  );
};

const styles = StyleSheet.create({
  bar: {
    gap: space.xs,
  },
  row: {
    flexDirection: 'row',
    flexWrap: 'wrap',
    alignItems: 'center',
    minHeight: 36,
    columnGap: space.s,
  },
  source: {
    flexDirection: 'row',
    alignItems: 'center',
    gap: space.s,
    marginRight: 'auto',
  },
});
