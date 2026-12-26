/**
 * @file CameraGuide.tsx
 * @brief Where the camera has to stand, and how the zero of the encoders is set.
 *        Text and drawing are those of the desktop program
 *        (module2_desktop/src/app/camera_guide.cpp).
 *
 * The distances and the numbers about what must be in the picture were measured
 * with the baseline recordings (module3_vision/README.md, "Camera placement").
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import React, { useState } from 'react';
import { ScrollView, StyleSheet, useWindowDimensions, View } from 'react-native';
import Svg, { Ellipse, G, Line, Polygon, Rect, Text as SvgText } from 'react-native-svg';

import { palette, radius, space, svgFont, type } from '../../theme';
import { FullScreen } from '../ui/FullScreen';
import { Segmented } from '../ui/primitives';
import { Text } from '../ui/Text';

/** Place of the person in the drawing, metres from the left. */
const PERSON = 3.0;

/** Side view of the room, to scale: 3.6 m wide, 2 m high. */
const RoomDrawing: React.FC<{ width: number }> = ({ width }) => {
  const metre = (width - 24) / 3.95;
  const height = 2.05 * metre + 40;
  const left = 12 + 0.33 * metre;
  const floor = height - 34;
  const x = (m: number) => left + m * metre;
  const y = (m: number) => floor - m * metre;
  const line = (from: [number, number], to: [number, number], color: string, thickness: number) => (
    <Line x1={x(from[0])} y1={y(from[1])} x2={x(to[0])} y2={y(to[1])} stroke={color} strokeWidth={thickness} strokeLinecap="round" />
  );
  /** Points are pixels; both ends have a head. */
  const arrow = (x1: number, y1: number, x2: number, y2: number) => {
    const angle = Math.atan2(y2 - y1, x2 - x1);
    const head = (px: number, py: number, back: number) => [-0.5, 0.5].map((turn) => (
      <Line key={`${back}${turn}`} x1={px} y1={py} x2={px + 7 * Math.cos(back + turn)} y2={py + 7 * Math.sin(back + turn)}
        stroke={palette.text} strokeWidth={1.4} />
    ));
    return (
      <G>
        <Line x1={x1} y1={y1} x2={x2} y2={y2} stroke={palette.text} strokeWidth={1.4} />
        {head(x1, y1, angle)}
        {head(x2, y2, angle + Math.PI)}
      </G>
    );
  };
  const below = floor + 12;
  return (
    <View accessible accessibilityRole="image" testID="camera-guide-drawing"
      accessibilityLabel="Drawing: the camera stands 2.5 to 3 metres beside the person at hip height">
      <Svg width={width} height={height}>
        <Polygon fill={palette.camera} fillOpacity={0.13}
          points={[[0.22, 0.95], [PERSON + 0.35, 1.98], [PERSON + 0.35, -0.08]].map(([a, b]) => `${x(a)},${y(b)}`).join(' ')} />
        {line([-0.3, 0], [3.6, 0], palette.muted, 1.5)}
        {line([0.1, 0.88], [0.1, 0.35], palette.muted, 3)}
        {line([0.1, 0.35], [-0.08, 0], palette.muted, 3)}
        {line([0.1, 0.35], [0.28, 0], palette.muted, 3)}
        <Rect x={x(0)} y={y(1.02)} width={0.18 * metre} height={0.14 * metre} rx={3} fill={palette.camera} />
        <Rect x={x(0.18)} y={y(0.99)} width={0.05 * metre} height={0.08 * metre} fill={palette.camera} />
        {/* The person is seen by the camera from the side, so here from the front. */}
        {line([PERSON - 0.17, 1.38], [PERSON - 0.25, 0.85], palette.muted, 0.07 * metre)}
        {line([PERSON + 0.17, 1.38], [PERSON + 0.25, 0.85], palette.muted, 0.07 * metre)}
        {line([PERSON, 1.32], [PERSON, 1.0], palette.muted, 0.27 * metre)}
        {line([PERSON - 0.09, 0.9], [PERSON - 0.1, 0.06], palette.left, 0.1 * metre)}
        {line([PERSON + 0.09, 0.9], [PERSON + 0.1, 0.06], palette.faint, 0.1 * metre)}
        <Ellipse cx={x(PERSON)} cy={y(1.63)} rx={0.1 * metre} ry={0.12 * metre} fill={palette.muted} />
        {arrow(x(0.1), below, x(PERSON), below)}
        <SvgText fontFamily={svgFont} x={x((0.1 + PERSON) / 2)} y={below + 17} fontSize={13} fill={palette.text} textAnchor="middle">
          2.5 to 3 m
        </SvgText>
        {arrow(x(0.5), y(0.02), x(0.5), y(0.95))}
        <SvgText fontFamily={svgFont} x={x(0.58)} y={y(0.5) + 4} fontSize={13} fill={palette.text}>hip height</SvgText>
      </Svg>
    </View>
  );
};

const STEPS: React.ReactNode[] = [
  <>Put the camera <Text style={{ fontWeight: 'bold' }}>2.5 to 3 m</Text> beside the person, at about hip height, level.</>,
  'The person stands with one side to the camera. The leg nearer to the camera is measured.',
  'Head to feet must be in the picture, at least shoulders to feet. With the legs alone the person was found in only '
    + '8 of 90 pictures.',
  'Leave room above the head and in front of the knees for the whole movement.',
  'Light the person, not the camera. A dim room lowers 30 pictures per second to 10 to 15.',
  'Nobody else in the picture; the knee is bare or in tight clothes.',
];

const ZERO_STEPS = [
  'Put on the brace; the encoder lies on the axis of the knee.',
  'Stand with both knees straight and press Zero (Z).',
  'Stand still. The app waits until both knees have not moved for one second, sets the zero and checks that both read '
    + '0 degrees.',
];

const Step: React.FC<{ number: number; children: React.ReactNode }> = ({ number, children }) => (
  <View style={styles.step}>
    <Text style={styles.number}>{`${number}.`}</Text>
    <Text style={[type.body, styles.stepText]}>{children}</Text>
  </View>
);

export const CameraGuide: React.FC<{ onClose: () => void }> = ({ onClose }) => {
  const [page, setPage] = useState<'placing' | 'calibration'>('placing');
  const { width, height } = useWindowDimensions();
  const [drawing, setDrawing] = useState(0);
  const wide = width > height;
  return (
    <FullScreen title="Camera guide" onClose={onClose} testID="camera-guide">
      <ScrollView contentContainerStyle={[styles.content, wide && styles.contentWide]}>
        <Segmented value={page} onChange={setPage} testID="camera-guide-page"
          options={[{ value: 'placing', label: 'Placing the camera' }, { value: 'calibration', label: 'Calibration' }]} />
        {page === 'placing' ? (
          <View style={[styles.placing, wide && styles.placingWide]}>
            <View style={[styles.drawing, wide && styles.half]} onLayout={(e) => setDrawing(e.nativeEvent.layout.width)}>
              {drawing > 0 && <RoomDrawing width={drawing} />}
            </View>
            <View style={[styles.steps, wide && styles.half]}>
              {STEPS.map((text, i) => <Step key={i} number={i + 1}>{text}</Step>)}
              <Text style={type.label}>
                Turning away from the side view makes the angle wrong: at 30 degrees, a knee bent by 45 degrees is
                measured as about 41.
              </Text>
            </View>
          </View>
        ) : (
          <View style={styles.steps}>
            {/* TODO(issues 56, 68-73): show the result here once the cameras are calibrated. */}
            <Text style={type.heading}>Encoders: set the zero</Text>
            {ZERO_STEPS.map((text, i) => <Step key={text} number={i + 1}>{text}</Step>)}
            <Text style={type.label}>
              Do this again after every connection, when the brace has slipped, and when the filter, the ratio or a
              direction was changed. The Dashboard shows when the zero was set.
            </Text>
            <Text style={[type.heading, styles.next]}>Camera: nothing to set</Text>
            <Text style={type.label}>
              One camera measures the angle in its picture, so what counts is that it stands exactly beside the person:
              see Placing the camera. A calibration of the lens or of two cameras is not part of the program.
            </Text>
          </View>
        )}
      </ScrollView>
    </FullScreen>
  );
};

const styles = StyleSheet.create({
  content: {
    padding: space.l,
    gap: space.l,
    width: '100%',
    maxWidth: 640,
    alignSelf: 'center',
  },
  contentWide: {
    maxWidth: 1000,
  },
  placing: {
    gap: space.l,
  },
  placingWide: {
    flexDirection: 'row',
    alignItems: 'flex-start',
  },
  half: {
    flex: 1,
  },
  drawing: {
    borderRadius: radius.panel,
    borderWidth: 1,
    borderColor: palette.line,
    backgroundColor: palette.surface,
    overflow: 'hidden',
  },
  steps: {
    gap: space.m,
  },
  step: {
    flexDirection: 'row',
    gap: space.s,
  },
  number: {
    ...type.body,
    width: 20,
    color: palette.accent,
    fontWeight: 'bold',
  },
  next: {
    marginTop: space.m,
  },
  stepText: {
    flex: 1,
  },
});
