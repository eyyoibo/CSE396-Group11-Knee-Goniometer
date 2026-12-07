/**
 * @file WebPage.web.tsx
 * @brief Hosts a bundled page in an iframe for the web build, with the same
 *        message protocol as the phone's WebView.
 */

import React, { forwardRef, useEffect, useImperativeHandle, useRef } from 'react';
import { View } from 'react-native';

import { palette } from '../../theme';
import { parseMessage, WebPageHandle, WebPageProps } from './types';

export const WebPage = forwardRef<WebPageHandle, WebPageProps>(
  ({ html, onMessage, camera = false, style, testID }, ref) => {
    const frame = useRef<HTMLIFrameElement | null>(null);
    const handler = useRef(onMessage);
    handler.current = onMessage;

    useImperativeHandle(ref, () => ({
      post: (message: object) => frame.current?.contentWindow?.postMessage(JSON.stringify(message), '*'),
    }), []);

    useEffect(() => {
      const listener = (event: MessageEvent) => {
        if (frame.current === null || event.source !== frame.current.contentWindow) {
          return;
        }
        const message = parseMessage(event.data);
        if (message !== null) {
          handler.current(message);
        }
      };
      window.addEventListener('message', listener);
      return () => window.removeEventListener('message', listener);
    }, []);

    return (
      <View style={[{ backgroundColor: palette.base, overflow: 'hidden' }, style]} testID={testID}>
        {React.createElement('iframe', {
          ref: frame,
          srcDoc: html,
          allow: camera ? 'camera' : undefined,
          style: { border: 0, width: '100%', height: '100%', display: 'block', background: palette.base },
          title: testID ?? 'page',
        })}
      </View>
    );
  },
);

WebPage.displayName = 'WebPage';
