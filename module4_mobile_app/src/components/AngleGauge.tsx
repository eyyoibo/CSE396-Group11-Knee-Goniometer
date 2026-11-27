/**
 * @file AngleGauge.tsx
 * @brief Yarim daire analog aci kadrani (react-native-svg).
 *
 * Renkli bolgeler, 10 derecelik cizgiler, 30 derecelik etiketler ve
 * aciyi gosteren bir ibre cizer. Aralik disindaki degerlerde ibre uca
 * dayanir, sayisal deger yine gercek degeri gosterir ve uyari rengi alir.
 * Aralik ve renk bolgeleri config/gauge.ts dosyasindan gelir.
 */

import React from 'react';
import { StyleSheet, Text, View } from 'react-native';
import Svg, { Circle, G, Line, Path, Text as SvgText } from 'react-native-svg';

import {
  GAUGE_MAJOR_TICK_DEG,
  GAUGE_MAX_DEG,
  GAUGE_MIN_DEG,
  GAUGE_MINOR_TICK_DEG,
  GAUGE_ZONES,
  GaugeZone,
} from '../config/gauge';
import { arcPath, pointOnArc, tickValues, valueToSweep } from './gaugeGeometry';

export interface AngleGaugeProps {
  /** Gosterilecek aci (derece). */
  angle: number;
  minAngle?: number;
  maxAngle?: number;
  /** Kadran genisligi (piksel). */
  size?: number;
  /** Kadranin ustundeki baslik, ornegin "Sol Diz". */
  label?: string;
  zones?: readonly GaugeZone[];
}

const ARC_WIDTH = 14;
const PADDING = 6;

export const AngleGauge: React.FC<AngleGaugeProps> = ({
  angle,
  minAngle = GAUGE_MIN_DEG,
  maxAngle = GAUGE_MAX_DEG,
  size = 240,
  label = 'Diz Fleksiyon Acisi',
  zones = GAUGE_ZONES,
}) => {
  const cx = size / 2;
  const radius = size / 2 - ARC_WIDTH / 2 - PADDING;
  const cy = radius + ARC_WIDTH / 2 + PADDING;
  const svgHeight = cy + PADDING + 8;

  const isValid = Number.isFinite(angle);
  const outOfRange = isValid && (angle < minAngle || angle > maxAngle);
  const needleSweep = valueToSweep(angle, minAngle, maxAngle);
  const needleTip = pointOnArc(cx, cy, radius - ARC_WIDTH - 6, needleSweep);

  const tickInner = radius - ARC_WIDTH / 2 - 2;
  const labelRadius = radius - ARC_WIDTH / 2 - 22;

  return (
    <View
      style={[styles.container, { width: size }]}
      accessible
      accessibilityRole="image"
      accessibilityLabel={`${label}: ${isValid ? angle.toFixed(1) : 'veri yok'} derece`}
    >
      <Text style={styles.label}>{label}</Text>
      <Svg width={size} height={svgHeight} viewBox={`0 0 ${size} ${svgHeight}`}>
        {/* Renk bolgeleri */}
        {zones.map((zone) => (
          <Path
            key={`${zone.from}-${zone.to}`}
            d={arcPath(
              cx,
              cy,
              radius,
              valueToSweep(zone.from, minAngle, maxAngle),
              valueToSweep(zone.to, minAngle, maxAngle),
            )}
            stroke={zone.color}
            strokeWidth={ARC_WIDTH}
            fill="none"
          />
        ))}

        {/* Olcek cizgileri ve etiketler */}
        {tickValues(minAngle, maxAngle, GAUGE_MINOR_TICK_DEG).map((value) => {
          const sweep = valueToSweep(value, minAngle, maxAngle);
          const isMajor = (value - minAngle) % GAUGE_MAJOR_TICK_DEG === 0;
          const inner = pointOnArc(cx, cy, tickInner - (isMajor ? 10 : 5), sweep);
          const outer = pointOnArc(cx, cy, tickInner, sweep);
          const textPos = pointOnArc(cx, cy, labelRadius, sweep);
          return (
            <G key={value}>
              <Line
                x1={inner.x}
                y1={inner.y}
                x2={outer.x}
                y2={outer.y}
                stroke="#9E9E9E"
                strokeWidth={isMajor ? 2 : 1}
              />
              {isMajor && (
                <SvgText
                  x={textPos.x}
                  y={textPos.y + 4}
                  fill="#9E9E9E"
                  fontSize={11}
                  textAnchor="middle"
                >
                  {value}
                </SvgText>
              )}
            </G>
          );
        })}

        {/* Ibre */}
        {isValid && (
          <Line
            testID="gauge-needle"
            x1={cx}
            y1={cy}
            x2={needleTip.x}
            y2={needleTip.y}
            stroke="#FFFFFF"
            strokeWidth={3}
            strokeLinecap="round"
          />
        )}
        <Circle cx={cx} cy={cy} r={7} fill="#FFFFFF" />
        <Circle cx={cx} cy={cy} r={3} fill="#121212" />
      </Svg>

      <Text
        style={[
          styles.value,
          { fontSize: Math.max(20, Math.round(size * 0.13)) },
          outOfRange && styles.valueOutOfRange,
        ]}
      >
        {isValid ? `${angle.toFixed(1)}°` : '--.-°'}
      </Text>
      <Text style={styles.rangeText}>
        {outOfRange ? 'Aralik disi' : `${minAngle}° - ${maxAngle}°`}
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
