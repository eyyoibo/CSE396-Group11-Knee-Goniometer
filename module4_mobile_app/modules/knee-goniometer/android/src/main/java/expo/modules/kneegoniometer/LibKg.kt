package expo.modules.kneegoniometer

import java.nio.ByteBuffer

/**
 * The functions of kg_mobile.h, connected by kg_mobile_jni.c. Every buffer is a direct one.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */
internal object LibKg {
  init {
    System.loadLibrary("kgmobile")
  }

  @JvmStatic
  external fun stateSize(kind: Int): Int

  @JvmStatic
  external fun streamInit(stream: ByteBuffer)

  @JvmStatic
  external fun streamResync(stream: ByteBuffer)

  @JvmStatic
  external fun feed(
    stream: ByteBuffer,
    link: ByteBuffer,
    history: ByteBuffer,
    data: ByteBuffer,
    length: Int,
    nowMs: Double,
    out: ByteBuffer
  ): Int

  @JvmStatic
  external fun streamCounters(stream: ByteBuffer, out: ByteBuffer)

  @JvmStatic
  external fun encodePacket(values: ByteBuffer, out: ByteBuffer)

  @JvmStatic
  external fun linkInit(link: ByteBuffer, rateWindowMs: Double, spacingWindow: Int)

  @JvmStatic
  external fun linkUpdate(link: ByteBuffer, seq: Double, deviceMs: Double, hostMs: Double)

  @JvmStatic
  external fun linkSnapshot(link: ByteBuffer, nowMs: Double, out: ByteBuffer)

  @JvmStatic
  external fun historyInit(history: ByteBuffer, keepMs: Double, offsetWindow: Int, maxGapMs: Double)

  @JvmStatic
  external fun historyAdd(
    history: ByteBuffer,
    hostMs: Double,
    deviceMs: Double,
    leftDeg: Double,
    rightDeg: Double
  ): Double

  @JvmStatic
  external fun historyValueAt(history: ByteBuffer, tMs: Double, side: Int): Double

  @JvmStatic
  external fun historyLatest(history: ByteBuffer): Double

  @JvmStatic
  external fun pairerInit(pairer: ByteBuffer, maxWaitMs: Double)

  @JvmStatic
  external fun pairerPush(pairer: ByteBuffer, tMs: Double, side: Int, cameraDeg: Double)

  @JvmStatic
  external fun pair(
    pairer: ByteBuffer,
    history: ByteBuffer,
    window: ByteBuffer,
    nowMs: Double,
    out: ByteBuffer
  ): Int

  @JvmStatic
  external fun windowInit(window: ByteBuffer, windowMs: Double)

  @JvmStatic
  external fun windowAdd(window: ByteBuffer, tMs: Double, encoderDeg: Double, cameraDeg: Double)

  @JvmStatic
  external fun windowStats(window: ByteBuffer, out: ByteBuffer): Double

  @JvmStatic
  external fun agreement(encoder: ByteBuffer, camera: ByteBuffer, count: Int, out: ByteBuffer)

  @JvmStatic
  external fun cameraInit(camera: ByteBuffer)

  @JvmStatic
  external fun cameraSmoothing(
    camera: ByteBuffer,
    kneeCutoffHz: Double,
    ankleCutoffHz: Double,
    sampleHz: Double
  )

  @JvmStatic
  external fun cameraReset(camera: ByteBuffer)

  @JvmStatic
  external fun cameraFrame(
    camera: ByteBuffer,
    pairer: ByteBuffer,
    input: ByteBuffer,
    out: ByteBuffer
  )

  @JvmStatic
  external fun commandBuild(letter: Int, a: Double, b: Double, out: ByteBuffer, capacity: Int): Int

  @JvmStatic
  external fun commandParse(text: ByteBuffer, length: Int, out: ByteBuffer): Int

  @JvmStatic
  external fun csvRows(rows: ByteBuffer, count: Int, out: ByteBuffer, capacity: Int): Int
}
