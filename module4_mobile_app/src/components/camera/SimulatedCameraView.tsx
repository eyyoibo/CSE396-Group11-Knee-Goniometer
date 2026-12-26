/**
 * @file SimulatedCameraView.tsx
 * @brief Draws the simulated camera's picture like the real camera view
 *        (skeleton, measured leg, knee angle), without a camera.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { useEffect, useRef, useState } from 'react';
import { StyleSheet, View } from 'react-native';
import Svg, { Circle, Line, Path, Rect, Text as SvgText } from 'react-native-svg';

import { edgeSide, LEG, PoseFrame, POSE_CONNECTIONS, Side } from '../../pose/landmarks';
import { flexionAngle } from '../../pose/kneeAngles';
import { Text } from '../ui/Text';
import { useMotion } from '../../state/MotionContext';
import { palette, space, svgFont, type } from '../../theme';

const FRAME_MS = 50;
const COLORS = { left: palette.left, right: palette.right, center: palette.text };
const ARC = 28;
const TAG = { width: 48, height: 24 };

interface Point { x: number; y: number }

/** Arc at the knee from the continuation of the thigh to the shank. */
function kneeArc(hip: Point, knee: Point, ankle: Point): string {
  const thigh = Math.atan2(knee.y - hip.y, knee.x - hip.x);
  const shank = Math.atan2(ankle.y - knee.y, ankle.x - knee.x);
  const at = (angle: number) => `${knee.x + ARC * Math.cos(angle)} ${knee.y + ARC * Math.sin(angle)}`;
  return `M${at(thigh)}A${ARC} ${ARC} 0 0 ${Math.sin(shank - thigh) > 0 ? 1 : 0} ${at(shank)}`;
}

export const SimulatedCameraView: React.FC<{ height: number; compact?: boolean }> = ({ height, compact = false }) => {
  const { subscribeBody } = useMotion();
  const [width, setWidth] = useState(0);
  const [picture, setPicture] = useState<{ frame: PoseFrame | null; side: Side; note: string }>(
    { frame: null, side: 'left', note: '' },
  );
  const last = useRef(0);

  useEffect(() => subscribeBody((u) => {
    if (u.t - last.current >= FRAME_MS) {
      last.current = u.t;
      setPicture({ frame: u.frame, side: u.measuredSide ?? 'left', note: u.note });
    }
  }), [subscribeBody]);

  const { frame, side, note } = picture;
  if (frame === null || width === 0) {
    return (
      <View style={[styles.empty, { height }]} onLayout={(e) => setWidth(e.nativeEvent.layout.width)}>
        {!compact && <Text style={[type.body, styles.text]}>{note}</Text>}
      </View>
    );
  }
  // Fit the image (contain), like the real camera view.
  const scale = Math.min(width / frame.width, height / frame.height);
  const ox = (width - frame.width * scale) / 2;
  const oy = (height - frame.height * scale) / 2;
  const pts = frame.image.map((p) => ({ x: ox + p.x * frame.width * scale, y: oy + p.y * frame.height * scale }));
  const leg = LEG[side];
  const [hip, knee, ankle] = [pts[leg.hip], pts[leg.knee], pts[leg.ankle]];
  const front = knee.x < hip.x || (knee.x === hip.x && pts[leg.foot].x < ankle.x) ? -1 : 1;
  const tag = { x: knee.x + front * (ARC + 12 + TAG.width / 2), y: knee.y };
  return (
    <View style={{ height }} onLayout={(e) => setWidth(e.nativeEvent.layout.width)} accessibilityLabel="Simulated camera picture">
      <Svg width={width} height={height}>
        <Rect x={ox} y={oy} width={frame.width * scale} height={frame.height * scale} fill={palette.surfaceHigh} />
        {POSE_CONNECTIONS.map(([a, b]) => {
          const strong = (a === leg.hip && b === leg.knee) || (a === leg.knee && b === leg.ankle);
          return (
            <Line key={`${a}-${b}`} x1={pts[a].x} y1={pts[a].y} x2={pts[b].x} y2={pts[b].y}
              stroke={COLORS[edgeSide(a, b)]} strokeOpacity={strong ? 1 : 0.75} strokeWidth={(strong ? 4 : 2) * (compact ? 0.5 : 1)} strokeLinecap="round" />
          );
        })}
        {pts.map((p, i) => (
          <Circle key={i} cx={p.x} cy={p.y} r={(i < 11 ? 1.6 : 3) * (compact ? 0.4 : 1)} fill={palette.base} stroke={COLORS[edgeSide(i, i)]}
            strokeWidth={i < 11 ? 1 : 1.4} />
        ))}
        {!compact && (
          <>
        <Path d={kneeArc(hip, knee, ankle)} stroke={palette.camera} strokeWidth={2} fill="none" />
        <Rect x={tag.x - TAG.width / 2} y={tag.y - TAG.height / 2} width={TAG.width} height={TAG.height} rx={5}
          fill={palette.base} fillOpacity={0.85} stroke={palette.camera} strokeWidth={1.5} />
        <SvgText fontFamily={svgFont} x={tag.x} y={tag.y + 5} fill={palette.camera} fontSize={15} fontWeight="700" textAnchor="middle">
          {`${Math.round(flexionAngle(hip, knee, ankle))}°`}
        </SvgText>
          </>
        )}
      </Svg>
    </View>
  );
};

const styles = StyleSheet.create({
  empty: {
    alignItems: 'center',
    justifyContent: 'center',
    padding: space.xl,
    backgroundColor: palette.base,
  },
  text: {
    textAlign: 'center',
  },
});
