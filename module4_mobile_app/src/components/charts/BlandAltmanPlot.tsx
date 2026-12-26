/**
 * @file BlandAltmanPlot.tsx
 * @brief Bland-Altman scatter: mean of the two methods on x, camera - encoder
 *        on y, with the bias and the 95 % limits of agreement (Module 2's tab).
 */

import React, { useMemo, useState } from 'react';
import { LayoutChangeEvent, View } from 'react-native';
import Svg, { Circle, Line, Text as SvgText } from 'react-native-svg';

import { agreement } from '../../comparison/agreement';
import { Text } from '../ui/Text';
import { palette, type, svgFont } from '../../theme';
import { niceStep } from './TraceChart';

const PAD = { left: 38, right: 54, top: 10, bottom: 36 };
const MAX_POINTS = 600;

export const BlandAltmanPlot: React.FC<{
  encoder: readonly number[] | Float64Array;
  camera: readonly number[] | Float64Array;
  height?: number;
  testID?: string;
}> = ({ encoder, camera, height = 220, testID }) => {
  const [width, setWidth] = useState(0);
  const data = useMemo(() => {
    const n = Math.min(encoder.length, camera.length);
    const stride = Math.max(1, Math.ceil(n / MAX_POINTS));
    const pts: { m: number; d: number }[] = [];
    for (let i = 0; i < n; i += stride) {
      if (Number.isFinite(encoder[i]) && Number.isFinite(camera[i])) {
        pts.push({ m: (encoder[i] + camera[i]) / 2, d: camera[i] - encoder[i] });
      }
    }
    return { pts, stats: agreement(encoder, camera) };
  }, [encoder, camera]);

  if (data.pts.length === 0) {
    return (
      <View style={{ height: 80, justifyContent: 'center' }} testID={testID}>
        <Text style={type.small}>No paired samples yet. Run the camera while the encoder streams.</Text>
      </View>
    );
  }

  const { stats } = data;
  const ms = data.pts.map((p) => p.m);
  const ds = data.pts.map((p) => p.d).concat([stats.upperLoa, stats.lowerLoa, 0]);
  const mLo = Math.min(...ms);
  const mHi = Math.max(...ms, mLo + 10);
  const dSpan = Math.max(4, Math.max(...ds) - Math.min(...ds));
  const dMid = (Math.max(...ds) + Math.min(...ds)) / 2;
  const dLo = dMid - dSpan * 0.6;
  const dHi = dMid + dSpan * 0.6;
  const plotW = Math.max(1, width - PAD.left - PAD.right);
  const plotH = height - PAD.top - PAD.bottom;
  const x = (m: number) => PAD.left + ((m - mLo) / (mHi - mLo)) * plotW;
  const y = (d: number) => PAD.top + (1 - (d - dLo) / (dHi - dLo)) * plotH;
  const step = niceStep(dHi - dLo);
  const ticks: number[] = [];
  for (let v = Math.ceil(dLo / step) * step; v <= dHi; v += step) {
    ticks.push(Math.round(v * 100) / 100);
  }
  const signed = (v: number) => `${v < 0 ? '−' : '+'}${Math.abs(v).toFixed(2)}°`;
  const lines = [
    { v: stats.bias, name: 'bias', dash: undefined },
    { v: stats.upperLoa, name: 'upper', dash: '5,4' },
    { v: stats.lowerLoa, name: 'lower', dash: '5,4' },
  ];
  const mStep = niceStep(mHi - mLo);
  const mTicks: number[] = [];
  for (let v = Math.ceil(mLo / mStep) * mStep; v <= mHi; v += mStep) {
    mTicks.push(Math.round(v * 100) / 100);
  }

  return (
    <View testID={testID} onLayout={(e: LayoutChangeEvent) => setWidth(e.nativeEvent.layout.width)}
      accessibilityLabel={`Bland-Altman plot, ${stats.n} pairs, bias ${stats.bias.toFixed(2)} degrees`}>
      <Text style={type.small}>Camera minus encoder (degrees)</Text>
      {width > 0 && (
        <Svg width={width} height={height}>
          {ticks.map((v) => (
            <React.Fragment key={v}>
              <Line x1={PAD.left} x2={PAD.left + plotW} y1={y(v)} y2={y(v)} stroke={palette.line} strokeWidth={v === 0 ? 1 : 0.5} />
              <SvgText fontFamily={svgFont} x={PAD.left - 6} y={y(v) + 4} fill={palette.faint} fontSize={10} textAnchor="end">{`${v}`}</SvgText>
            </React.Fragment>
          ))}
          {data.pts.map((p, i) => (
            <Circle key={i} cx={x(p.m)} cy={y(p.d)} r={2} fill={palette.camera} fillOpacity={0.45} />
          ))}
          {lines.map((l) => (
            <React.Fragment key={l.name}>
              <Line x1={PAD.left} x2={PAD.left + plotW} y1={y(l.v)} y2={y(l.v)} stroke={palette.text} strokeWidth={1.2}
                strokeDasharray={l.dash} />
              <SvgText fontFamily={svgFont} x={PAD.left + plotW + 4} y={y(l.v) + 4} fill={palette.muted} fontSize={9}>{signed(l.v)}</SvgText>
            </React.Fragment>
          ))}
          {mTicks.map((v) => (
            <SvgText key={`m${v}`} fontFamily={svgFont} x={x(v)} y={PAD.top + plotH + 13} fill={palette.faint} fontSize={10}
              textAnchor="middle">{`${v}`}</SvgText>
          ))}
          <SvgText fontFamily={svgFont} x={PAD.left + plotW / 2} y={height - 4} fill={palette.faint} fontSize={10} textAnchor="middle">
            Mean of camera and encoder (degrees)
          </SvgText>
        </Svg>
      )}
      <Text style={type.small}>{`${stats.n} pairs. Lines: bias, and the limits between which 95 % of the differences lie.`}</Text>
    </View>
  );
};
