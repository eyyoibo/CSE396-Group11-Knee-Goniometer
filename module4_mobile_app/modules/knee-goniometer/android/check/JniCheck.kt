package expo.modules.kneegoniometer

import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.cos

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
  val states = (0..10).map { bytes(LibKg.stateSize(it)) }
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
  val (log, board) = states.drop(6).take(2)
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
      if (event.at(0).toInt() == end) return // the end of a transfer is noticed here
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

  // Figures: a synthetic person in front of the camera, then the drawing
  val body = states[8]
  val person = bytes(231 * 8)
  LibKg.person(70.0, 70.0, 1, 0, 4.0 / 3, person)
  val seen = bytes(238 * 8)
  listOf(3.0, 4.0 / 3, Double.NaN, Double.NaN, 0.0, 1.0, 0.0)
    .forEachIndexed { i, v -> seen.putDouble(i * 8, v) }
  for (i in 0..<231) seen.putDouble((7 + i) * 8, person.at(i))
  LibKg.bodyInit(body)
  LibKg.bodySitting(body, 0)
  for (i in 0..90) {
    LibKg.bodyUpdate(body, START_MS + 33 * i, seen, out)
    LibKg.figureUpdate(body, START_MS + 33 * i, seen)
  }
  near("tracking", out.at(14), 1.0)
  check(abs(out.at(18) - 70) < 1) { "camera knee ${out.at(18)}" }
  val view = doubles(360.0, 400.0, 30.0, 60.0, 26.0, 40.0, 50.0, 70.0, 70.0, Double.NaN, Double.NaN)
  LibKg.figureLayout(body, view, out)
  near("ground", out.at(6), 320.0)
  near("written angle", out.at(107 + 20), 70.0)
  near("dragged knee", LibKg.flexionDragged(0.0, 0.0, 0.0, 10.0, -10.0, 10.0, 1), 90.0)
  LibKg.bodyReset(body)

  // Movements: the example goes through a file, is changed, tried and built again
  val movement = states[9]
  val scorer = states[10]
  val file = bytes(24577)
  LibKg.movementExample(movement)
  val fileLength = LibKg.movementWrite(movement, file, 24577)
  check(LibKg.movementRead(movement, file, fileLength) == 0) { "movement file" }
  LibKg.movementSetVersion(movement, 4)
  LibKg.movementInfo(movement, out)
  near("version", out.at(6), 4.0)
  val texts = bytes(12).put("Squat\u0000Slow\u0000".toByteArray())
  check(LibKg.movementSetText(movement, texts, 11) == 0) { "movement text" }
  check(LibKg.movementText(movement, 1, out, 200) == 5 && out.text(5) == "Squat") { "name" }
  LibKg.movementCurve(movement, out)
  val deepest = out.at(50 * 4)
  LibKg.movementPose(movement, 0.5, out)
  near("knee of the pose", out.at(4), deepest)
  val count = 11 * 30
  val recording = bytes(count * 22 * 8)
  for (i in 0..<count) {
    val t = i / 30.0 - 1
    val knee = if (t > 0 && t < 9) 40 * (1 - cos(2 * PI * t / 3)) else 0.0
    recording.putDouble(i * 22 * 8, START_MS + i * 1000 / 30.0)
    for (place in listOf(1, 2, 12, 13)) recording.putDouble((i * 22 + place) * 8, knee)
  }
  val id = "0f8fad5b-d9cb-469f-a165-70867728950e\u0000Test\u0000\u0000".toByteArray()
  val built = LibKg.movementBuild(
    movement, bytes(LibKg.movementWorkSize(count).toInt()), recording, count,
    doubles(1.8e9, -1.0, -1.0, 0.0, 0.0), bytes(id.size).put(id), id.size, out
  )
  check(built == 0 && out.at(0) == 3.0) { "build $built" }
  check(LibKg.scorerInit(scorer, movement) == 0) { "scorer" }
  var events = 0
  for (i in 0..<count) {
    recording.position(i * 22 * 8)
    val sample = recording.slice().order(ByteOrder.nativeOrder())
    events = events or LibKg.scorerPush(scorer, sample, out)
  }
  events = events or LibKg.scorerFinish(scorer, out)
  check(events == 1 + 2 + 4 + 16) { "events $events" }
  LibKg.scorerResult(scorer, 1, out)
  check(out.at(0) in 50.0..60.0) { "score ${out.at(0)}" }

  // A whole session: the row from above as a file
  val session = ("timestamp_ms,seq,left_count,right_count,left_angle,right_angle,camera_side," +
    "camera_angle,camera_ankle,visibility,valid_flag\n20,1,5,-5,12.500,0.250,left,13.000,1,0.9,1\n")
    .toByteArray()
  val rows = bytes(11 * 8)
  check(LibKg.csvRead(bytes(session.size).put(session), session.size, rows, 1) == 1) { "rows" }
  LibKg.sessionSummary(rows, 1, bytes(13 * 8), out)
  near("rows", out.at(0), 1.0)
  near("camera difference", out.at(19 + 1), 0.5)

  // The zero: still for a second, then the command, then both knees read 0
  val zeroing = bytes(LibKg.stateSize(11))
  LibKg.zeroingStart(zeroing, START_MS)
  check(LibKg.zeroingPacket(zeroing, START_MS, 100, 50, 15.0, 7.5) == 1) { "zero waits" }
  check(LibKg.zeroingPacket(zeroing, START_MS + 1000, 100, 50, 15.0, 7.5) == 2) { "zero is sent" }
  check(LibKg.zeroingTick(zeroing, START_MS + 1100) == 3) { "zero is checked" }
  check(LibKg.zeroingPacket(zeroing, START_MS + 1200, 0, 0, 0.0, 0.0) == 4) { "zero is set" }

  // A buffer that is too small is an exception, not a crash
  val refused = runCatching { LibKg.streamCounters(stream, bytes(8)) }.exceptionOrNull()
  check(refused is IllegalArgumentException) { "small buffer: $refused" }

  println("All JNI functions of libkgmobile work.")
}
