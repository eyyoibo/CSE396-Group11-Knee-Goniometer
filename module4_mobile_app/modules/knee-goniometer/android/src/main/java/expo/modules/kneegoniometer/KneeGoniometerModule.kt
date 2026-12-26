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

    Function("zeroingStart") { zeroing: Float64Array, nowMs: Double ->
      LibKg.zeroingStart(zeroing.toDirectBuffer(), nowMs)
    }

    Function("zeroingPacket") {
        zeroing: Float64Array,
        nowMs: Double,
        leftCount: Int,
        rightCount: Int,
        leftDeg: Double,
        rightDeg: Double ->
      LibKg.zeroingPacket(zeroing.toDirectBuffer(), nowMs, leftCount, rightCount, leftDeg, rightDeg)
    }

    Function("zeroingTick") { zeroing: Float64Array, nowMs: Double ->
      LibKg.zeroingTick(zeroing.toDirectBuffer(), nowMs)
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

    Function("bodyInit") { body: Float64Array ->
      LibKg.bodyInit(body.toDirectBuffer())
    }

    Function("bodyReset") { body: Float64Array ->
      LibKg.bodyReset(body.toDirectBuffer())
    }

    Function("bodySitting") { body: Float64Array, sitting: Int ->
      LibKg.bodySitting(body.toDirectBuffer(), sitting)
    }

    Function("bodyUpdate") {
        body: Float64Array,
        nowMs: Double,
        input: Float64Array,
        out: Float64Array ->
      LibKg.bodyUpdate(body.toDirectBuffer(), nowMs, input.toDirectBuffer(), out.toDirectBuffer())
    }

    Function("figureUpdate") { body: Float64Array, nowMs: Double, input: Float64Array ->
      LibKg.figureUpdate(body.toDirectBuffer(), nowMs, input.toDirectBuffer())
    }

    Function("figureLayout") { body: Float64Array, view: Float64Array, out: Float64Array ->
      LibKg.figureLayout(body.toDirectBuffer(), view.toDirectBuffer(), out.toDirectBuffer())
    }

    Function("flexionDragged") {
        hipX: Double,
        hipY: Double,
        kneeX: Double,
        kneeY: Double,
        x: Double,
        y: Double,
        sign: Int ->
      LibKg.flexionDragged(hipX, hipY, kneeX, kneeY, x, y, sign)
    }

    Function("person") {
        leftDeg: Double,
        rightDeg: Double,
        nearSide: Int,
        sitting: Int,
        aspect: Double,
        out: Float64Array ->
      LibKg.person(leftDeg, rightDeg, nearSide, sitting, aspect, out.toDirectBuffer())
    }

    Function("movementExample") { movement: Float64Array ->
      LibKg.movementExample(movement.toDirectBuffer())
    }

    Function("movementRead") { movement: Float64Array, text: Uint8Array, length: Int ->
      LibKg.movementRead(movement.toDirectBuffer(), text.toDirectBuffer(), length)
    }

    Function("movementWrite") { movement: Float64Array, out: Uint8Array, capacity: Int ->
      LibKg.movementWrite(movement.toDirectBuffer(), out.toDirectBuffer(), capacity)
    }

    Function("movementInfo") { movement: Float64Array, out: Float64Array ->
      LibKg.movementInfo(movement.toDirectBuffer(), out.toDirectBuffer())
    }

    Function("movementText") { movement: Float64Array, which: Int, out: Uint8Array, capacity: Int ->
      LibKg.movementText(movement.toDirectBuffer(), which, out.toDirectBuffer(), capacity)
    }

    Function("movementSetText") { movement: Float64Array, text: Uint8Array, length: Int ->
      LibKg.movementSetText(movement.toDirectBuffer(), text.toDirectBuffer(), length)
    }

    Function("movementSetVersion") { movement: Float64Array, version: Int ->
      LibKg.movementSetVersion(movement.toDirectBuffer(), version)
    }

    Function("movementPose") { movement: Float64Array, fraction: Double, out: Float64Array ->
      LibKg.movementPose(movement.toDirectBuffer(), fraction, out.toDirectBuffer())
    }

    Function("movementCurve") { movement: Float64Array, out: Float64Array ->
      LibKg.movementCurve(movement.toDirectBuffer(), out.toDirectBuffer())
    }

    Function("movementWorkSize") { count: Int ->
      LibKg.movementWorkSize(count)
    }

    Function("movementBuild") {
        movement: Float64Array,
        work: Uint8Array,
        samples: Float64Array,
        count: Int,
        options: Float64Array,
        text: Uint8Array,
        textLength: Int,
        out: Float64Array ->
      LibKg.movementBuild(
        movement.toDirectBuffer(),
        work.toDirectBuffer(),
        samples.toDirectBuffer(),
        count,
        options.toDirectBuffer(),
        text.toDirectBuffer(),
        textLength,
        out.toDirectBuffer()
      )
    }

    Function("scorerInit") { scorer: Float64Array, movement: Float64Array ->
      LibKg.scorerInit(scorer.toDirectBuffer(), movement.toDirectBuffer())
    }

    Function("scorerPush") { scorer: Float64Array, sample: Float64Array, live: Float64Array ->
      LibKg.scorerPush(scorer.toDirectBuffer(), sample.toDirectBuffer(), live.toDirectBuffer())
    }

    Function("scorerFinish") { scorer: Float64Array, live: Float64Array ->
      LibKg.scorerFinish(scorer.toDirectBuffer(), live.toDirectBuffer())
    }

    Function("scorerResult") { scorer: Float64Array, total: Int, out: Float64Array ->
      LibKg.scorerResult(scorer.toDirectBuffer(), total, out.toDirectBuffer())
    }

    Function("csvRead") { text: Uint8Array, length: Int, rows: Float64Array, capacity: Int ->
      LibKg.csvRead(text.toDirectBuffer(), length, rows.toDirectBuffer(), capacity)
    }

    Function("sessionSummary") {
        rows: Float64Array,
        count: Int,
        work: Float64Array,
        out: Float64Array ->
      LibKg.sessionSummary(
        rows.toDirectBuffer(),
        count,
        work.toDirectBuffer(),
        out.toDirectBuffer()
      )
    }
  }
}
