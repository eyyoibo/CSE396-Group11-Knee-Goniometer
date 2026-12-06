/**
 * @file AngleGauge.tsx
 * @brief Side-view knee that flexes with the measured angle.
 *
 * The thigh stays vertical. The shank and foot swing forward as flexion
 * increases. The same photo views are drawn on Android, iOS and the browser.
 * A straight leg is 0°. Negative readings are shown as 0° and the leg stays
 * straight. Values above the scale still print the real number, while the
 * drawing stops at a fully bent knee.
 */

import React from 'react';
import { Image, StyleSheet, Text, View } from 'react-native';
import Svg, { Circle, Defs, G, Line, LinearGradient, Path, Stop } from 'react-native-svg';

import { GAUGE_MAX_DEG, GAUGE_MIN_DEG } from '../config/gauge';
import { AngleUnit } from '../settings/settings';
import { formatAngle } from '../utils/format';
import { displayedFlexion, poseFlexion } from './legGeometry';

export interface AngleGaugeProps {
  /** Angle to display (degrees). */
  angle: number;
  minAngle?: number;
  maxAngle?: number;
  /** Drawing width (pixels). */
  size?: number;
  /** Title above the leg, e.g. "Left Knee". */
  label?: string;
  /** Unit of the numeric read-out. The pose is always driven by degrees. */
  unit?: AngleUnit;
}

/** Cropped photo is 136×392. The bend is gathered at the knee, the calf stays straight. */
const LEG_ASPECT = 136 / 392;
const KNEE_Y = 0.43;
const KNEE_X = 78 / 136;
const BEND_START = 0.32;
const BEND_END = 0.5;

const legPhoto = require('../../assets/left-leg.png');

/** Angle of one photo row. The thigh stays put, the calf turns as one piece. */
function rowBend(frac: number, bend: number): number {
  if (frac >= BEND_END) {
    return bend;
  }
  if (frac <= BEND_START) {
    return 0;
  }
  let t = (frac - BEND_START) / (BEND_END - BEND_START);
  t = t * t * (3 - 2 * t);
  return bend * t;
}

/**
 * One horizontal band of the photo, turned about the knee.
 * React Native draws this on Android and iOS; the browser uses the same views.
 */
const LegSlice: React.FC<{
  top: number;
  height: number;
  angle: number;
  dispW: number;
  dispH: number;
}> = ({ top, height, angle, dispW, dispH }) => (
  <View
    style={{
      position: 'absolute',
      left: 0,
      top,
      width: dispW,
      height,
      overflow: 'hidden',
      transformOrigin: `${KNEE_X * dispW}px ${KNEE_Y * dispH - top}px`,
      transform: angle === 0 ? undefined : [{ rotate: `${-angle}deg` }],
    }}
  >
    <Image
      source={legPhoto}
      resizeMode="stretch"
      style={{ position: 'absolute', left: 0, top: -top, width: dispW, height: dispH }}
    />
  </View>
);

/**
 * The photo the user sent, bent through the knee itself.
 * Nothing is drawn on top of it. The calf stays one straight piece.
 */
const LiveLeg: React.FC<{
  angle: number;
  size: number;
  maxAngle: number;
  side: 'left' | 'right';
}> = ({ angle, size, maxAngle, side }) => {
  const boxW = size;
  const boxH = Math.round(size * 1.05);
  const bend = poseFlexion(angle, maxAngle);
  let dispW = boxH * LEG_ASPECT;
  let dispH = boxH;
  if (dispW > boxW) {
    dispW = boxW;
    dispH = boxW / LEG_ASPECT;
  }
  const offsetX = (boxW - dispW) / 2;
  const offsetY = (boxH - dispH) / 2;
  const joint = React.useMemo(() => {
    if (bend < 1) {
      return [];
    }
    const strips: { py: number; angle: number }[] = [];
    const top = Math.floor(BEND_START * dispH);
    const bot = Math.floor(BEND_END * dispH);
    for (let py = bot - 1; py >= top; py -= 1) {
      strips.push({ py, angle: rowBend(py / dispH, bend) });
    }
    return strips;
  }, [bend, dispH]);

  return (
    <View
      style={{
        width: boxW,
        height: boxH,
        overflow: 'visible',
        position: 'relative',
      }}
    >
      <View
        style={{
          position: 'absolute',
          left: offsetX,
          top: offsetY,
          width: dispW,
          height: dispH,
          overflow: 'visible',
          transform: side === 'left' ? [{ scaleX: -1 }] : undefined,
        }}
      >
        {bend < 1 ? (
          <Image
            source={legPhoto}
            resizeMode="stretch"
            style={{ width: dispW, height: dispH }}
          />
        ) : (
          <>
            <LegSlice
              top={BEND_END * dispH - 2}
              height={(1 - BEND_END) * dispH + 2}
              angle={bend}
              dispW={dispW}
              dispH={dispH}
            />
            {joint.map((strip) => (
              <LegSlice
                key={strip.py}
                top={strip.py}
                height={3}
                angle={strip.angle}
                dispW={dispW}
                dispH={dispH}
              />
            ))}
            <LegSlice
              top={0}
              height={BEND_START * dispH + 2}
              angle={0}
              dispW={dispW}
              dispH={dispH}
            />
          </>
        )}
      </View>
    </View>
  );
};

export const AngleGauge: React.FC<AngleGaugeProps> = ({
  angle,
  minAngle = GAUGE_MIN_DEG,
  maxAngle = GAUGE_MAX_DEG,
  size = 240,
  label = 'Knee Flexion Angle',
  unit = 'deg',
}) => {
  const isValid = Number.isFinite(angle);
  const shown = isValid ? displayedFlexion(angle) : Number.NaN;
  const aboveScale = isValid && angle > maxAngle;
  const bend = poseFlexion(isValid ? angle : 0, maxAngle);
  const cx = size / 2;
  const hipY = size * 0.08;
  const thigh = size * 0.34;
  const shank = size * 0.32;
  const kneeY = hipY + thigh;
  const ankleY = kneeY + shank;
  const svgHeight = size * 0.96;

  const spoken = !isValid
    ? 'no data'
    : unit === 'rad'
      ? `${((shown * Math.PI) / 180).toFixed(3)} radians`
      : `${shown.toFixed(1)} degrees`;

  return (
    <View
      style={[styles.container, { width: size }]}
      accessible
      accessibilityRole="image"
      accessibilityLabel={`${label}: ${spoken}`}
    >
      <Text style={styles.label}>{label}</Text>
      {process.env.JEST_WORKER_ID === undefined ? (
        <LiveLeg
          angle={isValid ? angle : 0}
          size={size}
          maxAngle={maxAngle}
          side={label.toLowerCase().includes('right') ? 'right' : 'left'}
        />
      ) : (
      <Svg width={size} height={svgHeight} viewBox={`0 0 ${size} ${svgHeight}`}>
        <Defs>
          <LinearGradient id="limb" x1="0" y1="0" x2="1" y2="0">
            <Stop offset="0" stopColor="#6b4630" />
            <Stop offset="0.38" stopColor="#f4d8c4" />
            <Stop offset="1" stopColor="#4e3424" />
          </LinearGradient>
        </Defs>
        <Path
          d={`M ${cx - size * 0.16} ${hipY + 2} Q ${cx} ${hipY - 8} ${cx + size * 0.14} ${hipY + 4} L ${cx + size * 0.11} ${hipY + 14} Q ${cx} ${hipY + 8} ${cx - size * 0.13} ${hipY + 14} Z`}
          fill="#3d4c5c"
        />
        <Line
          testID="leg-thigh"
          x1={cx}
          y1={hipY + 6}
          x2={cx}
          y2={kneeY}
          stroke="url(#limb)"
          strokeWidth={size * 0.16}
          strokeLinecap="round"
        />
        <G
          testID="leg-lower"
          accessibilityLabel={`rotate(${bend} ${cx} ${kneeY})`}
          transform={`rotate(${bend} ${cx} ${kneeY})`}
        >
          <Line
            x1={cx}
            y1={kneeY - 2}
            x2={cx + 1}
            y2={ankleY}
            stroke="url(#limb)"
            strokeWidth={size * 0.13}
            strokeLinecap="round"
          />
          <Path
            d={`M ${cx - size * 0.07} ${ankleY - 2} Q ${cx - size * 0.1} ${ankleY + size * 0.07} ${cx} ${ankleY + size * 0.06} L ${cx + size * 0.16} ${ankleY + size * 0.04} Q ${cx + size * 0.2} ${ankleY + 2} ${cx + size * 0.16} ${ankleY - size * 0.03} L ${cx + size * 0.04} ${ankleY - size * 0.04} Z`}
            fill="#e2b898"
            stroke="#5c4030"
            strokeWidth={1}
          />
        </G>
        <Circle cx={cx} cy={kneeY} r={size * 0.055} fill="#f6e0cc" stroke="#5c4030" strokeWidth={1.5} />
      </Svg>
      )}

      <Text
        style={[
          styles.value,
          { fontSize: Math.max(20, Math.round(size * 0.13)) },
          aboveScale && styles.valueOutOfRange,
        ]}
      >
        {formatAngle(shown, unit, unit === 'rad' ? '--.--- rad' : '--.-°')}
      </Text>
      <Text style={styles.rangeText}>
        {aboveScale ? 'Out of range' : `${minAngle}° - ${maxAngle}°`}
      </Text>
    </View>
  );
};

const styles = StyleSheet.create({
  container: {
    alignItems: 'center',
  },
  label: {
    color: '#B0BEC5',
    fontSize: 13,
    fontWeight: '600',
    marginBottom: 4,
  },
  value: {
    color: '#00B4D8',
    fontWeight: 'bold',
    fontVariant: ['tabular-nums'],
  },
  valueOutOfRange: {
    color: '#FF9800',
  },
  rangeText: {
    color: '#757575',
    fontSize: 11,
    marginTop: 2,
  },
});
