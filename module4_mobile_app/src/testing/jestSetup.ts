/**
 * @file jestSetup.ts
 * @brief Global Jest mocks (not part of the app code).
 *
 * react-native-webview is a native view; in tests it becomes a plain View
 * that keeps its props, so a test can read the HTML it was given and call
 * onMessage to play the page's side of the conversation. postMessage calls
 * are recorded on the component (WebViewMock.posted).
 */

jest.mock('react-native-webview', () => {
  /* eslint-disable @typescript-eslint/no-require-imports */
  const React = require('react');
  const { View } = require('react-native');
  /* eslint-enable @typescript-eslint/no-require-imports */
  const posted: string[] = [];
  const WebView = React.forwardRef((props: Record<string, unknown>, ref: unknown) => {
    React.useImperativeHandle(ref, () => ({
      postMessage: (data: string) => posted.push(data),
      injectJavaScript: () => {},
      reload: () => {},
    }));
    return React.createElement(View, { ...props, testID: props.testID ?? 'webview' });
  });
  WebView.displayName = 'WebViewMock';
  WebView.posted = posted;
  return { __esModule: true, default: WebView, WebView };
});
