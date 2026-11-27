/**
 * @file protocol.ts
 * @brief ESP32 telemetri protokolu sabitleri.
 *
 * Kaynak: module1_hardware_encoder/include/telemetry_packet.h
 * Firmware ile ayni kalmasi gereken tum degerler bu dosyada tutulur.
 * "ACIK KARAR" ile isaretli degerler ekip karari bekler; karar degisirse
 * yalnizca bu dosya guncellenir.
 */

/** Paket baslik baytlari (0xAA 0x55). */
export const PACKET_HEADER_0 = 0xaa;
export const PACKET_HEADER_1 = 0x55;

/** Paket boyutu (bayt). */
export const PACKET_SIZE = 28;

/** CRC hesabina giren bayt sayisi (CRC alani haric). */
export const CRC_PAYLOAD_SIZE = PACKET_SIZE - 2;

/** CRC-16/CCITT parametreleri (baslangic 0xFFFF, polinom 0x1021). */
export const CRC16_INIT = 0xffff;
export const CRC16_POLY = 0x1021;

/** Paket alanlarinin bayt ofsetleri (little-endian, packed struct). */
export const PacketOffset = {
  header: 0,
  seq: 2,
  timestampMs: 6,
  leftCount: 10,
  rightCount: 14,
  leftAngle: 18,
  rightAngle: 22,
  crc16: 26,
} as const;

/**
 * Enkoder parametreleri: 5000 PPR, 4x kuadratur -> tur basina 20000 sayim.
 * (Eski esp32_encoder.ino prototipi 600 PPR kullaniyordu.)
 */
export const ENCODER_PPR = 5000;
export const QUADRATURE_MULTIPLIER = 4;
export const COUNTS_PER_REV = ENCODER_PPR * QUADRATURE_MULTIPLIER;
export const DEG_PER_COUNT = 360 / COUNTS_PER_REV;

/** Telemetri gonderim frekansi. */
export const TX_FREQ_HZ = 50;
export const TX_PERIOD_MS = 1000 / TX_FREQ_HZ;

/** Kontrol komutlari: Z = sifirla, S = akisi baslat, P = akisi duraklat. */
export type Command = 'Z' | 'S' | 'P';

/**
 * ACIK KARAR: komutlarin sonuna satir sonu eklenip eklenmeyecegi.
 * Firmware tek bayt okuyor; '\n' gonderilirse fazladan bayt olarak gider.
 */
export const COMMAND_TERMINATOR = '';

/** ACIK KARAR: ESP32'nin Bluetooth yayin adi (main.c iskeletinde "KNEE_GONIO"). */
export const DEVICE_NAME = 'KNEE_GONIO';
