/**
 * @file Figure3D.tsx
 * @brief One or two 3D people seen from the side or the front (web/figure3d.ts in a web view).
 *
 * The parent gives new poses through the handle, not as props: they come 30 times
 * a second and React does not have to draw anything for them.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { forwardRef, useCallback, useEffect, useImperativeHandle, useRef, useState } from 'react';
import { StyleProp, StyleSheet, View, ViewStyle } from 'react-native';

import { ANGLES, Pose, SideIndex } from '../../../modules/knee-goniometer';
import type { FigureMessage } from '../../../web/figure3d/figures';
import type { BodyUpdate } from '../../figure/BodyTracker';
import { Text } from '../ui/Text';
import { useMotion } from '../../state/MotionContext';
import { palette, space, type } from '../../theme';
import { figurePage } from '../../web/figurePage';
import type { WebPageHandle } from '../web/types';
import { WebPage } from '../web/WebPage';

export interface Figure3DHandle {
  show(figures: FigureMessage[]): void;
}

/** Hundredths of a degree are enough and keep the messages short. */
const rounded = (x: number) => Math.round(x * 100) / 100;
const label = (deg: number) => (Number.isFinite(deg) ? rounded(deg) : null);

/** The person in front of the camera (or the encoders) as a figure. */
export function liveFigure(update: BodyUpdate, title = ''): FigureMessage {
  const { pose, labels, cameraKnee, sitting, fromFront, note } = update;
  const side = cameraKnee.findIndex(Number.isFinite);
  return {
    angles: Array.from(pose.subarray(Pose.angles, Pose.angles + ANGLES), rounded),
    nearSide: pose[Pose.nearSide] === SideIndex.left ? 0 : 1,
    fromFront,
    sitting,
    labels: labels.map(label),
    cameraLeg: side < 0 ? null : { side, knee: rounded(cameraKnee[side]) },
    title,
    message: note,
  };
}

export const Figure3D = forwardRef<Figure3DHandle, { style?: StyleProp<ViewStyle>; accessibilityLabel?: string }>(
  ({ style, accessibilityLabel = '3D figure seen from the side' }, ref) => {
    const page = useRef<WebPageHandle>(null);
    const ready = useRef(false);
    /** What the page shows; also what it gets once it is ready. */
    const last = useRef('');
    const figures = useRef<FigureMessage[]>([]);
    const [error, setError] = useState<string | null>(null);
    const [loading, setLoading] = useState(true);

    const send = useCallback(() => {
      if (ready.current && figures.current.length > 0) {
        const text = JSON.stringify(figures.current);
        if (text !== last.current) {
          last.current = text;
          page.current?.post({ type: 'figures', figures: figures.current });
        }
      }
    }, []);

    useImperativeHandle(ref, () => ({
      show: (next) => {
        figures.current = next;
        send();
      },
    }), [send]);

    return (
      <View style={style} accessibilityLabel={accessibilityLabel}>
        <WebPage
          ref={page}
          html={figurePage()}
          style={StyleSheet.absoluteFill}
          testID="figure3d-page"
          onMessage={(message) => {
            if (message.type !== 'status') {
              return;
            }
            ready.current = message.state === 'ready';
            setLoading(false);
            setError(ready.current ? null : String(message.message ?? 'The 3D figure cannot be drawn.'));
            last.current = '';
            send();
          }}
        />
        {(loading || error !== null) && (
          <View style={styles.overlay} pointerEvents="none">
            <Text style={[type.body, styles.text, error !== null && { color: palette.bad }]}>
              {error ?? 'Loading the 3D figure'}
            </Text>
          </View>
        )}
      </View>
    );
  },
);

Figure3D.displayName = 'Figure3D';

/** The 3D figure that follows the camera and the encoders. */
export const LiveFigure3D: React.FC<{ height: number }> = ({ height }) => {
  const { subscribeBody } = useMotion();
  const figure = useRef<Figure3DHandle>(null);
  useEffect(() => subscribeBody((update) => figure.current?.show([liveFigure(update)])), [subscribeBody]);
  return <Figure3D ref={figure} style={{ height }} />;
};

const styles = StyleSheet.create({
  overlay: {
    position: 'absolute', top: 0, right: 0, bottom: 0, left: 0,
    alignItems: 'center',
    justifyContent: 'center',
    padding: space.l,
    backgroundColor: palette.base,
  },
  text: {
    textAlign: 'center',
  },
});
