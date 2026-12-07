/**
 * @file SimulatedCameraView.tsx
 * @brief Draws the simulated camera's pose like the real camera HUD
 *        (skeleton, measured leg, protractor arc), without a camera.
 */

import React, { useEffect, useRef, useState } from 'react';
import { LayoutChangeEvent, View } from 'react-native';
import Svg, { Circle, Line, Path, Rect, Text as SvgText } from 'react-native-svg';

import { edgeSide, LEG, POSE_CONNECTIONS } from '../../pose/landmarks';
import { flexionTowards, kneeTagAt, protractor } from '../../sim/figure2d';
import { PoseUpdate, useMotion } from '../../state/MotionContext';
import { palette, svgFont } from '../../theme';

const COLORS = { left: palette.left, right: palette.right, center: palette.text };

export const SimulatedCameraView: React.FC<{ height: number }> = ({ height }) => {
  const { subscribePose } = useMotion();
  const [width, setWidth] = useState(0);
  const [update, setUpdate] = useState<PoseUpdate | null>(null);
  const last = useRef(0);

  useEffect(() => subscribePose((u) => {
    const now = Date.now();
    if (u.fromCamera && now - last.current >= 50) {
      last.current = now;
      setUpdate(u);
    }
  }), [subscribePose]);

  const onLayout = (e: LayoutChangeEvent) => setWidth(e.nativeEvent.layout.width);
  if (update === null || width === 0) {
    return <View style={{ height, backgroundColor: palette.base }} onLayout={onLayout} />;
  }
  const { frame, measuredSide } = update;
  // Fit the image (contain), like the real camera view.
  const scale = Math.min(width / frame.width, height / frame.height);
  const ox = (width - frame.width * scale) / 2;
  const oy = (height - frame.height * scale) / 2;
  const pts = frame.image.map((p) => ({ x: ox + p.x * frame.width * scale, y: oy + p.y * frame.height * scale, v: p.visibility }));
  const side = measuredSide ?? 'left';
  const leg = LEG[side];
  const angle = flexionTowards(pts[leg.hip], pts[leg.knee], pts[leg.ankle]);
  const sign = Math.sign((pts[leg.knee].x - pts[leg.hip].x) * (pts[leg.ankle].y - pts[leg.knee].y)
    - (pts[leg.knee].y - pts[leg.hip].y) * (pts[leg.ankle].x - pts[leg.knee].x)) || 1;
  const p = protractor(pts[leg.hip], pts[leg.knee], angle, 30, sign);
  const TAG = { w: 48, h: 24 };
  const tag = kneeTagAt(pts[leg.hip], pts[leg.knee], sign, 12, TAG, { width, height, top: 0, bottom: height });
  return (
    <View style={{ height }} onLayout={onLayout} accessibilityLabel="Simulated camera picture">
      <Svg width={width} height={height}>
        <Rect x={ox} y={oy} width={frame.width * scale} height={frame.height * scale} fill={palette.surface} />
        {POSE_CONNECTIONS.map(([a, b]) => {
          const strong = (a === leg.hip && b === leg.knee) || (a === leg.knee && b === leg.ankle);
          return (
            <Line key={`${a}-${b}`} x1={pts[a].x} y1={pts[a].y} x2={pts[b].x} y2={pts[b].y}
              stroke={COLORS[edgeSide(a, b)]} strokeOpacity={strong ? 1 : 0.75} strokeWidth={strong ? 4 : 2} strokeLinecap="round" />
          );
        })}
        {pts.map((q, i) => (i >= 11 ? (
          <Circle key={i} cx={q.x} cy={q.y} r={3} fill={palette.base} stroke={COLORS[edgeSide(i, i)]} strokeWidth={1.4} />
        ) : null))}
        {p.arc !== '' && <Path d={p.arc} stroke={palette.camera} strokeWidth={2} fill="none" />}
        {p.ticks.map(([a, b], i) => (
          <Line key={`t${i}`} x1={a.x} y1={a.y} x2={b.x} y2={b.y} stroke={palette.camera} strokeWidth={1.2} />
        ))}
        <Rect x={tag.x - TAG.w / 2} y={tag.y - TAG.h / 2} width={TAG.w} height={TAG.h} rx={5}
          fill={palette.base} fillOpacity={0.85} stroke={palette.camera} strokeWidth={1.5} />
        <SvgText fontFamily={svgFont} x={tag.x} y={tag.y + 5} fill={palette.camera} fontSize={15} fontWeight="700" textAnchor="middle">
          {`${Math.round(angle)}°`}
        </SvgText>
      </Svg>
    </View>
  );
};
