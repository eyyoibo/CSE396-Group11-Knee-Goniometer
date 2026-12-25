/**
 * @file theme.hpp
 * @brief Colours and widget styles of the whole program.
 *
 * Blue, orange and pink belong to the left knee, the right knee and the camera
 * and are never used for anything else. Green, yellow and red are states and
 * always come with a text.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_APP_THEME_HPP
#define KG_DESKTOP_APP_THEME_HPP

#include <QApplication>
#include <QColor>
#include <QLabel>

namespace theme {

inline const QColor stage{0x16, 0x1B, 0x20};  ///< Behind figure, picture and charts
inline const QColor panel{0x1F, 0x26, 0x2C};  ///< Behind controls
inline const QColor raised{0x2B, 0x34, 0x3B}; ///< Buttons, fields
inline const QColor line{0x3A, 0x45, 0x4D};
inline const QColor text{0xE6, 0xEA, 0xED};
inline const QColor muted{0x9A, 0xA7, 0xB0};
inline const QColor good{0x5F, 0xBF, 0x82};
inline const QColor warning{0xE3, 0xBE, 0x4F};
inline const QColor bad{0xE0, 0x6A, 0x62};

/** Style, palette and style sheet of the program. */
void apply(QApplication &app);

/** Text colour of a label; an invalid colour gives the normal one back. */
void setTextColor(QLabel *label, const QColor &color);

} // namespace theme

#endif // KG_DESKTOP_APP_THEME_HPP
