/**
 * @file jestSetup.ts
 * @brief Global Jest mocks (not part of the app code).
 *
 * react-native-webview is a native view; in tests it becomes a plain View
 * that keeps its props, so a test can read the HTML it was given and call
 * onMessage to play the page's side of the conversation. postMessage calls
 * are recorded on the component (WebViewMock.posted).
 *
 * libkg runs as WebAssembly, so the tests check the project's real C code and
 * the C layer the phone uses (modules/knee-goniometer/cpp), not a copy.
 */

jest.mock('../../modules/knee-goniometer/src/native', () => (
  jest.requireActual('../../modules/knee-goniometer/src/native.web')
));
jest.mock('../../modules/session-report/src/native', () => (
  jest.requireActual('../../modules/session-report/src/native.web')
));

jest.mock('react-native-safe-area-context', () => (
  jest.requireActual('react-native-safe-area-context/jest/mock').default
));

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
