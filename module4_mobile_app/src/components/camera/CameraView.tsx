/**
 * @file CameraView.tsx
 * @brief The camera picture with its HUD, for the three camera sources.
 *
 * - Phone camera: asks for the camera permission, then runs the camera page
 *   (web/poseCamera.ts) in a web view. The app sends it the camera options
 *   and, ten times a second, the filtered angle to print on the HUD.
 * - Simulated: draws the simulated camera's pose.
 * - Off: explains how to start.
 */

import React, { useEffect, useRef, useState } from 'react';
import { Linking, StyleSheet, View } from 'react-native';

import { MODEL_BASE, WASM_BASE } from '../../config/pose';
import { POSE_CAMERA_JS } from '../../generated/webBundles';
import { requestCameraPermission } from '../../services/permissions';
import { useMotion } from '../../state/MotionContext';
import { palette, space, type } from '../../theme';
import { pageHtml } from '../../web/pageHtml';
import { Button } from '../ui/primitives';
import { Text } from '../ui/Text';
import { WebPage } from '../web/WebPage';
import { WebPageHandle } from '../web/types';
import { SimulatedCameraView } from './SimulatedCameraView';

const HTML = pageHtml(POSE_CAMERA_JS, 'Pose camera');

/** `compact` = a small picture beside a figure: the figure says what is wrong, only errors are shown here. */
const PhoneCamera: React.FC<{ height: number; compact: boolean }> = ({ height, compact }) => {
  const { camera, handleCameraMessage, snapshot, status } = useMotion();
  const page = useRef<WebPageHandle>(null);
  const [permission, setPermission] = useState<'asking' | 'granted' | 'denied'>('asking');
  const loaded = useRef(false);

  useEffect(() => {
    let active = true;
    requestCameraPermission()
      .then((ok) => active && setPermission(ok ? 'granted' : 'denied'))
      .catch(() => active && setPermission('denied'));
    return () => {
      active = false;
    };
  }, []);

  const sendConfig = () => page.current?.post({
    type: 'config', facing: camera.facing, model: camera.model, wasmBase: WASM_BASE, modelBase: MODEL_BASE,
  });

  useEffect(() => {
    if (loaded.current) {
      sendConfig();
    }
  // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [camera.facing, camera.model]);

  useEffect(() => {
    const latest = snapshot.latest;
    page.current?.post({
      type: 'hud',
      side: latest?.side ?? null,
      knee: latest?.kneeSmooth ?? null,
      ankle: latest?.ankle ?? null,
    });
  }, [snapshot]);

  if (permission === 'asking') {
    return <View style={[styles.center, { height }]}><Text style={compact ? type.small : type.body}>Asking for the camera</Text></View>;
  }
  if (permission === 'denied') {
    return compact ? (
      <View style={[styles.center, styles.compact, { height }]}>
        <Text style={[type.small, { color: palette.bad }]}>The camera permission was refused.</Text>
      </View>
    ) : (
      <View style={[styles.center, { height }]}>
        <Text style={[type.body, styles.message]}>The camera permission was refused. Allow the camera for this app to measure with it.</Text>
        <Button label="Open settings" onPress={() => Linking.openSettings()} />
      </View>
    );
  }
  return (
    <View style={{ height }}>
      <WebPage
        ref={page}
        html={HTML}
        camera
        testID="camera-page"
        style={StyleSheet.absoluteFill}
        onMessage={(m) => {
          if (m.type === 'status' && m.state === 'idle' && !loaded.current) {
            loaded.current = true;
            sendConfig();
          }
          handleCameraMessage(m);
        }}
      />
      {status.state !== 'ready' && (
        <View style={[styles.overlay, compact && styles.compact]} pointerEvents={status.state === 'error' ? 'auto' : 'none'}>
          <Text style={[compact ? type.small : type.body, styles.message, status.state === 'error' && { color: palette.bad }]}>
            {status.state === 'error' ? status.message : status.message || 'Starting the camera'}
          </Text>
          {status.state === 'error' && !compact && <Button label="Try again" onPress={sendConfig} />}
        </View>
      )}
      {status.state === 'ready' && snapshot.stands && (
        <View style={[styles.overlay, compact && styles.compact]}>
          <Text style={[compact ? type.small : type.body, styles.message]}>The camera sends no pictures.</Text>
          {!compact && <Button label="Start again" onPress={sendConfig} />}
        </View>
      )}
      {status.state === 'ready' && snapshot.noPerson && !compact && (
        <View style={styles.banner} pointerEvents="none">
          <Text style={type.body}>No person in view. Step back so hips, knees and ankles are visible.</Text>
        </View>
      )}
    </View>
  );
};

export const CameraView: React.FC<{ height: number; compact?: boolean }> = ({ height, compact = false }) => {
  const { source } = useMotion();
  if (source === 'phone') {
    return <PhoneCamera height={height} compact={compact} />;
  }
  if (source === 'simulated') {
    return <SimulatedCameraView height={height} compact={compact} />;
  }
  return (
    <View style={[styles.center, { height }]}>
      <Text style={[type.body, styles.message]}>
        Film the person from the side, from head to feet, 2.5 to 3 m away.
      </Text>
      <Text style={[type.small, styles.message]}>Choose Phone camera above, or Simulated to try it without one.</Text>
    </View>
  );
};

const styles = StyleSheet.create({
  center: {
    alignItems: 'center',
    justifyContent: 'center',
    padding: space.xl,
    gap: space.m,
    backgroundColor: palette.base,
  },
  overlay: {
    position: 'absolute', top: 0, right: 0, bottom: 0, left: 0,
    alignItems: 'center',
    justifyContent: 'center',
    padding: space.xl,
    gap: space.m,
    backgroundColor: 'rgba(18,18,18,0.8)',
  },
  message: {
    textAlign: 'center',
  },
  compact: {
    padding: space.xs,
  },
  banner: {
    position: 'absolute',
    left: space.s,
    right: space.s,
    bottom: space.s,
    backgroundColor: 'rgba(18,18,18,0.85)',
    borderLeftWidth: 3,
    borderLeftColor: palette.warn,
    padding: space.s,
  },
});
