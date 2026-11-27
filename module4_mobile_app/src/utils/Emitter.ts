/**
 * @file Emitter.ts
 * @brief Basit, tip guvenli olay yayinlayici (dinleyici ekle / cikar / yayinla).
 */

export type Unsubscribe = () => void;

export class Emitter<T> {
  private listeners = new Set<(value: T) => void>();

  /** Dinleyici ekler; donen fonksiyon cagrilinca dinleyici cikarilir. */
  subscribe(listener: (value: T) => void): Unsubscribe {
    this.listeners.add(listener);
    return () => {
      this.listeners.delete(listener);
    };
  }

  emit(value: T): void {
    this.listeners.forEach((listener) => listener(value));
  }

  clear(): void {
    this.listeners.clear();
  }
}
