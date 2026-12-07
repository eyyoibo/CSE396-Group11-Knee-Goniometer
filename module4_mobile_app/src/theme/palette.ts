/**
 * @file palette.ts
 * @brief Colour tokens shared by the app and its embedded web views.
 *
 * Dark petrol-graphite instrument panel. The three measurement colours keep
 * Module 2's meaning so both apps read the same: left knee blue, right knee
 * amber, camera orchid.
 */

export const palette = {
  /** Screen background. */
  base: '#0E1A1C',
  /** Raised surfaces (panels, tab bar). */
  surface: '#15262A',
  /** Pressed / selected surface. */
  surfaceHigh: '#1D3237',
  /** Hairlines and scale ticks. */
  line: '#27403F',
  /** Primary text. */
  text: '#E8EEEC',
  /** Secondary text. */
  muted: '#8FA6A4',
  /** Faint text, disabled controls. */
  faint: '#5C7472',

  left: '#5BC0EB',
  right: '#F2A541',
  camera: '#D67BF0',

  ok: '#5FD39A',
  warn: '#F2C14E',
  bad: '#F0605D',

  /** The single action colour (primary buttons, active tab). */
  action: '#7FE0D0',
  onAction: '#0E1A1C',
} as const;

export type PaletteKey = keyof typeof palette;

/** Colour of an encoder or camera trace by name. */
export const seriesColor = {
  left: palette.left,
  right: palette.right,
  camera: palette.camera,
} as const;
