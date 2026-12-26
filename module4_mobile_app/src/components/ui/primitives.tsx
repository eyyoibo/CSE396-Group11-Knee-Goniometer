/**
 * @file primitives.tsx
 * @brief Small building blocks shared by the screens.
 *
 * The look of the team's first mobile app: #1E1E1E cards with a 1 px
 * border, blue segmented controls, cyan outlined buttons, solid colour
 * banners. Controls keep 44 px touch targets; labels are sentence case.
 */

import React, { useState } from 'react';
import {
  ActivityIndicator,
  Platform,
  Pressable,
  StyleProp,
  StyleSheet,
  Switch,
  TextInput,
  TextInputProps,
  View,
  ViewStyle,
} from 'react-native';

import { Text } from './Text';
import { font, palette, radius, space, TOUCH, type } from '../../theme';

/** A titled section of a screen. `aside` sits on the right of the title. */
export const Panel: React.FC<{
  title?: string;
  aside?: React.ReactNode;
  children: React.ReactNode;
  style?: StyleProp<ViewStyle>;
  flush?: boolean;
}> = ({ title, aside, children, style, flush = false }) => (
  <View style={[styles.panel, flush && styles.panelFlush, style]}>
    {(title !== undefined || aside !== undefined) && (
      <View style={[styles.panelHead, flush && styles.panelHeadFlush]}>
        {title !== undefined && <Text style={type.heading} accessibilityRole="header">{title}</Text>}
        {aside}
      </View>
    )}
    {children}
  </View>
);

/** Label on the left, value on the right. */
export const Row: React.FC<{ label: string; value: React.ReactNode; color?: string; testID?: string }> = ({
  label, value, color, testID,
}) => (
  <View style={styles.row} testID={testID}>
    <Text style={type.label}>{label}</Text>
    {typeof value === 'string' || typeof value === 'number'
      ? <Text style={[type.value, color !== undefined && { color }]}>{value}</Text>
      : value}
  </View>
);

/** Compact stacked metric: small label above a value. */
export const Stat: React.FC<{ label: string; value: string; color?: string; testID?: string }> = ({
  label, value, color, testID,
}) => (
  <View style={styles.stat} testID={testID}>
    <Text style={type.small}>{label}</Text>
    <Text style={[type.value, color !== undefined && { color }]}>{value}</Text>
  </View>
);

export interface SegmentOption<T extends string> {
  value: T;
  label: string;
  disabled?: boolean;
}

export function Segmented<T extends string>({
  options, value, onChange, testID, disabled = false, columns,
}: {
  options: SegmentOption<T>[];
  value: T;
  onChange: (value: T) => void;
  testID?: string;
  disabled?: boolean;
  /** More options than fit in one row: so many in each row. */
  columns?: number;
}) {
  return (
    <View style={[styles.segment, columns !== undefined && styles.segmentRows]} accessibilityRole="tablist" testID={testID}>
      {options.map((o) => {
        const active = o.value === value;
        const off = disabled || o.disabled === true;
        return (
          <Pressable
            key={o.value}
            onPress={() => !active && onChange(o.value)}
            disabled={off}
            style={[
              styles.segmentItem, columns !== undefined && { flexBasis: `${100 / columns}%`, flexGrow: 0 },
              active && styles.segmentActive, off && styles.disabled,
            ]}
            accessibilityRole="tab"
            accessibilityState={{ selected: active, disabled: off }}
            accessibilityLabel={o.label}
          >
            <Text style={[styles.segmentText, active && styles.segmentTextActive]} numberOfLines={1}>{o.label}</Text>
          </Pressable>
        );
      })}
    </View>
  );
}

export type ButtonKind = 'primary' | 'secondary' | 'danger' | 'quiet';

export const Button: React.FC<{
  label: string;
  onPress: () => void;
  kind?: ButtonKind;
  disabled?: boolean;
  busy?: boolean;
  style?: StyleProp<ViewStyle>;
  accessibilityLabel?: string;
  accessibilityHint?: string;
  testID?: string;
}> = ({ label, onPress, kind = 'secondary', disabled = false, busy = false, style, accessibilityLabel, accessibilityHint, testID }) => {
  const color = kind === 'primary' ? palette.onAction : kind === 'danger' ? palette.bad : palette.accent;
  return (
    <Pressable
      onPress={onPress}
      disabled={disabled || busy}
      testID={testID}
      accessibilityRole="button"
      accessibilityLabel={accessibilityLabel ?? label}
      accessibilityHint={accessibilityHint}
      accessibilityState={{ disabled: disabled || busy, busy }}
      style={({ pressed }) => [
        styles.button,
        kind === 'primary' && styles.buttonPrimary,
        kind === 'danger' && styles.buttonDanger,
        kind === 'quiet' && styles.buttonQuiet,
        pressed && styles.pressed,
        (disabled || busy) && styles.disabled,
        style,
      ]}
    >
      {busy && <ActivityIndicator size="small" color={color} />}
      <Text style={[styles.buttonText, { color }]} numberOfLines={1}>{label}</Text>
    </Pressable>
  );
};

export const ToggleRow: React.FC<{
  label: string;
  hint?: string;
  value: boolean;
  onChange: (value: boolean) => void;
  disabled?: boolean;
}> = ({ label, hint, value, onChange, disabled = false }) => (
  <View style={styles.toggleRow}>
    <View style={styles.toggleText}>
      <Text style={type.body}>{label}</Text>
      {hint !== undefined && <Text style={type.small}>{hint}</Text>}
    </View>
    <Switch
      value={value}
      onValueChange={onChange}
      disabled={disabled}
      accessibilityLabel={label}
      trackColor={{ false: '#424242', true: palette.action }}
      thumbColor={value ? palette.accent : '#BDBDBD'}
    />
  </View>
);

export const Field: React.FC<TextInputProps & { label: string; unit?: string; invalid?: boolean }> = ({
  label, unit, invalid = false, style, onFocus, onBlur, ...input
}) => {
  const [focused, setFocused] = useState(false);
  return (
    <View style={styles.field}>
      <Text style={type.label}>{label}</Text>
      <View style={[styles.fieldBox, focused && styles.fieldFocused, invalid && styles.fieldInvalid]}>
        <TextInput
          placeholderTextColor={palette.faint}
          style={[styles.fieldInput, style]}
          accessibilityLabel={label}
          onFocus={(e) => {
            setFocused(true);
            onFocus?.(e);
          }}
          onBlur={(e) => {
            setFocused(false);
            onBlur?.(e);
          }}
          {...input}
        />
        {unit !== undefined && <Text style={type.small}>{unit}</Text>}
      </View>
    </View>
  );
};

export type Tone = 'ok' | 'warn' | 'bad' | 'info';

/** Banner colours: solid for states, dark brown with amber text for warnings (as on the old Connect screen). */
const TONE: Record<Tone, { bg: string; fg: string }> = {
  ok: { bg: palette.bannerOk, fg: '#FFFFFF' },
  bad: { bg: palette.bannerBad, fg: '#FFFFFF' },
  warn: { bg: '#3E2723', fg: '#FFCC80' },
  info: { bg: palette.surface, fg: palette.muted },
};

/** A one-line state banner; `action` adds a button on the right. */
export const Notice: React.FC<{ tone: Tone; text: string; action?: { label: string; onPress: () => void }; testID?: string }> = ({
  tone, text, action, testID,
}) => (
  <View style={[styles.notice, { backgroundColor: TONE[tone].bg }, tone === 'info' && styles.noticeInfo]}
    accessibilityRole="alert" testID={testID}>
    <Text style={[styles.noticeText, { color: TONE[tone].fg }]}>{text}</Text>
    {action !== undefined && (
      <Pressable onPress={action.onPress} style={[styles.noticeAction, { borderColor: TONE[tone].fg }]}
        accessibilityRole="button" accessibilityLabel={action.label}>
        <Text style={[styles.noticeActionText, { color: TONE[tone].fg }]}>{action.label}</Text>
      </Pressable>
    )}
  </View>
);

/** Coloured dot used for live state. */
export const Dot: React.FC<{ color: string; size?: number }> = ({ color, size = 8 }) => (
  <View style={{ width: size, height: size, borderRadius: size / 2, backgroundColor: color }} />
);

const styles = StyleSheet.create({
  panel: {
    backgroundColor: palette.surface,
    borderRadius: radius.panel,
    borderWidth: 1,
    borderColor: palette.line,
    padding: space.l,
    marginBottom: space.l,
  },
  panelFlush: {
    padding: 0,
    overflow: 'hidden',
  },
  panelHead: {
    flexDirection: 'row',
    alignItems: 'center',
    justifyContent: 'space-between',
    marginBottom: space.m,
    gap: space.s,
  },
  panelHeadFlush: {
    paddingHorizontal: space.l,
    paddingTop: space.m,
    marginBottom: space.s,
  },
  row: {
    flexDirection: 'row',
    justifyContent: 'space-between',
    alignItems: 'center',
    minHeight: 32,
    gap: space.m,
    borderBottomWidth: StyleSheet.hairlineWidth,
    borderBottomColor: palette.line,
  },
  stat: {
    minWidth: 64,
    gap: 2,
  },
  segment: {
    flexDirection: 'row',
    borderRadius: radius.control,
    borderWidth: 1,
    borderColor: palette.line,
    overflow: 'hidden',
  },
  segmentRows: {
    flexWrap: 'wrap',
  },
  segmentItem: {
    flex: 1,
    minHeight: 40,
    alignItems: 'center',
    justifyContent: 'center',
    paddingHorizontal: 2,
    backgroundColor: palette.surface,
  },
  segmentActive: {
    backgroundColor: palette.action,
  },
  segmentText: {
    fontSize: 13,
    lineHeight: 18,
    fontWeight: '600',
    color: palette.muted,
  },
  segmentTextActive: {
    color: '#FFFFFF',
  },
  button: {
    minHeight: TOUCH,
    borderRadius: radius.control,
    paddingHorizontal: space.l,
    flexDirection: 'row',
    alignItems: 'center',
    justifyContent: 'center',
    gap: space.s,
    borderWidth: 1,
    borderColor: palette.accent,
  },
  buttonPrimary: {
    backgroundColor: palette.action,
    borderColor: palette.action,
  },
  buttonDanger: {
    borderColor: palette.bad,
  },
  buttonQuiet: {
    borderWidth: 0,
    minHeight: 36,
    paddingHorizontal: space.s,
  },
  buttonText: {
    fontSize: 15,
    fontWeight: 'bold',
  },
  pressed: {
    opacity: 0.75,
  },
  disabled: {
    opacity: 0.4,
  },
  toggleRow: {
    flexDirection: 'row',
    alignItems: 'center',
    justifyContent: 'space-between',
    minHeight: TOUCH,
    gap: space.m,
  },
  toggleText: {
    flex: 1,
  },
  field: {
    flex: 1,
    gap: 4,
  },
  fieldBox: {
    flexDirection: 'row',
    alignItems: 'center',
    backgroundColor: palette.base,
    borderRadius: radius.control,
    borderWidth: 1,
    borderColor: palette.line,
    paddingHorizontal: space.m,
    minHeight: TOUCH,
    gap: space.s,
  },
  fieldFocused: {
    borderColor: palette.accent,
  },
  fieldInvalid: {
    borderColor: palette.bad,
  },
  fieldInput: {
    ...type.value,
    fontFamily: font,
    flex: 1,
    minWidth: 0, // the unit keeps its place
    // The box shows the focus, not the browser.
    ...(Platform.OS === 'web' ? { outlineStyle: 'none' } as object : {}),
    paddingVertical: 8,
  },
  notice: {
    flexDirection: 'row',
    alignItems: 'center',
    borderRadius: radius.panel,
    paddingVertical: space.m,
    paddingHorizontal: space.m,
    marginBottom: space.l,
    gap: space.s,
  },
  noticeInfo: {
    borderWidth: 1,
    borderColor: palette.line,
  },
  noticeText: {
    flex: 1,
    fontSize: 15,
    fontWeight: 'bold',
  },
  noticeAction: {
    borderWidth: 1,
    borderRadius: 6,
    paddingHorizontal: space.m,
    minHeight: 34,
    justifyContent: 'center',
  },
  noticeActionText: {
    fontSize: 13,
    fontWeight: 'bold',
  },
});
