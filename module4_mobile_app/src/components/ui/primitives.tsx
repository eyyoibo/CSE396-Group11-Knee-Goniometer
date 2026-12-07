/**
 * @file primitives.tsx
 * @brief Small building blocks shared by the screens.
 *
 * Panels are structural (square-ish corners, a hairline), controls are
 * softer and taller (44 px touch targets). Labels are sentence case.
 */

import React from 'react';
import {
  ActivityIndicator,
  Pressable,
  StyleProp,
  StyleSheet,
  Switch,
  Text,
  TextInput,
  TextInputProps,
  View,
  ViewStyle,
} from 'react-native';

import { palette, radius, space, TOUCH, type } from '../../theme';
import { Icon, IconName } from './Icon';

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
  icon?: IconName;
  disabled?: boolean;
}

export function Segmented<T extends string>({
  options, value, onChange, testID, disabled = false,
}: {
  options: SegmentOption<T>[];
  value: T;
  onChange: (value: T) => void;
  testID?: string;
  disabled?: boolean;
}) {
  return (
    <View style={styles.segment} accessibilityRole="tablist" testID={testID}>
      {options.map((o) => {
        const active = o.value === value;
        const off = disabled || o.disabled === true;
        return (
          <Pressable
            key={o.value}
            onPress={() => !active && onChange(o.value)}
            disabled={off}
            style={[styles.segmentItem, active && styles.segmentActive, off && styles.disabled]}
            accessibilityRole="tab"
            accessibilityState={{ selected: active, disabled: off }}
            accessibilityLabel={o.label}
          >
            {o.icon !== undefined && <Icon name={o.icon} size={16} color={active ? palette.text : palette.muted} />}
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
  icon?: IconName;
  disabled?: boolean;
  busy?: boolean;
  style?: StyleProp<ViewStyle>;
  accessibilityLabel?: string;
  accessibilityHint?: string;
  testID?: string;
}> = ({ label, onPress, kind = 'secondary', icon, disabled = false, busy = false, style, accessibilityLabel, accessibilityHint, testID }) => {
  const color = kind === 'primary' ? palette.onAction : kind === 'danger' ? palette.bad : palette.text;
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
      {busy ? <ActivityIndicator size="small" color={color} /> : icon !== undefined && <Icon name={icon} size={18} color={color} />}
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
      trackColor={{ false: palette.line, true: palette.action }}
      thumbColor={palette.text}
    />
  </View>
);

export const Field: React.FC<TextInputProps & { label: string; unit?: string; invalid?: boolean }> = ({
  label, unit, invalid = false, style, ...input
}) => (
  <View style={styles.field}>
    <Text style={type.label}>{label}</Text>
    <View style={[styles.fieldBox, invalid && styles.fieldInvalid]}>
      <TextInput
        placeholderTextColor={palette.faint}
        style={[styles.fieldInput, style]}
        accessibilityLabel={label}
        {...input}
      />
      {unit !== undefined && <Text style={type.small}>{unit}</Text>}
    </View>
  </View>
);

export type Tone = 'ok' | 'warn' | 'bad' | 'info';

const TONE: Record<Tone, string> = { ok: palette.ok, warn: palette.warn, bad: palette.bad, info: palette.action };

/** A one-line state message with a coloured edge; `action` adds a button. */
export const Notice: React.FC<{ tone: Tone; text: string; action?: { label: string; onPress: () => void }; testID?: string }> = ({
  tone, text, action, testID,
}) => (
  <View style={[styles.notice, { borderLeftColor: TONE[tone] }]} accessibilityRole="alert" testID={testID}>
    <Text style={[type.body, styles.noticeText]}>{text}</Text>
    {action !== undefined && <Button label={action.label} onPress={action.onPress} kind="quiet" />}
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
    borderWidth: StyleSheet.hairlineWidth,
    borderColor: palette.line,
    padding: space.l,
    marginBottom: space.m,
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
    minHeight: 30,
    gap: space.m,
  },
  stat: {
    minWidth: 64,
    gap: 2,
  },
  segment: {
    flexDirection: 'row',
    backgroundColor: palette.base,
    borderRadius: radius.control,
    padding: 3,
    gap: 3,
  },
  segmentItem: {
    flex: 1,
    minHeight: 38,
    borderRadius: radius.control - 3,
    alignItems: 'center',
    justifyContent: 'center',
    flexDirection: 'row',
    gap: 6,
    paddingHorizontal: 6,
  },
  segmentActive: {
    backgroundColor: palette.surfaceHigh,
  },
  segmentText: {
    ...type.label,
    color: palette.muted,
  },
  segmentTextActive: {
    color: palette.text,
  },
  button: {
    minHeight: TOUCH,
    borderRadius: radius.control,
    paddingHorizontal: space.l,
    flexDirection: 'row',
    alignItems: 'center',
    justifyContent: 'center',
    gap: space.s,
    backgroundColor: palette.surfaceHigh,
  },
  buttonPrimary: {
    backgroundColor: palette.action,
  },
  buttonDanger: {
    backgroundColor: 'transparent',
    borderWidth: 1,
    borderColor: palette.bad,
  },
  buttonQuiet: {
    backgroundColor: 'transparent',
    minHeight: 36,
    paddingHorizontal: space.s,
  },
  buttonText: {
    ...type.heading,
    fontSize: 15,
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
  fieldInvalid: {
    borderColor: palette.bad,
  },
  fieldInput: {
    ...type.value,
    flex: 1,
    paddingVertical: 8,
  },
  notice: {
    flexDirection: 'row',
    alignItems: 'center',
    backgroundColor: palette.surface,
    borderLeftWidth: 3,
    borderRadius: radius.panel,
    paddingVertical: space.s,
    paddingLeft: space.m,
    paddingRight: space.s,
    marginBottom: space.m,
    gap: space.s,
  },
  noticeText: {
    flex: 1,
  },
});
