/**
 * @file Model3DView.tsx
 * @brief 3D simulation: the rigged character follows the same pose feed as
 *        the 2D figure, in a web view running three.js (web/sim3d.ts).
 *
 * Poses are posted at most 25 times a second and only while the view is
 * on screen. Drag to turn the view, double tap to reset it.
 */

import React, { useEffect, useRef, useState } from 'react';
import { StyleSheet, Text, View } from 'react-native';

import { SIM3D_JS } from '../../generated/webBundles';
import { useMotion } from '../../state/MotionContext';
import { palette, space, type } from '../../theme';
import { pageHtml } from '../../web/pageHtml';
import { WebPage } from '../web/WebPage';
import { WebPageHandle } from '../web/types';

const HTML = pageHtml(SIM3D_JS, '3D simulation');
const POST_MS = 40;

const round = (x: number) => Math.round(x * 10_000) / 10_000;

export const Model3DView: React.FC<{ height: number; testID?: string }> = ({ height, testID }) => {
  const { subscribePose } = useMotion();
  const page = useRef<WebPageHandle>(null);
  const [state, setState] = useState<{ ready: boolean; error: string | null }>({ ready: false, error: null });
  const readyRef = useRef(false);
  const last = useRef(0);

  useEffect(() => subscribePose((u) => {
    const now = Date.now();
    if (!readyRef.current || now - last.current < POST_MS || u.frame.world === null) {
      return;
    }
    last.current = now;
    const w: number[] = [];
    u.frame.world.forEach((p) => w.push(round(p.x), round(p.y), round(p.z)));
    page.current?.post({
      type: 'pose',
      w,
      v: u.fromCamera ? u.frame.image.map((p) => Math.round(p.visibility * 100) / 100) : null,
      knees: u.kneeOverride,
    });
  }), [subscribePose]);

  return (
    <View style={{ height }} testID={testID}>
      <WebPage
        ref={page}
        html={HTML}
        style={StyleSheet.absoluteFill}
        testID="sim3d-page"
        onMessage={(m) => {
          if (m.type === 'status') {
            const ready = m.state === 'ready';
            readyRef.current = ready;
            setState({ ready, error: m.state === 'error' ? String(m.message ?? 'The 3D view failed.') : null });
          }
        }}
      />
      {!state.ready && (
        <View style={styles.overlay} pointerEvents="none">
          <Text style={[type.body, state.error !== null && { color: palette.bad }]}>
            {state.error ?? 'Loading the 3D model'}
          </Text>
        </View>
      )}
      {state.ready && (
        <Text style={[type.small, styles.hint]} pointerEvents="none">Drag to turn, double tap to reset</Text>
      )}
    </View>
  );
};

const styles = StyleSheet.create({
  overlay: {
    position: 'absolute', top: 0, right: 0, bottom: 0, left: 0,
    alignItems: 'center',
    justifyContent: 'center',
    padding: space.l,
  },
  hint: {
    position: 'absolute',
    left: space.m,
    top: space.s,
  },
});
