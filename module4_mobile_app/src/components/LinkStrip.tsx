/**
 * @file LinkStrip.tsx
 * @brief App header of the original app: the title and a solid connection
 *        badge, plus the packet rate and the recording timer while they
 *        matter. Tapping it opens the Connect tab.
 */

import React from 'react';
import { Pressable, StyleSheet, useWindowDimensions, View } from 'react-native';

import { Text } from './ui/Text';
import { useTelemetry } from '../state/TelemetryContext';
import { palette, space } from '../theme';
import { formatDuration } from '../utils/format';

const STATE_TEXT = {
  DISCONNECTED: 'Disconnected',
  SCANNING: 'Scanning',
  CONNECTING: 'Connecting',
  CONNECTED: 'Connected',
  RECONNECTING: 'Reconnecting',
} as const;

export const LinkStrip: React.FC<{ onPress: () => void }> = ({ onPress }) => {
  const {
    connectionState, sourceKind, selectedDevice, metrics, isStreaming, isRecording, sessionElapsedMs, deviceSettings,
  } = useTelemetry();
  const { width, height } = useWindowDimensions();
  const wide = width > height;
  const connected = connectionState === 'CONNECTED';
  const silent = connected && isStreaming && metrics.silent;
  const badge = connected && !silent ? palette.bannerOk : connectionState === 'DISCONNECTED' ? palette.bannerBad : palette.bannerWait;
  const name = sourceKind === 'mock' ? 'Simulator' : selectedDevice?.name ?? 'Bluetooth';
  const loss = metrics.link.lossPercent;
  const state = connected ? (silent ? 'No data' : isStreaming ? 'Streaming' : 'Paused') : STATE_TEXT[connectionState];

  return (
    <Pressable onPress={onPress} style={[styles.header, wide && styles.headerWide]} accessibilityRole="button"
      accessibilityLabel={`${name}, ${state}. Open the connect tab.`} testID="link-strip">
      <View style={[styles.titleBlock, wide && styles.titleWide]}>
        <Text style={styles.title} numberOfLines={1}>Knee Goniometer</Text>
        <Text style={styles.meta} numberOfLines={1}>
          {connected && isStreaming
            ? `${name} · ${metrics.link.rateHz.toFixed(0)}/${deviceSettings.rateHz} Hz · ${loss.toFixed(1)}% lost`
            : name}
        </Text>
      </View>
      <View style={styles.right}>
        {isRecording && <Text style={styles.rec}>{`● ${formatDuration(sessionElapsedMs)}`}</Text>}
        <View style={[styles.badge, { backgroundColor: badge }]}>
          <Text style={styles.badgeText}>{state}</Text>
        </View>
      </View>
    </Pressable>
  );
};

const styles = StyleSheet.create({
  header: {
    flexDirection: 'row',
    justifyContent: 'space-between',
    alignItems: 'center',
    paddingHorizontal: space.l,
    paddingVertical: 10,
    borderBottomWidth: 1,
    borderBottomColor: palette.surfaceHigh,
    gap: space.m,
  },
  /** One low line on a phone held sideways. */
  headerWide: {
    paddingVertical: 4,
  },
  titleWide: {
    flexDirection: 'row',
    alignItems: 'baseline',
    gap: 12,
  },
  titleBlock: {
    flexShrink: 1,
  },
  title: {
    fontSize: 18,
    fontWeight: 'bold',
    color: palette.text,
  },
  meta: {
    fontSize: 12,
    color: palette.faint,
    fontVariant: ['tabular-nums'],
  },
  right: {
    flexDirection: 'row',
    alignItems: 'center',
    gap: space.s,
  },
  rec: {
    color: palette.bad,
    fontSize: 13,
    fontWeight: 'bold',
    fontVariant: ['tabular-nums'],
  },
  badge: {
    paddingHorizontal: 8,
    paddingVertical: 4,
    borderRadius: 6,
  },
  badgeText: {
    color: '#FFFFFF',
    fontSize: 12,
    fontWeight: '600',
  },
});
