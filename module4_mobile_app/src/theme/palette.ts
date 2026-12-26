/**
 * @file palette.ts
 * @brief Colour tokens shared by the app and its embedded web views.
 *
 * The team's original Module 4 design (dark Material surfaces, a cyan
 * accent, solid status colours). Left knee cyan and right knee orange as in
 * the first mobile app; the camera is lilac.
 */

/** Font of the web build and of the embedded pages. Arial is not on every computer: Liberation Sans has the same widths. */
export const WEB_FONT = 'Arial, "Liberation Sans", Helvetica, sans-serif';

export const palette = {
  /** Screen background. */
  base: '#121212',
  /** Cards and the tab bar. */
  surface: '#1E1E1E',
  /** Header rule, pressed rows. */
  surfaceHigh: '#262626',
  /** Card borders and grid lines. */
  line: '#2D2D2D',
  /** Primary text. */
  text: '#FFFFFF',
  /** Secondary text and section titles. */
  muted: '#B0BEC5',
  /** Notes and axis labels. */
  faint: '#888888',

  /** The colours of the curves are those of the desktop program (plot/chart_painter.hpp). */
  left: '#1AA3D9',
  right: '#D9822B',
  camera: '#E0508C',

  ok: '#4CAF50',
  warn: '#FFB74D',
  bad: '#EF5350',

  /** Accent: active tab, outlined buttons, links. */
  accent: '#00B4D8',
  /** Filled primary buttons and the selected segment. */
  action: '#0077B6',
  onAction: '#FFFFFF',

  /** Command buttons, as on the original Control screen. */
  zero: '#E65100',
  start: '#2E7D32',
  pause: '#C62828',
  neutral: '#455A64',

  /** Solid status banners and the connection badge. */
  bannerOk: '#2E7D32',
  bannerWait: '#F57C00',
  bannerBad: '#C62828',
} as const;
