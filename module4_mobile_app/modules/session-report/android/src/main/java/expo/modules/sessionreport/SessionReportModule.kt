package expo.modules.sessionreport

import expo.modules.kotlin.modules.Module
import expo.modules.kotlin.modules.ModuleDefinition

/**
 * Makes the text report and the Excel workbook, not on the thread of the screen.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */
class SessionReportModule : Module() {
  override fun definition() = ModuleDefinition {
    Name("SessionReport")

    AsyncFunction("create") { kind: Int, csv: String, header: String ->
      KgReport.create(kind, csv.toByteArray(), header.toByteArray())
    }
  }
}
