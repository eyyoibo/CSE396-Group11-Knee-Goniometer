package expo.modules.kneegoniometer

import expo.modules.kotlin.modules.Module
import expo.modules.kotlin.modules.ModuleDefinition
import expo.modules.kotlin.typedarray.Float64Array
import expo.modules.kotlin.typedarray.Uint8Array

/**
 * Gives JavaScript the functions of LibKg. They are synchronous and work directly on the memory
 * of the JavaScript arrays; src/LibKg.ts describes them.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */
class KneeGoniometerModule : Module() {
  override fun definition() = ModuleDefinition {
    Name("KneeGoniometer")

    Function("stateSize") { kind: Int ->
      LibKg.stateSize(kind)
    }

    Function("streamInit") { stream: Float64Array ->
      LibKg.streamInit(stream.toDirectBuffer())
    }

    Function("streamResync") { stream: Float64Array ->
      LibKg.streamResync(stream.toDirectBuffer())
    }

    Function("feed") {
        stream: Float64Array,
        link: Float64Array,
        history: Float64Array,
        data: Uint8Array,
        length: Int,
        nowMs: Double,
        out: Float64Array ->
      LibKg.feed(
        stream.toDirectBuffer(),
        link.toDirectBuffer(),
        history.toDirectBuffer(),
        data.toDirectBuffer(),
        length,
        nowMs,
        out.toDirectBuffer()
      )
    }

    Function("streamCounters") { stream: Float64Array, out: Float64Array ->
      LibKg.streamCounters(stream.toDirectBuffer(), out.toDirectBuffer())
    }

    Function("encodePacket") { values: Float64Array, out: Uint8Array ->
      LibKg.encodePacket(values.toDirectBuffer(), out.toDirectBuffer())
    }

    Function("linkInit") { link: Float64Array, rateWindowMs: Double, spacingWindow: Int ->
      LibKg.linkInit(link.toDirectBuffer(), rateWindowMs, spacingWindow)
    }

    Function("linkUpdate") { link: Float64Array, seq: Double, deviceMs: Double, hostMs: Double ->
      LibKg.linkUpdate(link.toDirectBuffer(), seq, deviceMs, hostMs)
    }

    Function("linkSnapshot") { link: Float64Array, nowMs: Double, out: Float64Array ->
      LibKg.linkSnapshot(link.toDirectBuffer(), nowMs, out.toDirectBuffer())
    }

    Function("historyInit") {
        history: Float64Array,
        keepMs: Double,
        offsetWindow: Int,
        maxGapMs: Double ->
      LibKg.historyInit(history.toDirectBuffer(), keepMs, offsetWindow, maxGapMs)
    }

    Function("historyAdd") {
        history: Float64Array,
        hostMs: Double,
        deviceMs: Double,
        leftDeg: Double,
        rightDeg: Double ->
      LibKg.historyAdd(history.toDirectBuffer(), hostMs, deviceMs, leftDeg, rightDeg)
    }

    Function("historyValueAt") { history: Float64Array, tMs: Double, side: Int ->
      LibKg.historyValueAt(history.toDirectBuffer(), tMs, side)
    }

    Function("historyLatest") { history: Float64Array ->
      LibKg.historyLatest(history.toDirectBuffer())
    }

    Function("pairerInit") { pairer: Float64Array, maxWaitMs: Double ->
      LibKg.pairerInit(pairer.toDirectBuffer(), maxWaitMs)
    }

    Function("pairerPush") { pairer: Float64Array, tMs: Double, side: Int, cameraDeg: Double ->
      LibKg.pairerPush(pairer.toDirectBuffer(), tMs, side, cameraDeg)
    }

    Function("pair") {
        pairer: Float64Array,
        history: Float64Array,
        window: Float64Array,
        nowMs: Double,
        out: Float64Array ->
      LibKg.pair(
        pairer.toDirectBuffer(),
        history.toDirectBuffer(),
        window.toDirectBuffer(),
        nowMs,
        out.toDirectBuffer()
      )
    }

    Function("windowInit") { window: Float64Array, windowMs: Double ->
      LibKg.windowInit(window.toDirectBuffer(), windowMs)
    }

    Function("windowAdd") {
        window: Float64Array,
        tMs: Double,
        encoderDeg: Double,
        cameraDeg: Double ->
      LibKg.windowAdd(window.toDirectBuffer(), tMs, encoderDeg, cameraDeg)
    }

    Function("windowStats") { window: Float64Array, out: Float64Array ->
      LibKg.windowStats(window.toDirectBuffer(), out.toDirectBuffer())
    }

    Function("agreement") {
        encoder: Float64Array,
        camera: Float64Array,
        count: Int,
        out: Float64Array ->
      LibKg.agreement(
        encoder.toDirectBuffer(),
        camera.toDirectBuffer(),
        count,
        out.toDirectBuffer()
      )
    }

    Function("cameraInit") { camera: Float64Array ->
      LibKg.cameraInit(camera.toDirectBuffer())
    }

    Function("cameraSmoothing") {
        camera: Float64Array,
        kneeCutoffHz: Double,
        ankleCutoffHz: Double,
        sampleHz: Double ->
      LibKg.cameraSmoothing(camera.toDirectBuffer(), kneeCutoffHz, ankleCutoffHz, sampleHz)
    }

    Function("cameraReset") { camera: Float64Array ->
      LibKg.cameraReset(camera.toDirectBuffer())
    }

    Function("cameraFrame") {
        camera: Float64Array,
        pairer: Float64Array,
        input: Float64Array,
        out: Float64Array ->
      LibKg.cameraFrame(
        camera.toDirectBuffer(),
        pairer.toDirectBuffer(),
        input.toDirectBuffer(),
        out.toDirectBuffer()
      )
    }

    Function("commandBuild") { letter: Int, a: Double, b: Double, out: Uint8Array, capacity: Int ->
      LibKg.commandBuild(letter, a, b, out.toDirectBuffer(), capacity)
    }

    Function("commandParse") { text: Uint8Array, length: Int, out: Float64Array ->
      LibKg.commandParse(text.toDirectBuffer(), length, out.toDirectBuffer())
    }

    Function("csvRows") { rows: Float64Array, count: Int, out: Uint8Array, capacity: Int ->
      LibKg.csvRows(rows.toDirectBuffer(), count, out.toDirectBuffer(), capacity)
    }

    Function("logInit") { log: Float64Array ->
      LibKg.logInit(log.toDirectBuffer())
    }

    Function("logRequest") {
        log: Float64Array,
        letter: Int,
        a: Double,
        b: Double,
        first: Int,
        total: Int ->
      LibKg.logRequest(log.toDirectBuffer(), letter, a, b, first, total)
    }

    Function("logPoll") {
        log: Float64Array,
        nowMs: Double,
        line: Uint8Array,
        capacity: Int,
        event: Float64Array ->
      LibKg.logPoll(
        log.toDirectBuffer(),
        nowMs,
        line.toDirectBuffer(),
        capacity,
        event.toDirectBuffer()
      )
    }

    Function("logFeed") {
        log: Float64Array,
        data: Uint8Array,
        from: Int,
        length: Int,
        nowMs: Double,
        event: Float64Array,
        image: Uint8Array ->
      LibKg.logFeed(
        log.toDirectBuffer(),
        data.toDirectBuffer(),
        from,
        length,
        nowMs,
        event.toDirectBuffer(),
        image.toDirectBuffer()
      )
    }

    Function("logCrc") { data: Uint8Array, length: Int ->
      LibKg.logCrc(data.toDirectBuffer(), length)
    }

    Function("logChecksum") { checksum: Double, index: Int, length: Int, crc: Double ->
      LibKg.logChecksum(checksum, index, length, crc)
    }

    Function("logDecode") { image: Uint8Array, length: Int, out: Float64Array ->
      LibKg.logDecode(image.toDirectBuffer(), length, out.toDirectBuffer())
    }

    Function("boardInit") { board: Float64Array, keep: Int ->
      LibKg.boardInit(board.toDirectBuffer(), keep)
    }

    Function("boardSettings") {
        board: Float64Array,
        leftOffset: Int,
        rightOffset: Int,
        leftDirection: Int,
        rightDirection: Int,
        ratio: Double,
        clamp: Int ->
      LibKg.boardSettings(
        board.toDirectBuffer(),
        leftOffset,
        rightOffset,
        leftDirection,
        rightDirection,
        ratio,
        clamp
      )
    }

    Function("boardCommand") {
        board: Float64Array,
        line: Uint8Array,
        length: Int,
        uptimeMs: Double,
        random: Double ->
      LibKg.boardCommand(board.toDirectBuffer(), line.toDirectBuffer(), length, uptimeMs, random)
    }

    Function("boardSample") {
        board: Float64Array,
        uptimeMs: Double,
        leftCount: Int,
        rightCount: Int ->
      LibKg.boardSample(board.toDirectBuffer(), uptimeMs, leftCount, rightCount)
    }

    Function("boardPoll") { board: Float64Array, uptimeMs: Double, frame: Uint8Array ->
      LibKg.boardPoll(board.toDirectBuffer(), uptimeMs, frame.toDirectBuffer())
    }

    Function("boardDisconnect") { board: Float64Array ->
      LibKg.boardDisconnect(board.toDirectBuffer())
    }
  }
}
