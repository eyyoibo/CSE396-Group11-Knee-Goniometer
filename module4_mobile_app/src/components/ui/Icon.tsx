/**
 * @file Icon.tsx
 * @brief Line icons drawn with react-native-svg (24 px grid, 1.8 px stroke).
 *
 * Drawn here rather than taken from an icon font so the set stays small and
 * matches the instrument style: protractor arcs, a knee, a chip.
 */

import React from 'react';
import Svg, { Circle, Line, Path, Polyline, Rect } from 'react-native-svg';

export type IconName =
  | 'live'
  | 'motion'
  | 'device'
  | 'history'
  | 'settings'
  | 'play'
  | 'pause'
  | 'zero'
  | 'save'
  | 'camera'
  | 'cube'
  | 'figure'
  | 'refresh'
  | 'chevron';

interface IconProps {
  name: IconName;
  size?: number;
  color: string;
  strokeWidth?: number;
}

export const Icon: React.FC<IconProps> = ({ name, size = 24, color, strokeWidth = 1.8 }) => {
  const s = { stroke: color, strokeWidth, fill: 'none', strokeLinecap: 'round' as const, strokeLinejoin: 'round' as const };
  let body: React.ReactNode;
  switch (name) {
    case 'live':
      // Protractor with a needle.
      body = (
        <>
          <Path d="M3 17a9 9 0 0 1 18 0" {...s} />
          <Line x1="3" y1="17" x2="21" y2="17" {...s} />
          <Line x1="12" y1="17" x2="16.5" y2="10" {...s} />
          <Line x1="6.6" y1="11.6" x2="7.6" y2="12.5" {...s} />
          <Line x1="12" y1="8" x2="12" y2="9.4" {...s} />
        </>
      );
      break;
    case 'motion':
      // Bent leg with a camera frame corner.
      body = (
        <>
          <Circle cx="9" cy="4.5" r="1.8" {...s} />
          <Polyline points="9,7 9,12.5 14,15.5 11.5,20.5" {...s} />
          <Polyline points="9,9 5.5,11.5" {...s} />
          <Polyline points="17,3 21,3 21,7" {...s} />
          <Polyline points="21,17 21,21 17,21" {...s} />
        </>
      );
      break;
    case 'device':
      body = (
        <>
          <Rect x="6" y="6" width="12" height="12" rx="1.5" {...s} />
          <Line x1="9" y1="2.5" x2="9" y2="6" {...s} />
          <Line x1="15" y1="2.5" x2="15" y2="6" {...s} />
          <Line x1="9" y1="18" x2="9" y2="21.5" {...s} />
          <Line x1="15" y1="18" x2="15" y2="21.5" {...s} />
          <Line x1="2.5" y1="12" x2="6" y2="12" {...s} />
          <Line x1="18" y1="12" x2="21.5" y2="12" {...s} />
          <Circle cx="12" cy="12" r="2.2" {...s} />
        </>
      );
      break;
    case 'history':
      body = (
        <>
          <Path d="M4 12a8 8 0 1 0 2.4-5.7" {...s} />
          <Polyline points="4,3.5 4,7.5 8,7.5" {...s} />
          <Polyline points="12,8 12,12 15,14" {...s} />
        </>
      );
      break;
    case 'settings':
      body = (
        <>
          <Line x1="4" y1="7" x2="20" y2="7" {...s} />
          <Line x1="4" y1="17" x2="20" y2="17" {...s} />
          <Circle cx="9" cy="7" r="2.2" {...s} fill={color} />
          <Circle cx="15" cy="17" r="2.2" {...s} fill={color} />
        </>
      );
      break;
    case 'play':
      body = <Path d="M8 5.5v13l10.5-6.5z" {...s} fill={color} />;
      break;
    case 'pause':
      body = (
        <>
          <Rect x="7" y="5.5" width="3.4" height="13" rx="0.8" {...s} fill={color} />
          <Rect x="13.6" y="5.5" width="3.4" height="13" rx="0.8" {...s} fill={color} />
        </>
      );
      break;
    case 'zero':
      body = (
        <>
          <Path d="M4 16a8 8 0 0 1 16 0" {...s} />
          <Line x1="12" y1="16" x2="12" y2="6.5" {...s} />
          <Line x1="4" y1="19.5" x2="20" y2="19.5" {...s} />
        </>
      );
      break;
    case 'save':
      body = (
        <>
          <Rect x="5" y="4" width="14" height="16" rx="1.5" {...s} />
          <Polyline points="9,4 9,9 15,9 15,4" {...s} />
          <Line x1="8.5" y1="14" x2="15.5" y2="14" {...s} />
        </>
      );
      break;
    case 'camera':
      body = (
        <>
          <Path d="M4 8h3l1.6-2.5h6.8L17 8h3v11H4z" {...s} />
          <Circle cx="12" cy="13" r="3.4" {...s} />
        </>
      );
      break;
    case 'cube':
      body = (
        <>
          <Path d="M12 3l8 4.5v9L12 21l-8-4.5v-9z" {...s} />
          <Polyline points="4,7.5 12,12 20,7.5" {...s} />
          <Line x1="12" y1="12" x2="12" y2="21" {...s} />
        </>
      );
      break;
    case 'figure':
      body = (
        <>
          <Circle cx="12" cy="4.5" r="1.8" {...s} />
          <Line x1="12" y1="7" x2="12" y2="13" {...s} />
          <Polyline points="7.5,10 12,8.5 16.5,10" {...s} />
          <Polyline points="12,13 9.5,17 10.5,21" {...s} />
          <Polyline points="12,13 14.5,17 13.5,21" {...s} />
        </>
      );
      break;
    case 'refresh':
      body = (
        <>
          <Path d="M19.5 12a7.5 7.5 0 1 1-2.2-5.3" {...s} />
          <Polyline points="20,3.5 20,7.5 16,7.5" {...s} />
        </>
      );
      break;
    case 'chevron':
      body = <Polyline points="9,5 16,12 9,19" {...s} />;
      break;
    default:
      body = null;
  }
  return (
    <Svg width={size} height={size} viewBox="0 0 24 24" accessibilityElementsHidden importantForAccessibility="no-hide-descendants">
      {body}
    </Svg>
  );
};
