/**
 * @file movement_text.hpp
 * @brief The sentences for scores, advice and results of a recording.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_MOVEMENT_MOVEMENT_TEXT_HPP
#define KG_DESKTOP_MOVEMENT_MOVEMENT_TEXT_HPP

#include <QString>

#include "kg/movement.h"

namespace movement_text {

/** 0 .. 100 of the library as points out of 10, "8.4". */
QString score(double score);

/** One sentence that says what to do. */
QString advice(const kg_advice_t &advice);

/** What the camera said about the body. */
QString match(kg_match_t match, const kg_movement_t &movement);

QString partName(kg_score_part_t part, kg_movement_kind_t kind);

QString kindName(kg_movement_kind_t kind);

/** Duration, depth, range and where it comes from, one per line. */
QString facts(const kg_movement_t &movement);

/** Why there is no template, and what to do. */
QString problem(kg_build_result_t result, const kg_build_report_t &report);

} // namespace movement_text

#endif // KG_DESKTOP_MOVEMENT_MOVEMENT_TEXT_HPP
