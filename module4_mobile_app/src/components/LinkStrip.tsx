/**
 * @file LinkStrip.tsx
 * @brief Always-visible stream state: source, connection, packet rate,
 *        loss and the recording timer. Tapping it opens the Device tab.
 */

import React from 'react';
import { Pressable, StyleSheet, Text, View } from 'react-native';

import { useTelemetry } from '../state/TelemetryContext';
import { palette, space, type } from '../theme';
import { formatDuration } from '../utils/format';
import { Dot } from './ui/primitives';

const STATE_TEXT = {
  DISCONNECTED: 'Not connected',
  SCANNING: 'Scanning',
  CONNECTING: 'Connecting',
  CONNECTED: 'Connected',
  RECONNECTING: 'Reconnecting',
} as const;

export const LinkStrip: React.FC<{ onPress: () => void }> = ({ onPress }) => {
  const {
    connectionState, sourceKind, selectedDevice, metrics, isStreaming, isRecording, sessionElapsedMs, deviceSettings,
  } = useTelemetry();
  const connected = connectionState === 'CONNECTED';
  const dotColor = connected
    ? (isStreaming ? palette.ok : palette.action)
    : connectionState === 'DISCONNECTED' ? palette.bad : palette.warn;
  const name = sourceKind === 'mock' ? 'Simulator' : selectedDevice?.name ?? 'Bluetooth';
  const loss = metrics.link.lossPercent;
  const lossColor = loss < 1 ? palette.muted : loss < 5 ? palette.warn : palette.bad;
  const state = connected ? (isStreaming ? 'Streaming' : 'Paused') : STATE_TEXT[connectionState];

  return (
    <Pressable onPress={onPress} style={styles.strip} accessibilityRole="button"
      accessibilityLabel={`${name}, ${state}. Open the device tab.`} testID="link-strip">
      <View style={styles.left}>
        <Dot color={dotColor} />
        <Text style={[type.heading, styles.name]} numberOfLines={1}>{name}</Text>
        <Text style={type.label} numberOfLines={1}>{state}</Text>
      </View>
      <View style={styles.right}>
        {connected && isStreaming && (
          <>
            <Text style={type.label}>{`${metrics.link.rateHz.toFixed(0)}/${deviceSettings.rateHz} Hz`}</Text>
            <Text style={[type.label, { color: lossColor }]}>{`${loss.toFixed(1)}% lost`}</Text>
          </>
        )}
        {isRecording && (
          <View style={styles.rec}>
            <Dot color={palette.bad} size={7} />
            <Text style={[type.label, styles.recText]}>{formatDuration(sessionElapsedMs)}</Text>
          </View>
        )}
      </View>
    </Pressable>
  );
};

const styles = StyleSheet.create({
  strip: {
    flexDirection: 'row',
    alignItems: 'center',
    justifyContent: 'space-between',
    paddingHorizontal: space.l,
    paddingVertical: space.s,
    minHeight: 44,
    borderBottomWidth: StyleSheet.hairlineWidth,
    borderBottomColor: palette.line,
    gap: space.m,
  },
  left: {
    flexDirection: 'row',
    alignItems: 'center',
    gap: space.s,
    flexShrink: 1,
  },
  name: {
    flexShrink: 1,
  },
  right: {
    flexDirection: 'row',
    alignItems: 'center',
    gap: space.m,
  },
  rec: {
    flexDirection: 'row',
    alignItems: 'center',
    gap: 5,
  },
  recText: {
    color: palette.text,
    fontVariant: ['tabular-nums'],
  },
});
