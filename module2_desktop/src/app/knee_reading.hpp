/**
 * @file knee_reading.hpp
 * @brief The angle of one knee as a large number, with the range it has reached
 * since the last reset.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_APP_KNEE_READING_HPP
#define KG_DESKTOP_APP_KNEE_READING_HPP

#include <QColor>
#include <QString>
#include <QWidget>

class QLabel;

class KneeReading : public QWidget {
    Q_OBJECT

public:
    /** @param color The colour of this knee in the charts and the figure. */
    KneeReading(const QString &name, const QColor &color, QWidget *parent = nullptr);

    /** @param angle Degrees, NaN = no reading. */
    void setReading(double angle);
    void clearReading();
    void resetRange();

private:
    void showRange();

    QLabel *angleText_;
    QLabel *rangeText_;
    double lowest_;
    double highest_;
};

#endif // KG_DESKTOP_APP_KNEE_READING_HPP
