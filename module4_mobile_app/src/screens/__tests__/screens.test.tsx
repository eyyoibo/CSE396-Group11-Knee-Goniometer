/**
 * @file screens.test.tsx
 * @brief Live, Motion and Device screens and the app shell (tab bar, link strip).
 */

import { act, fireEvent, screen, within } from '@testing-library/react-native';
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
    expect(screen.getByText('Stream paused. Press Start to see the angles, or Record to save them.')).toBeTruthy();
    await actAsync(() => r.source.setManualKnee(42));
    await pressId('start-pause');
    await advance(600);
    expect(r.telemetry().isStreaming).toBe(true);
    expect(screen.getByTestId('readout-left')).toHaveTextContent(/42\.\d°/);
    expect(screen.getByTestId('readout-right')).toHaveTextContent(/42\.\d°/);
    expect(screen.getByTestId('range-left')).toHaveTextContent('42 to 42°');

    await layout('live-figure');
    await advance(100);
    expect(screen.getByLabelText('2D figure, left knee 42 degrees, right knee 42 degrees')).toBeTruthy();
    expect(screen.getByText('Drag a shank to bend, double tap: automatic')).toBeTruthy();

    await layout('live-chart');
    expect(screen.getByText('Knee angle (degrees)')).toBeTruthy();

    await pressId('start-pause');
    expect(r.telemetry().isStreaming).toBe(false);
  });

  it('has the charts of the desktop program', async () => {
    const r = await renderWithMotion(<LiveScreen active onOpenDevice={() => {}} />);
    await press('Bland-Altman');
    expect(screen.getByText(/^No paired samples yet/)).toBeTruthy();
    await actAsync(() => r.telemetry().connect());
    await actAsync(() => r.telemetry().sendCommand('S'));
    await actAsync(() => r.motion().setSource('simulated'));
    await advance(3000);
    expect(screen.getByLabelText(/^Bland-Altman plot, \d+ pairs, bias 2\.0\d degrees$/)).toBeTruthy();
    for (const [tab, axis] of [
      ['Angles', 'Knee angle (degrees)'], ['Difference', 'Camera minus encoder (degrees)'],
      ['Ankle', /^Ankle \(degrees\)/], ['Speed', 'Counts per packet'],
    ] as const) {
      await press(tab);
      expect(screen.getByText(axis)).toBeTruthy();
    }
    expect(r.telemetry().series.get('cameraAnkle').last()?.v).toEqual(expect.any(Number));
    await act(async () => {
      fireEvent.press(screen.getByRole('tab', { name: 'Counts' }));
    });
    expect(screen.getAllByText('Counts')).toHaveLength(2); // the tab and the axis
  });

  it('says why a chart is empty', async () => {
    const r = await renderWithMotion(<LiveScreen active onOpenDevice={() => {}} />);
    expect(screen.getByText('No values yet: connect the board or the simulator.')).toBeTruthy();
    await press('Difference');
    expect(screen.getByText('No values yet: connect the board or the simulator and start the camera on the Camera page.')).toBeTruthy();
    await actAsync(() => r.telemetry().connect());
    await press('Speed');
    expect(screen.getByText('No values yet: press Start.')).toBeTruthy();
    await pressId('start-pause');
    await advance(600);
    expect(screen.queryByText(/^No values yet/)).toBeNull();
    await press('Ankle');
    expect(screen.getByText('No values yet: start the camera on the Camera page.')).toBeTruthy();
  });

  it('shows one chart over the whole screen', async () => {
    await renderWithMotion(<LiveScreen active onOpenDevice={() => {}} />);
    await press('Speed');
    await pressId('chart-large');
    await layout('chart-room');
    await advance(0);
    expect(screen.getByTestId('chart-page')).toBeTruthy();
    expect(screen.getByText('Counts per packet')).toBeTruthy(); // the same chart, once
    await press('Angles');
    expect(screen.getByText('Knee angle (degrees)')).toBeTruthy();
    await press('‹ Close');
    expect(screen.queryByTestId('chart-page')).toBeNull();
    expect(screen.getByText('Knee angle (degrees)')).toBeTruthy();
  });

  it('sets the zero, says when, and can be cancelled', async () => {
    const r = await renderWithMotion(<LiveScreen active onOpenDevice={() => {}} />);
    await actAsync(() => r.telemetry().connect());
    expect(screen.getByTestId('zero-state')).toHaveTextContent(/not set since connecting/);
    await pressId('zero');
    await advance(300);
    expect(screen.getByText('Setting zero: stand still with both knees straight...')).toBeTruthy();
    expect(screen.getByTestId('record')).toBeDisabled();
    await pressId('zero');
    expect(screen.getByText('The zero was not changed.')).toBeTruthy();
    expect(screen.getByTestId('zero-state')).toHaveTextContent(/not set since connecting/);

    await pressId('zero');
    await advance(6000);
    expect(screen.getByText('Zero set. Both knees read 0 degrees.')).toBeTruthy();
    expect(screen.getByTestId('zero-state')).toHaveTextContent(/set 10:00$/);
    await advance(6000);
    expect(screen.queryByTestId('device-notice')).toBeNull();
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
    // Beside the leg nothing is grabbed: the page can be scrolled there.
    await act(async () => {
      figure.props.onResponderGrant(touch(40, 260));
    });
    expect(figure.props.onMoveShouldSetResponder()).toBe(false);
    expect(r.source.getManualKnee()).toBeNull();
    await advance(500);
    // The person stands in the middle and faces left; the shank bends to the right.
    await act(async () => {
      figure.props.onResponderGrant(touch(180, 190));
      figure.props.onResponderMove(touch(222, 175));
    });
    const held = r.source.getManualKnee();
    expect(held).toBeGreaterThan(50);
    expect(held).toBeLessThan(110);
    expect(r.telemetry().manualKnee).toBe(held);
    await advance(200);
    expect(screen.getByText('Release')).toBeTruthy();
    await press('Release');
    expect(r.source.getManualKnee()).toBeNull();

    // Double tap releases too.
    await advance(500);
    await act(async () => {
      figure.props.onResponderGrant(touch(180, 190));
      figure.props.onResponderMove(touch(222, 175));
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

  it('shows the figure from the front, where nothing can be dragged, and keeps the choice', async () => {
    const r = await renderWithMotion(<LiveScreen active onOpenDevice={() => {}} />);
    await actAsync(() => r.telemetry().connect());
    await pressId('start-pause');
    await layout('live-figure');
    await advance(200);
    expect(screen.getByText(/Drag a shank/)).toBeTruthy();
    await press('Front');
    await advance(200);
    expect(r.telemetry().settings.fromFront).toBe(true);
    expect(screen.queryByText(/Drag a shank/)).toBeNull();
    expect(screen.getByText(/The knees bend towards you/)).toBeTruthy();
    expect(screen.getByTestId('live-figure').props.onStartShouldSetResponder()).toBe(false);
    // The numbers stand in the order of the legs.
    expect(within(screen.getByTestId('live-figure-readout')).getAllByText(/knee/).map((t) => String(t.props.children)))
      .toEqual([expect.stringMatching(/^Right/), expect.stringMatching(/^Left/)]);
    await press('Side');
    await advance(200);
    expect(screen.getByText(/Drag a shank/)).toBeTruthy();
  });

  it('records with person and task and saves to History', async () => {
    const alert = jest.spyOn(Alert, 'alert');
    const r = await renderWithMotion(<LiveScreen active onOpenDevice={() => {}} />);
    await pressId('person-row');
    await pressId('person-new');
    await act(async () => {
      fireEvent.changeText(screen.getByLabelText('Code'), 'P07');
      fireEvent.changeText(screen.getByLabelText('Name (optional)'), 'Ayşe');
    });
    await pressId('person-save');
    expect(screen.getByRole('radio', { name: 'P07', checked: true })).toBeTruthy(); // a new person is chosen
    await press('‹ Close');
    expect(screen.getByLabelText('Person: P07, Ayşe. Change')).toBeTruthy();
    await act(async () => {
      fireEvent.changeText(screen.getByLabelText('Task'), 'gait');
    });
    await actAsync(() => r.telemetry().connect());
    await pressId('record');
    await advance(1000);
    expect(screen.getByLabelText('Zero (Z)')).toBeDisabled();
    expect(screen.getByLabelText('Pause (P)')).toBeDisabled();
    expect(screen.getByText(/^Recording, \d+ samples/)).toBeTruthy();
    await pressId('record');
    await advance(0);
    expect(alert).toHaveBeenCalledWith('Session saved', expect.stringMatching(/^session_20261207_\d{6}_P07_gait\.csv/));
    expect((await r.store.list())[0]).toMatchObject({ subject: 'P07', task: 'gait' });
    const [person] = (await r.people.list()).profiles;
    expect((await r.store.list())[0].profileId).toBe(person.id);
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
    expect(screen.getByText(/Film the person from the side/)).toBeTruthy();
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

    await press('Show Bland-Altman plot');
    expect(screen.getByTestId('bland-altman')).toBeTruthy();
    await press('Hide Bland-Altman plot');
    await press('Reset');
    await advance(300);
  });

  it('switches between the 3D and 2D figures', async () => {
    const r = await renderWithMotion(<MotionScreen active />);
    await actAsync(() => r.telemetry().connect());
    await actAsync(() => r.telemetry().sendCommand('S'));
    expect(screen.getByText('Loading the 3D figure')).toBeTruthy();
    expect(screen.getByTestId('figure3d-page').props.source.html).toContain('FIGURE_ASSETS');
    await pageSays('figure3d-page', { type: 'status', state: 'ready' });
    expect(screen.queryByText('Loading the 3D figure')).toBeNull();
    await advance(200);
    await pageSays('figure3d-page', { type: 'status', state: 'error', message: 'WebGL is not available.' });
    expect(screen.getByText('WebGL is not available.')).toBeTruthy();

    await press('2D');
    expect(r.telemetry().settings.figure).toBe('2d');
    expect(screen.queryByTestId('figure3d-page')).toBeNull();
    expect(screen.getByLabelText(/^2D figure/)).toBeTruthy();
    await press('Sitting');
    expect(r.telemetry().settings.sitting).toBe(true);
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
    await advance(1500);
    expect(screen.getByText('The camera sends no pictures.')).toBeTruthy();
    expect(screen.queryByText(/No person in view/)).toBeNull();
    expect(r.motion().status.state).toBe('ready');
  });

  it('keeps the camera and its options as they are during a recording', async () => {
    const r = await renderWithMotion(<MotionScreen active />);
    await actAsync(() => r.telemetry().connect());
    await press('Simulated');
    await press('Show');
    await actAsync(() => r.telemetry().startRecording());
    const before = r.telemetry().settings.camera;
    await act(async () => {
      fireEvent.press(within(screen.getByTestId('camera-source')).getByText('Off'));
    });
    for (const label of ['Right', 'Strong', '+20', 'Smoothed angle', 'Front camera', 'Full model']) {
      await press(label);
    }
    expect(r.motion().source).toBe('simulated');
    expect(r.telemetry().settings.camera).toEqual(before);
    expect(screen.getByText(/^A recording is running/)).toBeTruthy();
    await actAsync(async () => {
      await r.telemetry().endSession();
    });
    await press('Right');
    expect(r.telemetry().settings.camera.legMode).toBe('right');
  });

  it('changes the camera options and keeps them in the settings', async () => {
    const r = await renderWithMotion(<MotionScreen active />);
    await press('Show');
    await press('Right');
    await press('Strong');
    await press('+20');
    await press('−5');
    await press('Smoothed angle');
    await press('Front camera');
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
    expect(screen.getByTestId('apply-result')).toHaveTextContent('Applied: 100 Hz, filter 1000 ns, ratio 2.5. The app sends them again after every connection. '
      + 'Stand with both knees straight and press Zero.');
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

  it('keeps the source during a recording and says that a lost connection saved it', async () => {
    const r = await renderWithMotion(<DeviceScreen />);
    await actAsync(() => r.telemetry().connect());
    await actAsync(() => r.telemetry().startRecording());
    await advance(500);
    expect(screen.getByRole('tab', { name: 'Simulator' })).toBeDisabled();
    expect(screen.getByText(/Disconnecting ends and saves it/)).toBeTruthy();
    await pressId('connect-button');
    expect(screen.getByTestId('connection-notice')).toHaveTextContent(/It is saved in History\.$/);
    expect(await r.store.list()).toHaveLength(1);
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
    expect(screen.getAllByRole('tab').slice(-6).map((t) => t.props.accessibilityLabel))
      .toEqual(['Connect', 'Dashboard', 'Camera', 'Movements', 'History', 'Settings']);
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
    await pressId('record');
    await advance(1500);
    expect(screen.getByTestId('link-strip')).toHaveTextContent(/Simulator · \d+\/50 Hz · 0\.0% lost/);
    expect(screen.getByTestId('link-strip')).toHaveTextContent(/Streaming/);
    expect(screen.getByTestId('link-strip')).toHaveTextContent(/00:00:0\d/);
    expect(r.telemetry().isRecording).toBe(true);
  });
});
