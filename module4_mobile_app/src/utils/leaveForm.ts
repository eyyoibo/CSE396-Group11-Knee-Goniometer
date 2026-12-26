/**
 * @file leaveForm.ts
 * @brief Closes a form, but not with changes that nobody saved.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { confirmDanger } from './confirm';

/** Closes a form; asks first if something in it was changed. */
export function leaveForm(changed: boolean, close: () => void): void {
  if (changed) {
    confirmDanger('Changes not saved', 'Leave without saving the changes?', 'Leave without saving', close);
  } else {
    close();
  }
}
