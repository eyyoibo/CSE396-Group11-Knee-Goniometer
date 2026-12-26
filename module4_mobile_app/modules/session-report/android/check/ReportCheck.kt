package expo.modules.sessionreport

/**
 * Makes both reports on a computer, without Android; see JniCheck.kt of the other module.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */
private const val COLUMNS = "timestamp_ms,seq,left_count,right_count,left_angle,right_angle," +
  "camera_side,camera_angle,camera_ankle,visibility,valid_flag\n"

fun main() {
  val rows = (0 until 100).joinToString("") {
    "${1000 + 20 * it},$it,0,0,$it.5,$it.25,left,${it + 1}.5,,0.900,1\n"
  }
  val csv = (COLUMNS + rows).toByteArray()
  val header = "# Session\nName\tIşıl\n".toByteArray()

  val text = String(KgReport.create(0, csv, header), Charsets.UTF_8)
  check("Işıl" in text && "RMSE" in text) { "text report" }
  val workbook = KgReport.create(1, csv, header)
  check(workbook.size > 10000 && workbook[0] == 'P'.code.toByte()) { "workbook" }

  val error = runCatching { KgReport.create(0, "nonsense".toByteArray(), header) }
  check(error.exceptionOrNull() is IllegalStateException) { "a damaged recording" }
  println("Reports through JNI: OK (${text.length} characters, ${workbook.size} bytes)")
}
