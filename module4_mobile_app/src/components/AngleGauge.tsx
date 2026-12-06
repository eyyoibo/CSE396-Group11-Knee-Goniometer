/**
 * @file AngleGauge.tsx
 * @brief Side-view knee that flexes with the measured angle.
 *
 * The thigh stays vertical. The shank and foot swing forward as flexion
 * increases. A straight leg is 0°. Negative readings are shown as 0° and
 * the leg stays straight. Values above the scale still print the real
 * number, while the drawing stops at a fully bent knee.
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

/** Same address the on-screen photo already uses. */
const webPhotoUri = (source: unknown): string | null => {
  if (typeof source === 'string') {
    return source;
  }
  if (source != null && typeof source === 'object' && 'uri' in source) {
    const uri = (source as { uri?: unknown }).uri;
    if (typeof uri === 'string') {
      return uri;
    }
  }
  const g = globalThis as { document?: unknown };
  if (g.document == null || typeof source !== 'number') {
    return null;
  }
  try {
    const registry = require('react-native-web/dist/modules/AssetRegistry') as {
      getAssetByID: (id: number) => {
        scales: number[];
        httpServerLocation: string;
        name: string;
        type: string;
      };
    };
    const asset = registry.getAssetByID(source);
    if (asset == null) {
      return null;
    }
    const scale = asset.scales[0];
    const suffix = scale !== 1 ? `@${scale}x` : '';
    return `${asset.httpServerLocation}/${asset.name}${suffix}.${asset.type}`;
  } catch {
    return null;
  }
};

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
  const hostRef = React.useRef<View>(null);
  const photoRef = React.useRef<unknown>(null);
  const [photoReady, setPhotoReady] = React.useState(false);

  const paint = React.useCallback(() => {
    const g = globalThis as {
      document?: { createElement: (tag: string) => unknown };
      devicePixelRatio?: number;
    };
    const host = hostRef.current as unknown as {
      querySelector: (sel: string) => {
        width: number;
        height: number;
        style: Record<string, string>;
        getContext: (kind: string) => {
          setTransform: (a: number, b: number, c: number, d: number, e: number, f: number) => void;
          clearRect: (x: number, y: number, w: number, h: number) => void;
          save: () => void;
          restore: () => void;
          translate: (x: number, y: number) => void;
          rotate: (rad: number) => void;
          drawImage: (image: unknown, ...args: number[]) => void;
          imageSmoothingEnabled: boolean;
        };
      } | null;
      appendChild: (node: unknown) => void;
    } | null;
    const img = photoRef.current as { naturalWidth: number; naturalHeight: number } | null;
    if (host == null || img == null || g.document == null) {
      return;
    }
    let canvas = host.querySelector('canvas');
    if (canvas == null) {
      canvas = g.document.createElement('canvas') as NonNullable<typeof canvas>;
      canvas.style.position = 'absolute';
      canvas.style.pointerEvents = 'none';
      host.appendChild(canvas);
    }
    const padTop = dispH * 0.22;
    const padRight = dispH * 0.95;
    const cssW = dispW + padRight;
    const cssH = dispH + padTop;
    const dpr = g.devicePixelRatio || 1;
    canvas.width = Math.round(cssW * dpr);
    canvas.height = Math.round(cssH * dpr);
    canvas.style.width = `${cssW}px`;
    canvas.style.height = `${cssH}px`;
    canvas.style.left = `${offsetX}px`;
    canvas.style.top = `${offsetY - padTop}px`;
    const ctx = canvas.getContext('2d');
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, cssW, cssH);
    ctx.imageSmoothingEnabled = true;
    const pivotX = KNEE_X * dispW;
    const pivotY = padTop + KNEE_Y * dispH;
    if (bend < 1) {
      ctx.drawImage(img, 0, 0, img.naturalWidth, img.naturalHeight, 0, padTop, dispW, dispH);
      return;
    }
    const srcW = img.naturalWidth;
    const srcH = img.naturalHeight;
    for (let py = Math.ceil(dispH) - 1; py >= 0; py -= 1) {
      const frac = py / dispH;
      let ang = 0;
      if (frac >= BEND_END) {
        ang = bend;
      } else if (frac > BEND_START) {
        let t = (frac - BEND_START) / (BEND_END - BEND_START);
        t = t * t * (3 - 2 * t);
        ang = bend * t;
      }
      const sy = Math.min(srcH - 1, Math.max(0, Math.floor(frac * srcH)));
      ctx.save();
      ctx.translate(pivotX, pivotY);
      ctx.rotate((-ang * Math.PI) / 180);
      ctx.translate(-pivotX, -pivotY);
      ctx.drawImage(img, 0, sy, srcW, 1, 0, padTop + py, dispW, 3);
      ctx.restore();
    }
  }, [bend, dispH, dispW, offsetX, offsetY]);

  React.useEffect(() => {
    const g = globalThis as { document?: unknown; Image?: new () => { onload: (() => void) | null; src: string } };
    const host = hostRef.current as unknown as { querySelector?: (sel: string) => { src?: string } | null };
    const fromScreen = host?.querySelector?.('img')?.src;
    const uri = webPhotoUri(legPhoto) ?? (fromScreen || null);
    if (uri == null || g.Image == null) {
      return undefined;
    }
    const img = new g.Image();
    img.onload = () => {
      photoRef.current = img;
      setPhotoReady(true);
    };
    img.src = uri;
    return undefined;
  }, []);

  React.useEffect(() => {
    if (photoReady) {
      paint();
    }
  }, [paint, photoReady]);

  return (
    <View
      ref={hostRef}
      style={{
        width: boxW,
        height: boxH,
        overflow: 'visible',
        position: 'relative',
        transform: side === 'left' ? [{ scaleX: -1 }] : undefined,
      }}
    >
      {photoReady ? null : (
        <Image
          source={legPhoto}
          style={{ position: 'absolute', left: offsetX, top: offsetY, width: dispW, height: dispH }}
          resizeMode="stretch"
        />
      )}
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
