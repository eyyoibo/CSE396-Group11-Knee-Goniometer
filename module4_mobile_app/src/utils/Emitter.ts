/**
 * @file Emitter.ts
 * @brief Minimal type-safe event emitter (subscribe / unsubscribe / emit).
 */

export type Unsubscribe = () => void;

export class Emitter<T> {
  private listeners = new Set<(value: T) => void>();

  /** Adds a listener; calling the returned function removes it. */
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
