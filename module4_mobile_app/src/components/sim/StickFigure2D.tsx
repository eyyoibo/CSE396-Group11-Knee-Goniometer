/**
 * @file StickFigure2D.tsx
 * @brief 2D simulation: the whole body follows the camera, the knees the encoders.
 *
 * - Camera running: all 33 landmarks are redrawn on a clean stage, so the
 *   figure moves together with the camera picture. The measured camera leg
 *   is drawn dashed in the camera colour; each encoder shank is drawn solid
 *   from the same knee at the encoder angle, with a protractor arc.
 * - Camera off: the pose is built from the encoder angles (Module 2's
 *   stick figure), both legs solid.
 * - Simulator: drag the near (left) shank to hold the simulated knees at
 *   that angle; double tap to return to the automatic squat.
 */

import React, { useEffect, useRef, useState } from 'react';
import { GestureResponderEvent, LayoutChangeEvent, StyleSheet, Text, View } from 'react-native';
import Svg, { Circle, G, Line, Path, Rect, Text as SvgText } from 'react-native-svg';

import { edgeSide, LEG, POSE_CONNECTIONS, Side } from '../../pose/landmarks';
import {
  applyFit, bendSign, blendFit, Box, Fit, fitBody, flexionTowards, GROUND, imagePoints, kneeTagAt, protractor, separateTags,
  shankAt, Vec,
} from '../../sim/figure2d';
import { PoseUpdate, useMotion } from '../../state/MotionContext';
import { palette, space, type, svgFont } from '../../theme';

const FRAME_MS = 50;

/** Knee angle tag size (px) and the space kept for the caption. */
const TAG = { w: 46, h: 22 };
const CAPTION_H = 38;
const ARC_R = 26;

interface StickFigure2DProps {
  height: number;
  /** Simulator: drag the knee (calls onDragKnee with an angle, null on double tap). */
  onDragKnee?: (angle: number | null) => void;
  testID?: string;
}

interface LegDraw {
  side: Side;
  hip: Vec;
  knee: Vec;
  ankle: Vec;
  toe: Vec;
  angle: number;
  sign: number;
}

const SIDE_COLOR: Record<Side | 'center', string> = { left: palette.left, right: palette.right, center: palette.muted };

interface Drawing {
  tags: Record<Side, Vec>;
  pts: Vec[];
  visible: boolean[];
  legs: Record<Side, LegDraw>;
  fromCamera: boolean;
  measuredSide: Side | null;
  headRadius: number;
}

/** Screen geometry of one pose update (runs in the pose feed callback, not in render). */
function layoutPose(update: PoseUpdate, width: number, height: number, prevFit: Fit | null): { drawing: Drawing; fit: Fit } {
  const { frame, fromCamera, encoder, measuredSide } = update;
  const fit = blendFit(prevFit, fitBody(frame, width, height), fromCamera ? 0.25 : 1);
  const pts = imagePoints(frame).map((p) => applyFit(p, fit));
  const legs = {} as Record<Side, LegDraw>;
  (['left', 'right'] as Side[]).forEach((side) => {
    const leg = LEG[side];
    const hip = pts[leg.hip];
    const knee = pts[leg.knee];
    const camAnkle = pts[leg.ankle];
    const sign = bendSign(hip, knee, camAnkle, pts[leg.heel], pts[leg.foot]);
    const encAngle = encoder[side];
    const useEnc = fromCamera && Number.isFinite(encAngle);
    const thighLen = Math.hypot(knee.x - hip.x, knee.y - hip.y);
    const shankLen = Math.hypot(camAnkle.x - knee.x, camAnkle.y - knee.y) || thighLen * 0.95;
    const ankle = useEnc ? shankAt(hip, knee, encAngle, shankLen, sign) : camAnkle;
    const footVec = { x: pts[leg.foot].x - camAnkle.x, y: pts[leg.foot].y - camAnkle.y };
    const angle = useEnc
      ? encAngle
      : Number.isFinite(encAngle) && !fromCamera ? encAngle : flexionTowards(hip, knee, camAnkle);
    legs[side] = { side, hip, knee, ankle, toe: { x: ankle.x + footVec.x, y: ankle.y + footVec.y }, angle, sign };
  });
  const midShoulder = { x: (pts[11].x + pts[12].x) / 2, y: (pts[11].y + pts[12].y) / 2 };
  const box: Box = { width, height, top: CAPTION_H, bottom: height * GROUND - 2 };
  const tagOf = (side: Side) => {
    const l = legs[side];
    return kneeTagAt(l.hip, l.knee, l.sign, 14, TAG, box);
  };
  const [left, right] = separateTags(tagOf('left'), tagOf('right'), TAG, box);
  return {
    fit,
    drawing: {
      tags: { left, right },
      pts,
      visible: frame.image.map((p) => p.visibility >= 0.3),
      legs,
      fromCamera,
      measuredSide,
      headRadius: Math.max(7, 0.4 * Math.hypot(pts[0].x - midShoulder.x, pts[0].y - midShoulder.y)),
    },
  };
}

export const StickFigure2D: React.FC<StickFigure2DProps> = ({ height, onDragKnee, testID }) => {
  const { subscribePose } = useMotion();
  const [width, setWidth] = useState(0);
  const [drawing, setDrawing] = useState<Drawing | null>(null);
  const widthRef = useRef(0);
  const last = useRef(0);
  const fitRef = useRef<Fit | null>(null);
  const legsRef = useRef<Record<Side, LegDraw> | null>(null);
  const lastTap = useRef(0);

  useEffect(() => subscribePose((u) => {
    const now = Date.now();
    if (widthRef.current === 0 || now - last.current < FRAME_MS) {
      return;
    }
    last.current = now;
    const next = layoutPose(u, widthRef.current, height, fitRef.current);
    fitRef.current = next.fit;
    legsRef.current = next.drawing.legs;
    setDrawing(next.drawing);
  }), [subscribePose, height]);

  const dragEnabled = onDragKnee !== undefined;

  /** A second tap within 300 ms releases the knee; otherwise the touch starts a drag. */
  const grant = (e: GestureResponderEvent) => {
    const now = Date.now();
    if (now - lastTap.current < 300) {
      onDragKnee?.(null);
      lastTap.current = 0;
      return;
    }
    lastTap.current = now;
    drag(e);
  };

  function drag(e: GestureResponderEvent) {
    const legs = legsRef.current;
    if (legs === null || onDragKnee === undefined) {
      return;
    }
    const point = { x: e.nativeEvent.locationX, y: e.nativeEvent.locationY };
    onDragKnee(Math.round(flexionTowards(legs.left.hip, legs.left.knee, point)));
  }

  const onLayout = (e: LayoutChangeEvent) => {
    const w = e.nativeEvent.layout.width;
    if (w !== widthRef.current) {
      widthRef.current = w;
      fitRef.current = null;
      last.current = 0;
      setWidth(w);
    }
  };

  const legIndices = new Set<number>();
  (['left', 'right'] as Side[]).forEach((s) => {
    const l = LEG[s];
    [l.knee, l.ankle, l.heel, l.foot].forEach((i) => legIndices.add(i));
  });

  return (
    <View
      style={{ height }}
      onLayout={onLayout}
      testID={testID}
      onStartShouldSetResponder={() => dragEnabled}
      onMoveShouldSetResponder={() => dragEnabled}
      onResponderGrant={grant}
      onResponderMove={drag}
      onResponderTerminationRequest={() => false}
      accessibilityLabel={drawing === null ? '2D figure' : `2D figure, left knee ${drawing.legs.left.angle.toFixed(0)} degrees, right knee ${drawing.legs.right.angle.toFixed(0)} degrees`}>
      {drawing !== null && width > 0 && (
        <Svg width={width} height={height}>
          <Line x1={16} x2={width - 16} y1={height * GROUND} y2={height * GROUND} stroke={palette.line} strokeWidth={1} />
          {POSE_CONNECTIONS.map(([a, b]) => {
            // Shanks and feet are drawn per leg below (encoder or camera).
            if (legIndices.has(a) && legIndices.has(b)) {
              return null;
            }
            if (!drawing.visible[a] || !drawing.visible[b]) {
              return null;
            }
            const sideOf = edgeSide(a, b);
            const isLegUpper = (a === 23 && b === 25) || (a === 24 && b === 26);
            return (
              <Line key={`${a}-${b}`} x1={drawing.pts[a].x} y1={drawing.pts[a].y} x2={drawing.pts[b].x} y2={drawing.pts[b].y}
                stroke={isLegUpper ? SIDE_COLOR[sideOf] : palette.text} strokeOpacity={isLegUpper ? 1 : 0.7}
                strokeWidth={isLegUpper ? 5 : 3} strokeLinecap="round" />
            );
          })}
          {/* head */}
          {drawing.visible[0] && (
            <Circle cx={drawing.pts[0].x} cy={drawing.pts[0].y} r={drawing.headRadius}
              stroke={palette.text} strokeOpacity={0.7} strokeWidth={2.5} fill="none" />
          )}
          {/* legs: far (right) first, near (left) on top */}
          {(['right', 'left'] as Side[]).map((side) => {
            const l = drawing.legs[side];
            const color = SIDE_COLOR[side];
            const camLeg = drawing.fromCamera && drawing.measuredSide === side;
            const p = protractor(l.hip, l.knee, l.angle, ARC_R, l.sign);
            const tag = drawing.tags[side];
            const camAnkle = drawing.pts[LEG[side].ankle];
            return (
              <G key={side}>
                <Line x1={l.knee.x} y1={l.knee.y} x2={l.ankle.x} y2={l.ankle.y} stroke={color} strokeWidth={5} strokeLinecap="round" />
                <Line x1={l.ankle.x} y1={l.ankle.y} x2={l.toe.x} y2={l.toe.y} stroke={color} strokeWidth={3.5} strokeLinecap="round" />
                {camLeg && (
                  <Line x1={l.knee.x} y1={l.knee.y} x2={camAnkle.x} y2={camAnkle.y} stroke={palette.camera} strokeWidth={2.5}
                    strokeDasharray="6,5" strokeLinecap="round" />
                )}
                {p.arc !== '' && <Path d={p.arc} stroke={color} strokeWidth={1.5} fill="none" />}
                {p.ticks.map(([a, b], i) => (
                  <Line key={i} x1={a.x} y1={a.y} x2={b.x} y2={b.y} stroke={color} strokeWidth={1} />
                ))}
                <Circle cx={l.knee.x} cy={l.knee.y} r={5} fill={palette.base} stroke={color} strokeWidth={2} />
                <Line x1={l.knee.x} y1={l.knee.y} x2={tag.x} y2={tag.y} stroke={color} strokeOpacity={0.5} strokeWidth={1} />
                <Rect x={tag.x - TAG.w / 2} y={tag.y - TAG.h / 2} width={TAG.w} height={TAG.h} rx={4}
                  fill={palette.base} stroke={color} strokeWidth={1.5} />
                <SvgText fontFamily={svgFont} x={tag.x} y={tag.y + 5} fill={color} fontSize={14} fontWeight="700" textAnchor="middle">
                  {`${Math.round(l.angle)}°`}
                </SvgText>
              </G>
            );
          })}
        </Svg>
      )}
      {drawing !== null && (
        <View style={[styles.readout, { top: height * GROUND + 6 }]} pointerEvents="none" testID={testID === undefined ? undefined : `${testID}-readout`}>
          {(['left', 'right'] as Side[]).map((side) => (
            <Text key={side} style={[styles.readoutText, { color: SIDE_COLOR[side] }]}>
              {`${side === 'left' ? 'Left' : 'Right'} knee ${Math.round(drawing.legs[side].angle)}°`}
            </Text>
          ))}
        </View>
      )}
      {drawing !== null && (
        <View style={styles.caption} pointerEvents="none">
          <Text style={type.small}>
            {drawing.fromCamera ? 'Body from the camera, knees from the encoders' : 'Pose built from the encoder angles'}
          </Text>
          {onDragKnee !== undefined && <Text style={type.small}>Drag the left shank to bend. Double tap to release.</Text>}
        </View>
      )}
    </View>
  );
};

const styles = StyleSheet.create({
  readout: {
    position: 'absolute',
    left: space.m,
    right: space.m,
    flexDirection: 'row',
    justifyContent: 'space-around',
  },
  readoutText: {
    ...type.value,
    fontWeight: '700',
  },
  caption: {
    position: 'absolute',
    left: space.m,
    top: space.s,
    right: space.m,
  },
});
