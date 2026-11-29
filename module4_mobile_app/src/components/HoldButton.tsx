/**
 * @file HoldButton.tsx
 * @brief Button that fires only after being pressed and held.
 *
 * Used for actions that are costly to trigger by accident (e.g. the Zero
 * command). A fill bar grows across the button while it is held; releasing
 * early cancels the action. Screen-reader users can trigger it through the
 * "longpress" accessibility action.
 */

import React, {
  useCallback,
  useEffect,
  useMemo,
  useRef,
  useState,
} from 'react';
import {
  AccessibilityActionEvent,
  Animated,
  Easing,
  Pressable,
  StyleProp,
  StyleSheet,
  ViewStyle,
} from 'react-native';

export interface HoldButtonProps {
  /** Called once the button has been held for `holdMs`. */
  onHoldComplete: () => void;
  /** Required hold duration (ms). */
  holdMs: number;
  disabled?: boolean;
  style?: StyleProp<ViewStyle>;
  accessibilityLabel?: string;
  children: React.ReactNode;
}

export const HoldButton: React.FC<HoldButtonProps> = ({
  onHoldComplete,
  holdMs,
  disabled = false,
  style,
  accessibilityLabel,
  children,
}) => {
  // A stable Animated.Value; useState (not a ref) so it may be read during render.
  const [progress] = useState(() => new Animated.Value(0));
  const width = useMemo(
    () => progress.interpolate({ inputRange: [0, 1], outputRange: ['0%', '100%'] }),
    [progress],
  );
  const timer = useRef<ReturnType<typeof setTimeout> | null>(null);

  const cancel = useCallback(() => {
    if (timer.current !== null) {
      clearTimeout(timer.current);
      timer.current = null;
    }
    progress.stopAnimation();
    progress.setValue(0);
  }, [progress]);

  // Never fire after the button has been unmounted.
  useEffect(() => cancel, [cancel]);

  const start = () => {
    if (disabled) {
      return;
    }
    cancel();
    Animated.timing(progress, {
      toValue: 1,
      duration: holdMs,
      easing: Easing.linear,
      useNativeDriver: false,
    }).start();
    timer.current = setTimeout(() => {
      timer.current = null;
      progress.setValue(0);
      onHoldComplete();
    }, holdMs);
  };

  const onAccessibilityAction = (event: AccessibilityActionEvent) => {
    if (event.nativeEvent.actionName === 'longpress' && !disabled) {
      onHoldComplete();
    }
  };

  const seconds = holdMs / 1000;

  return (
    <Pressable
      onPressIn={start}
      onPressOut={cancel}
      disabled={disabled}
      style={[styles.base, style]}
      accessibilityRole="button"
      accessibilityLabel={accessibilityLabel}
      accessibilityHint={`Press and hold for ${seconds} second${seconds === 1 ? '' : 's'}`}
      accessibilityState={{ disabled }}
      accessibilityActions={[{ name: 'longpress', label: 'Activate' }]}
      onAccessibilityAction={onAccessibilityAction}
    >
      <Animated.View
        testID="hold-progress"
        pointerEvents="none"
        style={[styles.fill, { width }]}
      />
      {children}
    </Pressable>
  );
};

const styles = StyleSheet.create({
  base: {
    overflow: 'hidden',
  },
  fill: {
    position: 'absolute',
    left: 0,
    top: 0,
    bottom: 0,
    backgroundColor: 'rgba(255, 255, 255, 0.25)',
  },
});
