/**
 * @file window_check.hpp
 * @brief What the tests of the windows share: a main window without hardware,
 * waiting, finding controls, and the check of a layout.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_TESTS_WINDOW_CHECK_HPP
#define KG_TESTS_WINDOW_CHECK_HPP

#include <QAbstractButton>
#include <QElapsedTimer>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QTemporaryDir>
#include <QtTest/QTest>
#include <functional>

#include "app/knee_reading.hpp"
#include "app/main_window.hpp"
#include "kg_test.h"

inline MainWindow::Environment environment(const QTemporaryDir &folder)
{
    MainWindow::Environment e;
    e.dataFolder = folder.path();
    e.characterFile = QStringLiteral(KG_DESKTOP_ASSETS "/character.kgm");
    e.openCamera = [](const kg_vision::PoseStreamOptions &) {
        return std::unique_ptr<kg_vision::PoseStream>();
    };
    return e;
}

inline bool waitFor(const std::function<bool()> &done, int milliseconds = 5000)
{
    QElapsedTimer clock;
    clock.start();
    while (!done() && clock.elapsed() < milliseconds) {
        QTest::qWait(20);
    }
    return done();
}

inline QPushButton *buttonWith(const QWidget &window, const QString &text)
{
    for (QPushButton *b : window.findChildren<QPushButton *>()) {
        if (b->text().contains(text)) {
            return b;
        }
    }
    return nullptr;
}

inline bool shows(const QWidget &window, const QString &text)
{
    for (const QLabel *label : window.findChildren<QLabel *>()) {
        if (label->isVisible() && label->text().contains(text)) {
            return true;
        }
    }
    return false;
}

/** For looking at the windows: set KG_TEST_PICTURES to a folder. */
inline void savePicture(QWidget &window, const QString &name)
{
    const QString folder = qEnvironmentVariable("KG_TEST_PICTURES");
    if (!folder.isEmpty()) {
        CHECK(window.grab().save(folder + '/' + name));
    }
}

/** Every visible control lies inside the window and shows its whole text. */
inline void checkLayout(const QWidget &window, QSize size)
{
    if (window.width() > size.width() || window.height() > size.height()) {
        printf("%dx%d: the window needs %dx%d\n", size.width(), size.height(),
                window.width(), window.height());
    }
    CHECK(window.width() <= size.width());
    CHECK(window.height() <= size.height());
    for (const QWidget *w : window.findChildren<QWidget *>()) {
        const bool button = qobject_cast<const QAbstractButton *>(w) != nullptr;
        if (!w->isVisible() || (!button && qobject_cast<const KneeReading *>(w) == nullptr)) {
            continue;
        }
        const bool scrolled = [&] {
            for (const QWidget *p = w->parentWidget(); p != nullptr; p = p->parentWidget()) {
                if (qobject_cast<const QScrollArea *>(p) != nullptr) {
                    return true;
                }
            }
            return false;
        }();
        const QRect area(w->mapTo(&window, QPoint()), w->size());
        const bool inside = scrolled || window.rect().contains(area);
        const bool whole = w->width() >= w->minimumSizeHint().width();
        if (!inside || !whole) {
            const auto *b = qobject_cast<const QAbstractButton *>(w);
            printf("%dx%d: %s '%s' is cut off\n", size.width(), size.height(),
                    w->metaObject()->className(), b ? qPrintable(b->text()) : "");
        }
        CHECK(inside);
        CHECK(whole);
    }
}

#endif // KG_TESTS_WINDOW_CHECK_HPP
