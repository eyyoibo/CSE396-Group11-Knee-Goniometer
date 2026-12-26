/**
 * @file MovementDemo.tsx
 * @brief The 3D figure that performs a movement, with pause and half speed.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { useEffect, useRef, useState } from 'react';
import { StyleSheet, View } from 'react-native';

import { MovementKind } from '../../../modules/knee-goniometer';
import type { Movement } from '../../movement/movement';
import { MovementPlayer } from '../../movement/MovementPlayer';
import { space } from '../../theme';
import { Figure3D, Figure3DHandle } from '../figure/Figure3D';
import { Button } from '../ui/primitives';

const FRAME_MS = 33;

export const MovementDemo: React.FC<{ movement: Movement; title?: string }> = ({ movement, title = '' }) => {
  const figure = useRef<Figure3DHandle>(null);
  const [paused, setPaused] = useState(false);
  const [slow, setSlow] = useState(false);
  const speed = useRef({ paused, slow });
  const moves = movement.kind !== MovementKind.hold;

  useEffect(() => {
    speed.current = { paused, slow };
  }, [paused, slow]);

  useEffect(() => {
    const player = new MovementPlayer(movement);
    const timer = setInterval(() => {
      Object.assign(player, speed.current);
      figure.current?.show([player.step(Date.now(), title)]);
    }, FRAME_MS);
    return () => clearInterval(timer);
  }, [movement, title]);

  return (
    <View style={styles.fill}>
      <Figure3D ref={figure} style={styles.fill} accessibilityLabel={`3D figure doing: ${movement.name}`} />
      {moves && (
        <View style={styles.buttons}>
          <Button label={paused ? 'Go on' : 'Pause'} kind="quiet" onPress={() => setPaused(!paused)} />
          <Button label={slow ? 'Full speed' : 'Half speed'} kind="quiet" onPress={() => setSlow(!slow)} />
        </View>
      )}
    </View>
  );
};

const styles = StyleSheet.create({
  fill: {
    flex: 1,
  },
  buttons: {
    flexDirection: 'row',
    justifyContent: 'center',
    gap: space.l,
  },
});
