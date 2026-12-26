/**
 * @file MovementThumb.tsx
 * @brief The knee angles of a movement as a small picture for the list.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React from 'react';
import Svg, { Polyline } from 'react-native-svg';

import { MOVEMENT_POINTS } from '../../../modules/knee-goniometer';
import type { Movement } from '../../movement/movement';
import { palette } from '../../theme';

const WIDTH = 64;
const HEIGHT = 40;
const PAD = 3;
const STEP = 5;
/** The same scale in every picture, so that a deep movement looks deeper. */
const FULL_SCALE = 120;

export const MovementThumb: React.FC<{ movement: Movement }> = ({ movement }) => {
  const line = (side: number) => {
    const points: string[] = [];
    for (let i = 0; i < MOVEMENT_POINTS; i += STEP) {
      const angle = Math.min(FULL_SCALE, Math.max(0, movement.curve[4 * i + side]));
      const x = PAD + (i / (MOVEMENT_POINTS - 1)) * (WIDTH - 2 * PAD);
      points.push(`${x.toFixed(1)},${(HEIGHT - PAD - (angle / FULL_SCALE) * (HEIGHT - 2 * PAD)).toFixed(1)}`);
    }
    return points.join(' ');
  };
  return (
    <Svg width={WIDTH} height={HEIGHT}>
      {[0, 1].filter((side) => movement.measures(side)).map((side) => (
        <Polyline key={side} points={line(side)} fill="none" stroke={side === 0 ? palette.left : palette.right}
          strokeWidth={2} strokeLinejoin="round" strokeLinecap="round" />
      ))}
    </Svg>
  );
};
