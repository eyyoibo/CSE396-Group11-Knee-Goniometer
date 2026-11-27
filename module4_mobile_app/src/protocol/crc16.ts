/**
 * @file crc16.ts
 * @brief CRC-16/CCITT (CCITT-FALSE) hesaplamasi.
 *
 * Parametreler firmware ile aynidir: baslangic 0xFFFF, polinom 0x1021,
 * giris/cikis yansitma yok, son XOR yok. "123456789" icin sonuc 0x29B1.
 */

import { CRC16_INIT, CRC16_POLY } from '../config/protocol';

export function crc16Ccitt(
  data: Uint8Array,
  start = 0,
  end = data.length,
): number {
  let crc = CRC16_INIT;
  for (let i = start; i < end; i += 1) {
    crc ^= data[i] << 8;
    for (let bit = 0; bit < 8; bit += 1) {
      crc = crc & 0x8000 ? ((crc << 1) ^ CRC16_POLY) & 0xffff : (crc << 1) & 0xffff;
    }
  }
  return crc;
}
