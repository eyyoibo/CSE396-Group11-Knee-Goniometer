/**
 * @file Figure2D.tsx
 * @brief The 2D figure: the whole body of the camera, the knees of the encoders.
 *
 * libkg says where everything is (kg_figure2d_layout()); this file only draws it,
 * like the desktop program (module2_desktop/src/figure/figure2d_widget.cpp):
 * all landmarks, both legs with a protractor at the knee, the camera's leg dashed.
 * With the simulator a shank can be dragged to bend the knee, but not from the front:
 * there the knee bends in the depth.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { useEffect, useRef, useState } from 'react';
import { GestureResponderEvent, StyleSheet, View } from 'react-native';
import Svg, { Circle, G, Line, Path, Polyline, Rect, Text as SvgText } from 'react-native-svg';

import { BodyState, Draw, Layout, libkg, Pose, SideIndex, View as FigureView } from '../../../modules/knee-goniometer';
import { BodyUpdate } from '../../figure/BodyTracker';
import { Text } from '../ui/Text';
import { useMotion } from '../../state/MotionContext';
import { palette, space, svgFont, type } from '../../theme';

const FRAME_MS = 40;
const DOUBLE_TAP_MS = 300;
const GRAB_RADIUS = 24; // a finger is wider than a mouse pointer
const MAX_DRAG_DEG = 140;
/** Two lines are always kept free above the figure. */
const CAPTION = 40;

const SIDE_COLOR = [palette.left, palette.right];
const SIDE_NAME = ['Left', 'Right'];
const BODY = '#C9D1D6';

/** Lines of the body without the legs, which are drawn on their own. */
const BODY_LINES: [number, number][] = [
  [9, 10], [11, 12], [11, 13], [13, 15], [15, 17], [15, 19], [15, 21], [17, 19], [12, 14],
  [14, 16], [16, 18], [16, 20], [16, 22], [18, 20], [11, 23], [12, 24], [23, 24],
];
/** Landmarks marked with a dot: shoulders, elbows, wrists and hips. */
const JOINTS = [11, 12, 13, 14, 15, 16, 23, 24];

interface Vec { x: number; y: number }

interface Drawing {
  out: Float64Array;
  tags: Vec[];
  scale: number;
  fromFront: boolean;
  caption: string;
  cameraKnee: [number, number];
}

const clamp = (x: number, low: number, high: number) => Math.min(Math.max(x, low), high);

const vec = (out: Float64Array, at: number): Vec => ({ x: out[at], y: out[at + 1] });
const landmark = (out: Float64Array, i: number) => vec(out, Layout.points + 3 * i);
const opacity = (out: Float64Array, i: number) => out[Layout.points + 3 * i + 2];
/** Where a value of a leg is in the layout. */
const legAt = (side: number, value: number) => Layout.legs + side * Draw.values + value;

/** "60°", or a dash if nothing is measured. */
const degrees = (deg: number, known: boolean) => (known && Number.isFinite(deg) ? `${Math.round(deg)}°` : '–');

const tagSize = (k: number) => ({ width: 48 * k, height: 23 * k });

function captionOf({ pose, live, kneesFromEncoder }: BodyUpdate): string {
  const encoders = kneesFromEncoder && live;
  const state = pose[Pose.state];
  if (state === BodyState.tracking || state === BodyState.hold) {
    return `Body from the camera, knees from the ${encoders ? 'encoders' : 'camera'}`;
  }
  return encoders ? 'Pose built from the encoder angles' : 'Resting pose, nothing is measured';
}

function layout(update: BodyUpdate, width: number, height: number): Omit<Drawing, 'tags'> & { targets: Vec[] } {
  const k = clamp(Math.min(width / 380, height / 340), 0.85, 1.9);
  const tag = tagSize(k);
  const view = new Float64Array(FigureView.values);
  const out = new Float64Array(Layout.values);
  view[FigureView.width] = width;
  view[FigureView.height] = height;
  view[FigureView.caption] = CAPTION;
  view[FigureView.tagWidth] = tag.width;
  view[FigureView.tagHeight] = tag.height;
  view[FigureView.arcRadius] = 26 * k;
  view[FigureView.tagDistance] = 14 * k;
  view[FigureView.leftKnee] = update.kneesFromEncoder ? update.encoder.left : Number.NaN;
  view[FigureView.rightKnee] = update.kneesFromEncoder ? update.encoder.right : Number.NaN;
  view.set(update.cameraKnee, FigureView.leftCameraKnee);
  libkg.figureLayout(update.body, view, out);
  const targets = [0, 1].map((side) => {
    const knee = vec(out, legAt(side, Draw.knee));
    const at = vec(out, legAt(side, Draw.tag));
    return { x: at.x - knee.x, y: at.y - knee.y };
  });
  return { out, scale: k, fromFront: update.fromFront, caption: captionOf(update), cameraKnee: update.cameraKnee, targets };
}

function distanceToLine(p: Vec, a: Vec, b: Vec): number {
  const [dx, dy] = [b.x - a.x, b.y - a.y];
  const along = clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / (dx * dx + dy * dy || 1), 0, 1);
  return Math.hypot(p.x - a.x - along * dx, p.y - a.y - along * dy);
}

const Head: React.FC<{ out: Float64Array; k: number }> = ({ out, k }) => {
  const visible = 0.75 * opacity(out, 0);
  if (visible < 0.02) {
    return null;
  }
  const centre = vec(out, Layout.headX);
  const radius = out[Layout.headRadius];
  const middle = (a: Vec, b: Vec) => ({ x: (a.x + b.x) / 2, y: (a.y + b.y) / 2 });
  const ears = middle(landmark(out, 7), landmark(out, 8));
  const shoulders = middle(landmark(out, 11), landmark(out, 12));
  const nose = landmark(out, 0);
  const reach = Math.hypot(nose.x - ears.x, nose.y - ears.y);
  const neck = Math.hypot(shoulders.x - centre.x, shoulders.y - centre.y);
  const towards = (to: Vec, from: Vec, length: number, distance: number) => ({
    x: centre.x + ((to.x - from.x) * distance) / length, y: centre.y + ((to.y - from.y) * distance) / length,
  });
  const line = (a: Vec, b: Vec) => (
    <Line x1={a.x} y1={a.y} x2={b.x} y2={b.y} stroke={BODY} strokeOpacity={visible} strokeWidth={2.6 * k} strokeLinecap="round" />
  );
  return (
    <G>
      <Circle cx={centre.x} cy={centre.y} r={radius} fill="none" stroke={BODY} strokeOpacity={visible} strokeWidth={2.6 * k} />
      {/* Nose and eyes show where the person looks, also when the head nods. */}
      {reach > 0.4 * radius && line(towards(nose, ears, reach, radius), towards(nose, ears, reach, 1.3 * radius))}
      {[2, 5].map((eye) => {
        const at = landmark(out, eye);
        return <Circle key={eye} cx={at.x} cy={at.y} r={1.6 * k} fill={BODY} fillOpacity={0.75 * opacity(out, eye)} />;
      })}
      {neck > radius && line(towards(shoulders, centre, neck, radius), shoulders)}
    </G>
  );
};

const Stool: React.FC<{ out: Float64Array; k: number }> = ({ out, k }) => {
  const seat = out[Layout.seat];
  if (seat <= 0) {
    return null;
  }
  const near = out[Layout.nearSide];
  const hip = vec(out, legAt(near === SideIndex.left ? 0 : 1, Draw.hip));
  const forward = near === SideIndex.right ? 1 : -1;
  const [size, ground] = [out[Layout.scale], out[Layout.groundY]];
  // From the front the seat lies evenly about the middle of the hips.
  const middle = (out[legAt(0, Draw.hip)] + out[legAt(1, Draw.hip)]) / 2 + forward * 0.02 * (1 - out[Layout.front]) * size;
  const top = hip.y + 7 * k;
  const back = middle - forward * 0.15 * size;
  const front = middle + forward * 0.15 * size;
  const inset = forward * 0.03 * size;
  return (
    <G stroke={palette.faint} strokeLinecap="round" strokeOpacity={0.6 * seat} strokeWidth={2.5 * k}>
      <Line x1={back} y1={top} x2={front} y2={top} strokeWidth={4 * k} strokeOpacity={0.9 * seat} />
      <Line x1={back + inset} y1={top} x2={back} y2={ground} />
      <Line x1={front - inset} y1={top} x2={front} y2={ground} />
    </G>
  );
};

const Leg: React.FC<{ out: Float64Array; side: number; k: number }> = ({ out, side, k }) => {
  const at = (value: number) => vec(out, legAt(side, value));
  const value = (place: number) => out[legAt(side, place)];
  const color = SIDE_COLOR[side];
  const [hip, knee, ankle, heel, toe] = [Draw.hip, Draw.knee, Draw.ankle, Draw.heel, Draw.toe].map(at);
  const [start, end, cameraAnkle] = [Draw.arcStart, Draw.arcEnd, Draw.cameraAnkle].map(at);
  const sweep = value(Draw.arcSweep);
  const radius = value(Draw.arcRadius);
  // Somebody who faces the camera bends the knee in the depth: the arc means nothing then.
  const arc = 1 - out[Layout.front];
  return (
    <G stroke={color} strokeLinecap="round" fill="none">
      <Polyline points={`${hip.x},${hip.y} ${knee.x},${knee.y} ${ankle.x},${ankle.y}`} strokeWidth={5 * k} strokeLinejoin="round" />
      <Polyline points={[ankle, heel, toe, ankle].map((p) => `${p.x},${p.y}`).join(' ')} strokeWidth={3 * k} strokeLinejoin="round" />
      {value(Draw.camera) !== 0 && arc > 0 && (
        <Line x1={knee.x} y1={knee.y} x2={cameraAnkle.x} y2={cameraAnkle.y} stroke={palette.camera} strokeOpacity={arc} strokeWidth={2.5 * k}
          strokeDasharray={[6 * k, 5 * k]} />
      )}
      {sweep !== 0 && arc > 0 && (
        <Path strokeOpacity={arc} strokeWidth={1.5 * k}
          d={`M${start.x} ${start.y}A${radius} ${radius} 0 0 ${sweep > 0 ? 1 : 0} ${end.x} ${end.y}`} />
      )}
      {arc > 0 && Array.from({ length: value(Draw.ticks) }, (_, i) => {
        const [a, b] = [at(Draw.tick + 4 * i), at(Draw.tick + 4 * i + 2)];
        return <Line key={i} x1={a.x} y1={a.y} x2={b.x} y2={b.y} strokeOpacity={arc} strokeWidth={k} />;
      })}
      <Circle cx={knee.x} cy={knee.y} r={5 * k} fill={palette.base} strokeWidth={2 * k} />
    </G>
  );
};

const Tag: React.FC<{ out: Float64Array; side: number; at: Vec; k: number }> = ({ out, side, at, k }) => {
  const knee = vec(out, legAt(side, Draw.knee));
  const { width, height } = tagSize(k);
  const distance = Math.hypot(at.x - knee.x, at.y - knee.y);
  const color = SIDE_COLOR[side];
  const edge = (5 * k) / Math.max(1, distance);
  return (
    <G>
      {distance > 5 * k && (
        <Line x1={knee.x + (at.x - knee.x) * edge} y1={knee.y + (at.y - knee.y) * edge} x2={at.x} y2={at.y}
          stroke={color} strokeOpacity={0.6} strokeWidth={k} />
      )}
      <Rect x={at.x - width / 2} y={at.y - height / 2} width={width} height={height} rx={4 * k} fill={palette.base}
        stroke={color} strokeWidth={1.5 * k} />
      <SvgText x={at.x} y={at.y + 5 * k} fill={color} fontFamily={svgFont} fontSize={14 * k} fontWeight="700" textAnchor="middle">
        {degrees(out[legAt(side, Draw.angle)], out[legAt(side, Draw.known)] !== 0)}
      </SvgText>
    </G>
  );
};

export const Figure2D: React.FC<{
  height: number;
  /** Simulator: a shank is dragged to this angle; null = automatic again. */
  onDragKnee?: (angle: number | null) => void;
  testID?: string;
}> = ({ height, onDragKnee, testID }) => {
  const { subscribeBody } = useMotion();
  const [width, setWidth] = useState(0);
  const [drawing, setDrawing] = useState<Drawing | null>(null);
  const shown = useRef<Drawing | null>(null);
  const lastTime = useRef(0);
  /** The tags glide to a new place, for example when they start to overlap. */
  const tagOffsets = useRef<Vec[] | null>(null);
  const lastTap = useRef(0);
  const grabbed = useRef<{ hip: Vec; knee: Vec; sign: number; offset: number } | null>(null);

  useEffect(() => {
    tagOffsets.current = null;
    if (width === 0) {
      return undefined;
    }
    return subscribeBody((update) => {
      const dt = update.t - lastTime.current;
      if (dt < FRAME_MS && shown.current !== null) {
        return;
      }
      lastTime.current = update.t;
      const { targets, ...next } = layout(update, width, height);
      const old = tagOffsets.current;
      const weight = 1 - Math.exp(-dt / 80);
      const offsets = old === null ? targets : targets.map((to, i) => ({
        x: old[i].x + (to.x - old[i].x) * weight, y: old[i].y + (to.y - old[i].y) * weight,
      }));
      tagOffsets.current = offsets;
      const size = tagSize(next.scale);
      const tags = offsets.map((offset, side) => {
        const knee = vec(next.out, legAt(side, Draw.knee));
        return {
          x: clamp(knee.x + offset.x, size.width / 2 + 2, width - size.width / 2 - 2),
          y: clamp(knee.y + offset.y, CAPTION + size.height / 2, next.out[Layout.groundY] - 2 - size.height / 2),
        };
      });
      shown.current = { ...next, tags };
      setDrawing(shown.current);
    });
  }, [subscribeBody, width, height]);

  /**
   * The finger turns about the knee where it was grabbed. The live knee cannot be used: it
   * moves with the angle, so the leg would run away under a finger that stands still.
   */
  const dragTo = (e: GestureResponderEvent) => {
    const leg = grabbed.current;
    if (leg !== null && onDragKnee !== undefined) {
      const { locationX: x, locationY: y } = e.nativeEvent;
      const deg = libkg.flexionDragged(leg.hip.x, leg.hip.y, leg.knee.x, leg.knee.y, x, y, leg.sign);
      onDragKnee(Math.round(clamp(deg + leg.offset, 0, MAX_DRAG_DEG)));
    }
  };

  const grab = (e: GestureResponderEvent) => {
    const now = Date.now();
    if (now - lastTap.current < DOUBLE_TAP_MS) {
      lastTap.current = 0;
      grabbed.current = null;
      onDragKnee?.(null);
      return;
    }
    lastTap.current = now;
    grabbed.current = null;
    const out = shown.current?.out;
    if (out === undefined) {
      return;
    }
    const finger = { x: e.nativeEvent.locationX, y: e.nativeEvent.locationY };
    const near = out[Layout.nearSide] === SideIndex.left ? 0 : 1;
    const side = [near, 1 - near].find((s) => {
      const [knee, ankle, toe] = [Draw.knee, Draw.ankle, Draw.toe].map((v) => vec(out, legAt(s, v)));
      return Math.min(distanceToLine(finger, knee, ankle), distanceToLine(finger, ankle, toe)) <= GRAB_RADIUS;
    });
    if (side !== undefined) {
      const hip = vec(out, legAt(side, Draw.hip));
      const knee = vec(out, legAt(side, Draw.knee));
      const sign = out[legAt(side, Draw.sign)];
      const angle = out[legAt(side, Draw.angle)];
      // The leg is grabbed beside its middle line: no jump.
      const offset = angle - libkg.flexionDragged(hip.x, hip.y, knee.x, knee.y, finger.x, finger.y, sign);
      grabbed.current = { hip, knee, sign, offset };
      dragTo(e);
    }
  };

  const out = drawing?.out;
  const k = drawing?.scale ?? 1;
  const near = out?.[Layout.nearSide] === SideIndex.left ? 0 : 1;
  const reading = (side: number) => (out === undefined ? '–' : degrees(out[legAt(side, Draw.angle)], out[legAt(side, Draw.known)] !== 0));
  const cameraSide = drawing?.cameraKnee.findIndex(Number.isFinite) ?? -1;
  const fromFront = drawing?.fromFront ?? false;
  const canDrag = onDragKnee !== undefined && !fromFront;
  const spoken = (side: number) => reading(side).replace('°', ' degrees').replace('–', 'not measured');

  return (
    <View
      style={{ height }}
      onLayout={(e) => setWidth(e.nativeEvent.layout.width)}
      testID={testID}
      onStartShouldSetResponder={() => canDrag}
      onMoveShouldSetResponder={() => grabbed.current !== null}
      onResponderGrant={grab}
      onResponderMove={dragTo}
      onResponderTerminationRequest={() => grabbed.current === null}
      accessibilityLabel={`2D figure, left knee ${spoken(0)}, right knee ${spoken(1)}`}
    >
      {drawing !== null && out !== undefined && width > 0 && (
        <>
          <Svg width={width} height={height} pointerEvents="none">
            <Line x1={16} x2={width - 16} y1={out[Layout.groundY]} y2={out[Layout.groundY]} stroke={palette.line} strokeWidth={k} />
            <Stool out={out} k={k} />
            {BODY_LINES.map(([a, b]) => {
              const visible = Math.min(opacity(out, a), opacity(out, b));
              const thin = a === 9 || (a >= 15 && b >= 17 && b <= 22);
              const [from, to] = [landmark(out, a), landmark(out, b)];
              return visible > 0.02 && (
                <Line key={`${a}-${b}`} x1={from.x} y1={from.y} x2={to.x} y2={to.y} stroke={BODY} strokeOpacity={0.75 * visible}
                  strokeWidth={(thin ? 1.8 : 3) * k} strokeLinecap="round" />
              );
            })}
            {JOINTS.map((i) => {
              const at = landmark(out, i);
              return <Circle key={i} cx={at.x} cy={at.y} r={2.6 * k} fill={BODY} fillOpacity={opacity(out, i)} />;
            })}
            <Head out={out} k={k} />
            <Leg out={out} side={1 - near} k={k} />
            <Leg out={out} side={near} k={k} />
            <Tag out={out} side={1 - near} at={drawing.tags[1 - near]} k={k} />
            <Tag out={out} side={near} at={drawing.tags[near]} k={k} />
          </Svg>
          <Text style={[type.small, styles.caption]} pointerEvents="none">{drawing.caption}</Text>
          <View style={[styles.below, { top: out[Layout.groundY] + 4 }]} pointerEvents="none">
            <View style={styles.readout} testID={testID === undefined ? undefined : `${testID}-readout`}>
              {(fromFront ? [1, 0] : [0, 1]).map((side) => ( // in the order of the legs above
                <Text key={side} style={[type.value, { color: SIDE_COLOR[side] }]}>
                  {`${SIDE_NAME[side]}${cameraSide < 0 ? ' knee' : ''} ${reading(side)}`}
                </Text>
              ))}
              {cameraSide >= 0 && (
                <Text style={[type.value, { color: palette.camera }]}>{`Camera ${degrees(drawing.cameraKnee[cameraSide], true)}`}</Text>
              )}
            </View>
            {(canDrag || fromFront) && (
              <Text style={[type.small, styles.hint]}>
                {fromFront ? 'The knees bend towards you: read the numbers' : 'Drag a shank to bend, double tap: automatic'}
              </Text>
            )}
          </View>
        </>
      )}
    </View>
  );
};

const styles = StyleSheet.create({
  caption: {
    position: 'absolute',
    left: space.m,
    right: space.m,
    top: space.s,
  },
  below: {
    position: 'absolute',
    left: space.m,
    right: space.m,
  },
  readout: {
    flexDirection: 'row',
    justifyContent: 'space-around',
  },
  hint: {
    textAlign: 'center',
    marginTop: 2,
  },
});
