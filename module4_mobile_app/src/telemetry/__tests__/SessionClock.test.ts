/**
 * @file SessionClock.test.ts
 * @brief Seans kronometresi ve sure bicimlendirme testleri.
 */

import { formatDuration } from '../../utils/format';
import { SessionClock } from '../SessionClock';

describe('SessionClock', () => {
  it('baslamadan once 0 ve durmus durumdadir', () => {
    const clock = new SessionClock();
    expect(clock.isRunning).toBe(false);
    expect(clock.elapsedMs(5000)).toBe(0);
  });

  it('calisirken sureyi sayar, duraklatinca durur, devam edince ekler', () => {
    const clock = new SessionClock();
    clock.start(1000);
    expect(clock.elapsedMs(4000)).toBe(3000);
    clock.pause(4000);
    expect(clock.elapsedMs(10000)).toBe(3000);
    clock.start(10000);
    expect(clock.elapsedMs(12000)).toBe(5000);
  });

  it('art arda start/pause cagrilari sonucu bozmaz', () => {
    const clock = new SessionClock();
    clock.start(0);
    clock.start(500); // zaten calisiyor; baslangic degismez
    clock.pause(1000);
    clock.pause(2000); // zaten durmus
    expect(clock.elapsedMs(3000)).toBe(1000);
  });

  it('reset her seyi sifirlar', () => {
    const clock = new SessionClock();
    clock.start(0);
    clock.reset();
    expect(clock.isRunning).toBe(false);
    expect(clock.elapsedMs(9000)).toBe(0);
  });
});

describe('formatDuration', () => {
  it('dakika:saniye ve saat:dakika:saniye yazar', () => {
    expect(formatDuration(0)).toBe('00:00');
    expect(formatDuration(3999)).toBe('00:03');
    expect(formatDuration(65_000)).toBe('01:05');
    expect(formatDuration(3_725_000)).toBe('1:02:05');
  });

  it('gecersiz ve negatif degerde 00:00 yazar', () => {
    expect(formatDuration(-10)).toBe('00:00');
    expect(formatDuration(Number.NaN)).toBe('00:00');
  });
});
