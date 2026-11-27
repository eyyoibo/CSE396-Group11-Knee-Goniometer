/**
 * @file AngleGauge.test.tsx
 * @brief Aci kadrani bileseninin cizim testleri.
 */

import { render, screen } from '@testing-library/react-native';
import React from 'react';

import { AngleGauge } from '../AngleGauge';

describe('AngleGauge', () => {
  it('baslik, sayisal deger ve araligi gosterir', async () => {
    await render(<AngleGauge angle={45.27} label="Sol Diz" />);
    expect(screen.getByText('Sol Diz')).toBeTruthy();
    expect(screen.getByText('45.3°')).toBeTruthy();
    expect(screen.getByText('0° - 150°')).toBeTruthy();
  });

  it('erisilebilirlik etiketinde aciyi okur', async () => {
    await render(<AngleGauge angle={90} label="Sag Diz" />);
    expect(screen.getByLabelText('Sag Diz: 90.0 derece')).toBeTruthy();
  });

  it('ibre aciya gore konumlanir (75 derece -> dikey, tepeye dogru)', async () => {
    await render(<AngleGauge angle={75} size={240} />);
    const needle = screen.getByTestId('gauge-needle');
    const { x1, y1, x2, y2 } = needle.props;
    expect(Number(x2)).toBeCloseTo(Number(x1), 3);
    expect(Number(y2)).toBeLessThan(Number(y1));
  });

  it('aralik disindaki degeri gosterir ve uyari verir', async () => {
    await render(<AngleGauge angle={-5.5} />);
    expect(screen.getByText('-5.5°')).toBeTruthy();
    expect(screen.getByText('Aralik disi')).toBeTruthy();
  });

  it('gecersiz veride ibreyi gizler ve yer tutucu gosterir', async () => {
    await render(<AngleGauge angle={Number.NaN} />);
    expect(screen.getByText('--.-°')).toBeTruthy();
    expect(screen.queryByTestId('gauge-needle')).toBeNull();
  });
});
