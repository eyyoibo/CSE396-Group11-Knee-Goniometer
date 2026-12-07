/**
 * @file types.ts
 * @brief Shared props of the web page host (WebView on phones, iframe on web).
 */

import { StyleProp, ViewStyle } from 'react-native';

export interface WebPageHandle {
  /** Sends a JSON message to the page. */
  post(message: object): void;
}

export interface WebPageProps {
  /** Complete HTML document (src/web/pageHtml.ts). */
  html: string;
  /** Called with each JSON message the page posts; malformed messages are dropped. */
  onMessage(message: Record<string, unknown>): void;
  /** Lets the page open the camera (getUserMedia). */
  camera?: boolean;
  style?: StyleProp<ViewStyle>;
  testID?: string;
}

export function parseMessage(data: unknown): Record<string, unknown> | null {
  try {
    const value = typeof data === 'string' ? JSON.parse(data) : data;
    return value !== null && typeof value === 'object' && !Array.isArray(value)
      ? (value as Record<string, unknown>)
      : null;
  } catch {
    return null;
  }
}
