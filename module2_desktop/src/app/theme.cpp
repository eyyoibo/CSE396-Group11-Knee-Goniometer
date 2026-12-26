/**
 * @file theme.cpp
 * @brief See theme.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "app/theme.hpp"

#include <QFont>
#include <QPalette>
#include <QStyleFactory>

namespace theme {
namespace {

const char kStyleSheet[] = R"(
QToolTip { background: #2B343B; color: #E6EAED; border: 1px solid #3A454D; padding: 4px; }
QWidget#header, QWidget#commandBar { background: #1F262C; }
QWidget#drawer { background: #1F262C; border-left: 1px solid #3A454D; }
QFrame#notice { background: #2B343B; border-top: 1px solid #E3BE4F; }
QLabel[role="heading"] { font-weight: 600; }
QLabel[role="muted"] { color: #9AA7B0; }
QPushButton, QToolButton, QComboBox, QLineEdit, QSpinBox, QDoubleSpinBox, QDateEdit,
QPlainTextEdit { background: #2B343B; border: 1px solid #3A454D; border-radius: 4px; }
QPushButton, QToolButton { padding: 5px 12px; }
QComboBox, QLineEdit, QSpinBox, QDoubleSpinBox { padding: 4px 6px; min-height: 18px; }
QAbstractSpinBox::up-button, QAbstractSpinBox::down-button { width: 18px; }
QPushButton:hover, QToolButton:hover { background: #354048; }
QPushButton:pressed, QToolButton:pressed { background: #232B31; }
QPushButton:disabled, QToolButton:disabled, QComboBox:disabled, QLineEdit:disabled,
QSpinBox:disabled, QDoubleSpinBox:disabled { color: #6C7880; background: #232B31; }
QPushButton:focus, QToolButton:focus, QComboBox:focus, QLineEdit:focus, QSpinBox:focus,
QDoubleSpinBox:focus, QPlainTextEdit:focus, QCheckBox:focus { border: 1px solid #E6EAED; }
QCheckBox::indicator:unchecked, QRadioButton::indicator:unchecked {
    width: 13px; height: 13px; border: 1px solid #9AA7B0; background: #161B20; }
QCheckBox::indicator:unchecked { border-radius: 3px; }
QRadioButton::indicator:unchecked { border-radius: 7px; }
QCheckBox::indicator:unchecked:disabled { border-color: #3A454D; }
QPushButton:default, QPushButton[role="primary"] { background: #E6EAED; color: #161B20; }
QPushButton[role="primary"]:hover { background: #FFFFFF; }
QPushButton[role="primary"]:disabled { background: #232B31; color: #6C7880; }
QPushButton[role="record"]:checked { background: #A83A34; border-color: #E06A62; }
QToolButton:checked, QPushButton[role="segment"]:checked { background: #E6EAED; color: #161B20; }
QPushButton[role="segment"] { padding: 3px 14px; }
QPushButton[segment="left"] { border-top-right-radius: 0; border-bottom-right-radius: 0; }
QPushButton[segment="right"] { border-top-left-radius: 0; border-bottom-left-radius: 0;
                               border-left: none; }
QTabWidget::pane { border: none; }
QTabBar::tab { background: transparent; color: #9AA7B0; padding: 5px 12px;
               border-bottom: 2px solid transparent; }
QTabBar::tab:selected { color: #E6EAED; border-bottom: 2px solid #E6EAED; }
QTabBar::tab:hover { color: #E6EAED; }
QHeaderView::section { background: #1F262C; border: none; border-bottom: 1px solid #3A454D;
                       padding: 5px; }
QTableView, QTableWidget, QListWidget { background: #161B20; border: 1px solid #3A454D;
                                        gridline-color: #2B343B; }
QStatusBar { background: #1F262C; }
QStatusBar::item { border: none; }
QScrollArea { border: none; background: transparent; }
)";

} // namespace

void apply(QApplication &app)
{
    app.setStyle(QStyleFactory::create("Fusion"));

    // The others have the same widths, for computers without Arial (Linux).
    QFont font = app.font();
    font.setFamilies({QStringLiteral("Arial"), QStringLiteral("Liberation Sans"),
                      QStringLiteral("Helvetica")});
    app.setFont(font);

    QPalette palette;
    palette.setColor(QPalette::Window, panel);
    palette.setColor(QPalette::WindowText, text);
    palette.setColor(QPalette::Base, stage);
    palette.setColor(QPalette::AlternateBase, panel);
    palette.setColor(QPalette::Text, text);
    palette.setColor(QPalette::PlaceholderText, muted);
    palette.setColor(QPalette::Button, raised);
    palette.setColor(QPalette::ButtonText, text);
    palette.setColor(QPalette::Highlight, QColor(0x4A, 0x5A, 0x65));
    palette.setColor(QPalette::HighlightedText, text);
    palette.setColor(QPalette::ToolTipBase, raised);
    palette.setColor(QPalette::ToolTipText, text);
    app.setPalette(palette);
    app.setStyleSheet(kStyleSheet);
}

void setTextColor(QLabel *label, const QColor &color)
{
    // Setting an unchanged style 30 times a second would cost a layout each time.
    const QString style = color.isValid() ? QStringLiteral("color: %1").arg(color.name()) : QString();

    if (label->styleSheet() != style) {
        label->setStyleSheet(style);
    }
}

} // namespace theme
