/**
 * @file crc16.test.ts
 * @brief CRC-16/CCITT birim testleri.
 */

import { crc16Ccitt } from '../crc16';

const ascii = (text: string) => Uint8Array.from(text, (ch) => ch.charCodeAt(0));

describe('crc16Ccitt', () => {
  it('standart kontrol degerini uretir ("123456789" -> 0x29B1)', () => {
    expect(crc16Ccitt(ascii('123456789'))).toBe(0x29b1);
  });

  it('bos veri icin baslangic degerini dondurur', () => {
    expect(crc16Ccitt(new Uint8Array(0))).toBe(0xffff);
  });

  it('start/end araligini dikkate alir', () => {
    const data = ascii('xx123456789yy');
    expect(crc16Ccitt(data, 2, 11)).toBe(0x29b1);
  });

  it('tek bitlik degisikligi yakalar', () => {
    const data = ascii('123456789');
    data[4] ^= 0x01;
    expect(crc16Ccitt(data)).not.toBe(0x29b1);
  });
});
