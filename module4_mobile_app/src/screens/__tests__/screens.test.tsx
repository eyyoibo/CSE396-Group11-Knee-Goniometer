/**
 * @file screens.test.tsx
 * @brief Live, Motion and Device screens and the app shell (tab bar, link strip).
 */

import { act, fireEvent, screen } from '@testing-library/react-native';
import React from 'react';
import { Alert } from 'react-native';
import { SafeAreaProvider } from 'react-native-safe-area-context';

import { AppShell } from '../../App';
import { actAsync, advance, renderWithMotion } from '../../testing/renderWithTelemetry';
import { DeviceScreen } from '../DeviceScreen';
import { LiveScreen } from '../LiveScreen';
import { MotionScreen } from '../MotionScreen';

const LAYOUT = { nativeEvent: { layout: { width: 360, height: 300, x: 0, y: 0 } } };

async function press(target: string | RegExp) {
  await act(async () => {
    fireEvent.press(screen.getByText(target));
  });
  await advance(0);
}

async function pressId(id: string) {
  await act(async () => {
    fireEvent.press(screen.getByTestId(id));
  });
  await advance(0);
}

async function layout(id: string) {
  await act(async () => {
    fireEvent(screen.getByTestId(id), 'layout', LAYOUT);
  });
}

/** Plays the 3D page: it reports that the model is loaded. */
async function pageSays(id: string, message: object) {
  await act(async () => {
    screen.getByTestId(id).props.onMessage({ nativeEvent: { data: JSON.stringify(message) } });
  });
}

beforeEach(() => {
  jest.useFakeTimers();
  jest.setSystemTime(new Date(2026, 11, 7, 10, 0, 0));
});

afterEach(() => {
  jest.useRealTimers();
  jest.restoreAllMocks();
});

describe('LiveScreen', () => {
  it('asks to connect, then starts, shows both knees and pauses', async () => {
    const onOpenDevice = jest.fn();
    const r = await renderWithMotion(<LiveScreen active onOpenDevice={onOpenDevice} />);
    expect(screen.getByText('Not connected.')).toBeTruthy();
    await press('Connect');
    expect(onOpenDevice).toHaveBeenCalled();

    await actAsync(() => r.telemetry().connect());
    expect(screen.getByText('Stream paused. Press Start to measure.')).toBeTruthy();
    await actAsync(() => r.source.setManualKnee(42));
    await pressId('start-pause');
    await advance(600);
    expect(r.telemetry().isStreaming).toBe(true);
    expect(screen.getByTestId('readout-left')).toHaveTextContent(/42\.\d°/);
    expect(screen.getByTestId('readout-right')).toHaveTextContent(/42\.\d°/);

    await layout('live-figure');
    await advance(100);
    expect(screen.getByLabelText(/2D figure, left knee 42 degrees, right knee 42 degrees/)).toBeTruthy();
    expect(screen.getByText('Drag the left shank to bend. Double tap to release.')).toBeTruthy();

    await layout('live-chart');
    await press('Counts');
    await press('dN');
    await press('Camera Δ');
    await press('Angles');

    await pressId('start-pause');
    expect(r.telemetry().isStreaming).toBe(false);
  });

  it('drags the knee of the simulator and releases it', async () => {
    const r = await renderWithMotion(<LiveScreen active onOpenDevice={() => {}} />);
    await actAsync(() => r.telemetry().connect());
    await pressId('start-pause');
    await advance(200);
    await layout('live-figure');
    await advance(100);
    const figure = screen.getByTestId('live-figure');
    const touch = (x: number, y: number) => ({ nativeEvent: { locationX: x, locationY: y } });
    expect(figure.props.onStartShouldSetResponder()).toBe(true);
    await act(async () => {
      figure.props.onResponderGrant(touch(40, 260));
      figure.props.onResponderMove(touch(20, 240));
    });
    const held = r.source.getManualKnee();
    expect(held).toBeGreaterThan(0);
    expect(r.telemetry().manualKnee).toBe(held);
    await advance(200);
    expect(screen.getByText('Release')).toBeTruthy();
    await press('Release');
    expect(r.source.getManualKnee()).toBeNull();

    // Double tap releases too.
    await advance(500);
    await act(async () => {
      figure.props.onResponderGrant(touch(40, 260));
    });
    expect(r.source.getManualKnee()).not.toBeNull();
    await advance(500);
    await act(async () => {
      figure.props.onResponderGrant(touch(40, 260));
    });
    await advance(100);
    await act(async () => {
      figure.props.onResponderGrant(touch(40, 260));
    });
    expect(r.source.getManualKnee()).toBeNull();
  });

  it('records with subject and task and saves to History', async () => {
    const alert = jest.spyOn(Alert, 'alert');
    const r = await renderWithMotion(<LiveScreen active onOpenDevice={() => {}} />);
    await act(async () => {
      fireEvent.changeText(screen.getByLabelText('Subject'), 'P07');
      fireEvent.changeText(screen.getByLabelText('Task'), 'gait');
    });
    await actAsync(() => r.telemetry().connect());
    await pressId('start-pause');
    await advance(1000);
    expect(screen.getByText(/^Recording, \d+ samples/)).toBeTruthy();
    await pressId('save-session');
    await advance(0);
    expect(alert).toHaveBeenCalledWith('Session saved', expect.stringMatching(/^session_20261207_\d{6}_P07_gait\.csv/));
    expect((await r.store.list())[0]).toMatchObject({ subject: 'P07', task: 'gait' });
  });

  it('counts repetitions past the target angle', async () => {
    const r = await renderWithMotion(<LiveScreen active onOpenDevice={() => {}} />);
    await actAsync(() => r.telemetry().connect());
    await actAsync(() => r.source.setManualKnee(0));
    await pressId('start-pause');
    await advance(400);
    for (let i = 0; i < 2; i += 1) {
      await actAsync(() => r.source.setManualKnee(100));
      await advance(400);
      await actAsync(() => r.source.setManualKnee(0));
      await advance(400);
    }
    expect(screen.getByTestId('reps-left')).toHaveTextContent('2');
    await act(async () => {
      fireEvent.press(screen.getByLabelText('Raise left target'));
      fireEvent.press(screen.getByLabelText('Lower right target'));
    });
    await press('Reset count');
    expect(screen.getByTestId('reps-left')).toHaveTextContent('0');
  });
});

describe('MotionScreen', () => {
  it('runs the simulated camera and shows the comparison', async () => {
    const r = await renderWithMotion(<MotionScreen active />);
    expect(screen.getByText(/Film the subject from the side/)).toBeTruthy();
    await actAsync(() => r.telemetry().connect());
    await actAsync(() => r.source.setManualKnee(50));
    await actAsync(() => r.telemetry().sendCommand('S'));
    await press('Simulated');
    await advance(3000);

    expect(screen.getByTestId('compare-now')).toHaveTextContent(/Camera52\.\d°/);
    expect(screen.getByTestId('compare-window')).toHaveTextContent(/Bias\+2\.0°/);
    expect(screen.getByTestId('compare-session')).toHaveTextContent(/Bias\+2\.00°/);
    expect(screen.getByTestId('stage-footer')).toHaveTextContent(/^\d+ fps, left leg, visibility 98%$/);
    expect(screen.getByText(/^Simulated camera: the encoder angle/)).toBeTruthy();

    await press('Show Bland–Altman plot');
    expect(screen.getByTestId('bland-altman')).toBeTruthy();
    await press('Hide Bland–Altman plot');
    await press('Reset');
    await advance(300);
  });

  it('switches between the 3D and 2D simulations', async () => {
    const r = await renderWithMotion(<MotionScreen active />);
    await actAsync(() => r.telemetry().connect());
    await actAsync(() => r.telemetry().sendCommand('S'));
    expect(screen.getByText('Loading the 3D model')).toBeTruthy();
    expect(screen.getByTestId('sim3d-page').props.source.html).toContain('3D simulation');
    await pageSays('sim3d-page', { type: 'status', state: 'ready' });
    expect(screen.getByText('Drag to turn, double tap to reset')).toBeTruthy();
    await advance(200);
    await pageSays('sim3d-page', { type: 'status', state: 'error', message: 'WebGL is not available.' });
    expect(screen.getByText('WebGL is not available.')).toBeTruthy();

    await press('2D');
    expect(screen.queryByTestId('sim3d-page')).toBeNull();
    expect(screen.getByLabelText(/^2D figure/)).toBeTruthy();
  });

  it('starts the phone camera page and shows its state', async () => {
    const r = await renderWithMotion(<MotionScreen active />);
    await press('Phone camera');
    await advance(0);
    const page = screen.getByTestId('camera-page');
    expect(page.props.mediaCapturePermissionGrantType).toBe('grant');
    expect(screen.getByText('Starting the camera')).toBeTruthy();
    expect(screen.getByTestId('stage-footer')).toHaveTextContent('Starting');
    await pageSays('camera-page', { type: 'status', state: 'idle' });
    await pageSays('camera-page', { type: 'status', state: 'error', message: 'The camera is used by another app.' });
    expect(screen.getByText('The camera is used by another app.')).toBeTruthy();
    await press('Try again');
    await pageSays('camera-page', { type: 'status', state: 'ready' });
    await pageSays('camera-page', { type: 'nopose', t: Date.now() });
    await advance(300);
    expect(screen.getByText(/No person in view/)).toBeTruthy();
    expect(r.motion().status.state).toBe('ready');
  });

  it('changes the camera options and keeps them in the settings', async () => {
    const r = await renderWithMotion(<MotionScreen active />);
    await press('Show');
    await press('Right');
    await press('Strong');
    await press('+20');
    await press('−5');
    await press('Smoothed angle');
    await press('Front');
    await press('Full model');
    await act(async () => {
      fireEvent(screen.getByLabelText('Knees from the encoders'), 'valueChange', false);
    });
    expect(r.telemetry().settings.camera).toEqual({
      facing: 'user',
      model: 'full',
      legMode: 'right',
      smoothing: 'strong',
      latencyMs: 55,
      metricsOn: 'smoothed',
      kneesFromEncoder: false,
    });
    await press('Hide');
    expect(screen.getByText('right leg, strong 1.5 hz smoothing, 55 ms latency, front camera, full model')).toBeTruthy();
  });
});

describe('DeviceScreen', () => {
  it('connects to the simulator and applies device settings', async () => {
    const r = await renderWithMotion(<DeviceScreen />);
    expect(screen.getByTestId('connection-banner')).toHaveTextContent('Disconnected');
    expect(screen.getByTestId('apply-settings')).toBeDisabled();
    await pressId('connect-button');
    expect(screen.getByTestId('connection-banner')).toHaveTextContent('Connected to the simulator');

    await act(async () => {
      fireEvent.changeText(screen.getByLabelText('Stream rate'), '100');
      fireEvent.changeText(screen.getByLabelText('Brace ratio'), '2,5');
    });
    await act(async () => {
      fireEvent.press(screen.getAllByText('−1')[0]); // left direction
    });
    await act(async () => {
      fireEvent(screen.getByLabelText('Clamp angle to 0–180°'), 'valueChange', true);
    });
    await pressId('apply-settings');
    expect(screen.getByTestId('apply-result')).toHaveTextContent('Applied: 100 Hz, filter 1000 ns, ratio 2.5. Not stored on the ESP32.');
    expect(r.source.getDeviceSettings()).toEqual({
      rateHz: 100, filterNs: 1000, ratio: 2.5, leftDirection: -1, rightDirection: 1, clamp: true,
    });
    expect(r.settingsStore.saved.device.rateHz).toBe(100);

    await actAsync(() => r.telemetry().sendCommand('S'));
    await advance(3000);
    expect(screen.getByTestId('health-rate')).toHaveTextContent(/of 100 Hz/);
    expect(screen.getByText(/^(99|100)\.\d of 100 Hz$/)).toBeTruthy();

    await pressId('connect-button');
    expect(screen.getByTestId('connection-banner')).toHaveTextContent('Disconnected');
  });

  it('explains invalid values and restores the defaults', async () => {
    await renderWithMotion(<DeviceScreen />);
    await act(async () => {
      fireEvent.changeText(screen.getByLabelText('Stream rate'), '500');
    });
    expect(screen.getByText(/Stream rate must be between 1 and 200/)).toBeTruthy();
    await act(async () => {
      fireEvent.changeText(screen.getByLabelText('Glitch filter'), '2000');
      fireEvent.changeText(screen.getByLabelText('Stream rate'), '');
    });
    expect(screen.getByText(/whole number/)).toBeTruthy();
    await press('Defaults');
    expect(screen.getByLabelText('Stream rate').props.value).toBe('50');
    expect(screen.queryByText(/Changing the glitch filter/)).toBeNull();
  });
});

describe('AppShell', () => {
  it('switches tabs, keeps visited screens and opens Connect from the header', async () => {
    const r = await renderWithMotion(
      <SafeAreaProvider initialMetrics={{
        frame: { x: 0, y: 0, width: 360, height: 720 },
        insets: { top: 24, left: 0, right: 0, bottom: 16 },
      }}>
        <AppShell />
      </SafeAreaProvider>,
    );
    expect(screen.getByTestId('link-strip')).toHaveTextContent(/Knee GoniometerSimulatorDisconnected/);
    // The tabs of the original app, in its order.
    expect(screen.getAllByRole('tab').slice(-5).map((t) => t.props.accessibilityLabel))
      .toEqual(['Connect', 'Dashboard', 'Camera', 'History', 'Settings']);
    await pressId('tab-motion');
    expect(screen.getByTestId('camera-source')).toBeTruthy();
    await pressId('tab-history');
    expect(screen.getByText('No saved sessions')).toBeTruthy();
    await pressId('tab-settings');
    expect(screen.getByText('About')).toBeTruthy();
    await pressId('link-strip');
    expect(screen.getByTestId('connect-button')).toBeTruthy();
    await pressId('connect-button');
    await pressId('tab-live');
    await pressId('start-pause');
    await advance(1500);
    expect(screen.getByTestId('link-strip')).toHaveTextContent(/Simulator · \d+\/50 Hz · 0\.0% lost/);
    expect(screen.getByTestId('link-strip')).toHaveTextContent(/Streaming/);
    expect(screen.getByTestId('link-strip')).toHaveTextContent(/00:00:0\d/);
    expect(r.telemetry().isRecording).toBe(true);
  });
});
