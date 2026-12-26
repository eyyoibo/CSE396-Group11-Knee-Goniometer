/**
 * @file confirm.ts
 * @brief Asks before something is deleted, and tells that something is done.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { Alert } from 'react-native';

/** Runs `onConfirm` if the user presses the button `action`. */
export function confirmDanger(title: string, message: string, action: string, onConfirm: () => void | Promise<void>): void {
  Alert.alert(title, message, [
    { text: 'Cancel', style: 'cancel' },
    { text: action, style: 'destructive', onPress: onConfirm },
  ]);
}

export const inform = (title: string, message: string): void => Alert.alert(title, message);
