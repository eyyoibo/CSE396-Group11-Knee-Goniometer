/**
 * @file knee_gauge.hpp
 * @brief The angle of one knee, drawn like the instrument it replaces: a
 * goniometer with one fixed arm (thigh), one moving arm (shank) and a scale.
 *
 * The coloured band on the scale is the range the knee has reached since the
 * last reset.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_APP_KNEE_GAUGE_HPP
#define KG_DESKTOP_APP_KNEE_GAUGE_HPP

#include <QColor>
#include <QString>
#include <QWidget>

class KneeGauge : public QWidget {
    Q_OBJECT

public:
    KneeGauge(const QString &name, const QColor &color, QWidget *parent = nullptr);

    /** @param angle Degrees, NaN = no reading. */
    void setReading(double angle, qint64 counts);
    void clearReading();
    void resetRange();

    double lowest() const { return lowest_; }
    double highest() const { return highest_; }

    QSize sizeHint() const override { return {230, 150}; }
    QSize minimumSizeHint() const override { return {190, 118}; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString name_;
    QColor color_;
    double angle_;
    double lowest_;
    double highest_;
    QString counts_;
};

#endif // KG_DESKTOP_APP_KNEE_GAUGE_HPP
