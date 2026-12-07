/**
 * @file WebPage.tsx
 * @brief Hosts a bundled page in react-native-webview (Android / iOS).
 *
 * The camera and 3D pages run in their own web view process, so MediaPipe
 * and WebGL never block the app's JavaScript thread. A secure base URL is
 * required for getUserMedia; the camera permission is granted to the page
 * only when the `camera` prop is set (the app asks the OS first).
 */

import React, { forwardRef, useImperativeHandle, useMemo, useRef } from 'react';
import { WebView, WebViewMessageEvent } from 'react-native-webview';
import type { WebViewProps } from 'react-native-webview';

import { palette } from '../../theme';
import { parseMessage, WebPageHandle, WebPageProps } from './types';

/** react-native-webview's class typings do not accept a ref under React 19's JSX types. */
const NativeWebView = WebView as unknown as React.ComponentType<WebViewProps & { ref?: React.Ref<WebView> }>;

export const WebPage = forwardRef<WebPageHandle, WebPageProps>(
  ({ html, onMessage, camera = false, style, testID }, ref) => {
    const view = useRef<WebView>(null);
    const handler = useRef(onMessage);
    handler.current = onMessage;

    useImperativeHandle(ref, () => ({
      post: (message: object) => view.current?.postMessage(JSON.stringify(message)),
    }), []);

    const source = useMemo(() => ({ html, baseUrl: 'https://localhost/' }), [html]);

    return (
      <NativeWebView
        ref={view}
        testID={testID}
        source={source}
        originWhitelist={['*']}
        onMessage={(event: WebViewMessageEvent) => {
          const message = parseMessage(event.nativeEvent.data);
          if (message !== null) {
            handler.current(message);
          }
        }}
        javaScriptEnabled
        domStorageEnabled
        cacheEnabled
        cacheMode="LOAD_DEFAULT"
        allowsInlineMediaPlayback
        mediaPlaybackRequiresUserAction={false}
        mediaCapturePermissionGrantType={camera ? 'grant' : 'deny'}
        scrollEnabled={false}
        bounces={false}
        overScrollMode="never"
        setSupportMultipleWindows={false}
        androidLayerType="hardware"
        style={[{ backgroundColor: palette.base }, style]}
      />
    );
  },
);

WebPage.displayName = 'WebPage';
