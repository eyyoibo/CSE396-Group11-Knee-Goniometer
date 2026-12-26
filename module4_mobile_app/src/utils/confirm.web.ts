/**
 * @file confirm.web.ts
 * @brief The same with the dialogs of the browser: Alert does nothing on the web.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

export function confirmDanger(title: string, message: string, _action: string, onConfirm: () => void | Promise<void>): void {
  if (window.confirm(`${title}\n\n${message}`)) {
    void onConfirm();
  }
}

export const inform = (title: string, message: string): void => window.alert(`${title}\n\n${message}`);
