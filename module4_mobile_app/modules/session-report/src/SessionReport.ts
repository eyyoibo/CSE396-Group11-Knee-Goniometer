/**
 * @file SessionReport.ts
 * @brief What the Android module and the WebAssembly build have in common.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

/** kg_report_kind_t */
export const ReportKind = { text: 0, workbook: 1 } as const;
type Kind = (typeof ReportKind)[keyof typeof ReportKind];

/**
 * Makes the file from the text of a recording (CSV). The header stands above the
 * results: "# Title" starts a section, "Label<TAB>Value" is a line of it.
 */
export type CreateReport = (kind: Kind, csv: string, header: string) => Promise<Uint8Array>;
