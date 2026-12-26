/**
 * @file keepAwake.web.ts
 * @brief The web version of keepAwake.ts: the wake lock of the browser.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { useEffect, useState } from 'react';

export function useKeepAwake(tag: string): boolean {
  const [ok, setOk] = useState(true);
  useEffect(() => {
    let active = true;
    const lock = 'wakeLock' in navigator ? navigator.wakeLock.request('screen') : Promise.reject(new Error('no wake lock'));
    lock.catch(() => active && setOk(false));
    return () => {
      active = false;
      lock.then((screen) => screen.release()).catch(() => {});
    };
  }, [tag]);
  return ok;
}
