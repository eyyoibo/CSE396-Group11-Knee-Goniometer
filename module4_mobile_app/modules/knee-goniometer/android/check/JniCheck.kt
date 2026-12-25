package expo.modules.kneegoniometer

import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.abs

/**
 * Calls every function of LibKg.kt on a computer, without Android.
 *
 * A wrong name or argument type in kg_mobile_jni.c only shows at the first call. The app's
 * tests cannot see it, because they run the C code as WebAssembly. mobile-apk.yml compiles
 * and runs this file; it is not part of the app.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */
private const val START_MS = 1.8e12

private fun bytes(size: Int): ByteBuffer =
  ByteBuffer.allocateDirect(size).order(ByteOrder.nativeOrder())

private fun doubles(vararg values: Double): ByteBuffer {
  val buffer = bytes(values.size * 8)
  values.forEachIndexed { i, value -> buffer.putDouble(i * 8, value) }
  return buffer
}

private fun ByteBuffer.at(index: Int): Double = getDouble(index * 8)

private fun ByteBuffer.text(length: Int): String =
  String(ByteArray(length) { get(it) }, Charsets.UTF_8)

private fun near(name: String, value: Double, expected: Double) =
  check(abs(value - expected) < 1e-6) { "$name is $value, not $expected" }

fun main() {
  val states = (0..7).map { bytes(LibKg.stateSize(it)) }
  val (stream, link, history, pairer, window) = states
  val camera = states[5]
  val out = bytes(8192)

  // Packets: encode, feed, counters, link health, history
  LibKg.streamInit(stream)
  LibKg.streamResync(stream)
  LibKg.linkInit(link, 2000.0, 100)
  LibKg.historyInit(history, 5000.0, 100, 500.0)
  val packet = bytes(28)
  LibKg.encodePacket(doubles(7.0, 1000.0, 11.0, -12.0, 45.5, 30.25), packet)
  check(packet.get(0) == 0xAA.toByte() && packet.get(1) == 0x55.toByte()) { "packet header" }
  check(LibKg.feed(stream, link, history, packet, 28, START_MS, out) == 1) { "feed" }
  near("bytes used", out.at(0), 28.0)
  near("sequence number", out.at(1), 7.0)
  near("right count", out.at(4), -12.0)
  near("left angle", out.at(5), 45.5)
  LibKg.streamCounters(stream, out)
  near("valid packets", out.at(0), 1.0)
  LibKg.linkUpdate(link, 9.0, 1040.0, START_MS + 40)
  LibKg.linkSnapshot(link, START_MS + 40, out)
  near("received", out.at(1), 2.0)
  near("lost", out.at(2), 1.0)
  near("history time", LibKg.historyAdd(history, START_MS + 40, 1040.0, 47.5, 30.0), START_MS + 40)
  near("latest", LibKg.historyLatest(history), START_MS + 40)
  near("angle between two packets", LibKg.historyValueAt(history, START_MS + 20, 0), 46.5)

  // Camera: one frame with the left knee at a right angle, then a queued sample
  LibKg.pairerInit(pairer, 500.0)
  LibKg.windowInit(window, 5000.0)
  LibKg.cameraInit(camera)
  LibKg.cameraSmoothing(camera, 5.0, 5.0, 30.0)
  LibKg.cameraReset(camera)
  val frame = bytes((5 + 4 * 33) * 8)
  listOf(100.0, 100.0, 0.0, START_MS + 20, 1.0).forEachIndexed { i, v -> frame.putDouble(i * 8, v) }
  mapOf(23 to (0.5 to 0.2), 25 to (0.5 to 0.5), 27 to (0.8 to 0.5), 29 to (0.8 to 0.55), 31 to (0.8 to 0.7))
    .forEach { (index, point) ->
      val base = (5 + 4 * index) * 8
      frame.putDouble(base, point.first)
      frame.putDouble(base + 8, point.second)
      frame.putDouble(base + 24, 1.0)
    }
  LibKg.cameraFrame(camera, pairer, frame, out)
  near("knee angle", out.at(2), 90.0)
  LibKg.pairerPush(pairer, START_MS + 20, 0, 50.0)
  check(LibKg.pair(pairer, history, window, START_MS + 40, out) == 2) { "pairs" }
  near("pair time", out.at(0), START_MS + 20)
  near("paired encoder", out.at(2), 46.5)
  near("paired camera", out.at(3), 90.0)
  LibKg.windowAdd(window, START_MS + 30, 40.0, 41.0)
  near("valid share", LibKg.windowStats(window, out), 1.0)
  near("window size", out.at(0), 3.0)
  LibKg.agreement(doubles(10.0, 20.0), doubles(12.0, 24.0), 2, out)
  near("mean error", out.at(1), 3.0)

  // Commands and CSV
  val length = LibKg.commandBuild('R'.code, 50.0, 0.0, out, 32)
  check(out.text(length).trim() == "R50") { "command" }
  val line = bytes(3).put("R50".toByteArray())
  check(LibKg.commandParse(line, 3, out) == 0) { "command status" }
  near("command value", out.at(1), 50.0)
  val row = doubles(20.0, 1.0, 5.0, -5.0, 12.5, 0.25, 0.0, 13.0, 1.0, 0.9, 1.0)
  val written = LibKg.csvRows(row, 1, out, 8192)
  check(out.text(written).startsWith("20,1,5,-5,12.500,0.250,left,13.000")) { out.text(written) }

  // Recordings on the board: the simulated one records, the client lists, fetches and deletes
  val (log, board) = states.drop(6)
  LibKg.boardInit(board, 0)
  LibKg.boardSettings(board, 0, 0, 1, -1, 1.0, 0)
  LibKg.logInit(log)
  val wire = bytes(64)
  val sent = bytes(559)
  val image = bytes(4092)
  val event = bytes(15 * 8)
  // Carries out a request; gives the last value of the event that ends it.
  fun talk(end: Int, onEvent: (Int) -> Unit = {}) {
    var done = false
    for (i in 1..500) {
      val now = START_MS + 20 * i
      val size = LibKg.logPoll(log, now, wire, 33, event)
      if (size > 0) check(LibKg.boardCommand(board, wire, size - 1, 1000.0, 5.0) == 1) { "line" }
      val length = LibKg.boardPoll(board, 1000.0, sent)
      var at = 0
      while (at < length && !done) {
        at += LibKg.logFeed(log, sent, at, length, now, event, image)
        onEvent(event.at(0).toInt())
        done = event.at(0).toInt() == end
      }
      if (done) return
    }
    error("no event $end")
  }
  check(LibKg.logRequest(log, 'B'.code, 0.0, 0.0, 0, 0) == 1) { "request" }
  talk(6)
  for (i in 1..100) check(LibKg.boardSample(board, 1000.0 + 20 * i, 10 * i, 5) == 1) { "sample" }
  LibKg.logRequest(log, 'E'.code, 0.0, 0.0, 0, 0)
  talk(6)
  var nonce = 0.0
  LibKg.logRequest(log, 'L'.code, 0.0, 0.0, 0, 0)
  talk(3) { if (it == 2) nonce = event.at(5 + 1) }
  near("nonce", nonce, 5.0)
  LibKg.logRequest(log, 'Q'.code, 1.0, nonce, 0, 1)
  var imageLength = 0
  talk(5) { if (it == 4) imageLength = event.at(5 + 1).toInt() }
  val samples = bytes(1360 * 6 * 8)
  check(LibKg.logDecode(image, imageLength, samples) == 100) { "samples" }
  near("last left angle", samples.at(99 * 6 + 4), 1000 * 0.018f.toDouble())
  val checksum = LibKg.logChecksum(0.0, 0, imageLength, LibKg.logCrc(image, imageLength))
  LibKg.logRequest(log, 'X'.code, 1.0, checksum, 0, 0)
  talk(6)
  near("deleted", event.at(2), 0.0)
  LibKg.boardDisconnect(board)

  // A buffer that is too small is an exception, not a crash
  val refused = runCatching { LibKg.streamCounters(stream, bytes(8)) }.exceptionOrNull()
  check(refused is IllegalArgumentException) { "small buffer: $refused" }

  println("All JNI functions of libkgmobile work.")
}
