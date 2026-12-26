/**
 * @file keepAwake.ts
 * @brief Keeps the screen on while somebody stands in front of the phone.
 *
 * The native module comes with the package `expo` itself (expo-keep-awake), which
 * is why it is asked for by its name here instead of being imported.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { requireOptionalNativeModule } from 'expo';
import { useEffect, useState } from 'react';

interface KeepAwakeModule {
  activate(tag: string): Promise<void>;
  deactivate(tag: string): Promise<void>;
}

/**
 * Returns false if the phone may switch its screen off all the same. Each place that
 * uses it has a `tag` of its own, so one that ends does not end the others.
 */
export function useKeepAwake(tag: string): boolean {
  const [ok, setOk] = useState(true);
  useEffect(() => {
    let active = true;
    const failed = () => {
      if (active) {
        setOk(false);
      }
    };
    const screen = requireOptionalNativeModule<KeepAwakeModule>('ExpoKeepAwake');
    Promise.resolve().then(() => {
      if (screen === null) {
        throw new Error('ExpoKeepAwake is not in this build.');
      }
      return screen.activate(tag);
    }).catch(failed);
    return () => {
      active = false;
      screen?.deactivate(tag).catch(() => {}); // the activity is already gone
    };
  }, [tag]);
  return ok;
}
