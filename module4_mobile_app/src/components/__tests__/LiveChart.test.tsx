/**
 * @file LiveChart.test.tsx
 * @brief The live line keeps samples taken before the dashboard is opened.
 */

import { render, screen } from '@testing-library/react-native';
import React from 'react';

import { LiveChart } from '../LiveChart';
import { clearLiveSeries, recordLiveSample } from '../liveSeries';

beforeEach(() => {
  jest.useFakeTimers();
  jest.setSystemTime(0);
  clearLiveSeries();
});

afterEach(() => {
  clearLiveSeries();
  jest.useRealTimers();
});

describe('LiveChart', () => {
  it('draws from the straight knee even if those samples arrived earlier', async () => {
    recordLiveSample(0.4, 0.2, true, true);
    jest.setSystemTime(800);
    recordLiveSample(32, 28, true, true);

    await render(
      <LiveChart
        leftAngle={32}
        rightAngle={28}
        sampleCount={2}
        streaming
        connected
        width={320}
      />,
    );

    expect(screen.getByLabelText(/Live knee angle over time from 0\.4/)).toBeTruthy();
  });
});
