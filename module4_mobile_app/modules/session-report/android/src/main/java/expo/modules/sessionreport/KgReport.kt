package expo.modules.sessionreport

/**
 * kg_report_from_csv() of core/report, connected by session_report_jni.c.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */
internal object KgReport {
  init {
    System.loadLibrary("kgreport")
  }

  /** UTF-8 in, the bytes of the file out; throws an IllegalStateException with the reason. */
  @JvmStatic
  external fun create(kind: Int, csv: ByteArray, header: ByteArray): ByteArray
}
