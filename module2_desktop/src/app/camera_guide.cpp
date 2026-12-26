/**
 * @file camera_guide.cpp
 * @brief See camera_guide.hpp.
 *
 * The distances and the numbers about what must be in the picture were measured
 * with the baseline recordings (module3_vision/README.md, "Camera placement").
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "app/camera_guide.hpp"

#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

#include "app/theme.hpp"
#include "plot/chart_painter.hpp"

namespace {

/** Side view of the room, to scale: 3.6 m wide, 2 m high. */
class RoomDrawing : public QWidget {
public:
    explicit RoomDrawing(QWidget *parent = nullptr) : QWidget(parent)
    {
        setMinimumSize(460, 250);
        setAccessibleName(QObject::tr("Drawing: the camera stands 2.5 to 3 metres beside the "
                                      "person at hip height"));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), theme::stage);

        const double metre = std::min((width() - 60) / 3.7, (height() - 66) / 1.95);
        const QPointF floor((width() - 3.4 * metre) / 2, height() - 46.0);
        const auto at = [&](double x, double y) {
            return QPointF(floor.x() + x * metre, floor.y() - y * metre);
        };
        const double person = 3.0;

        // What the camera sees.
        QPainterPath view;
        view.moveTo(at(0.22, 0.95));
        view.lineTo(at(person + 0.35, 1.98));
        view.lineTo(at(person + 0.35, -0.08));
        view.closeSubpath();
        QColor beam = chart_colors::camera;
        beam.setAlphaF(0.13f);
        p.fillPath(view, beam);

        p.setPen(QPen(theme::line, 2));
        p.drawLine(at(-0.3, 0), at(3.6, 0));

        // The camera on its tripod.
        p.setPen(QPen(theme::muted, 3, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(at(0.1, 0.88), at(0.1, 0.35));
        p.drawLine(at(0.1, 0.35), at(-0.08, 0));
        p.drawLine(at(0.1, 0.35), at(0.28, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(chart_colors::camera);
        p.drawRoundedRect(QRectF(at(0.0, 1.02), at(0.18, 0.88)), 3, 3);
        p.drawRect(QRectF(at(0.18, 0.99), at(0.23, 0.91)));

        // The person, seen by the camera from the side, so here from the front.
        const auto limb = [&](QPointF a, QPointF b, const QColor &color, double w) {
            p.setPen(QPen(color, w * metre, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(a, b);
        };
        limb(at(person - 0.17, 1.38), at(person - 0.25, 0.85), theme::muted, 0.07);
        limb(at(person + 0.17, 1.38), at(person + 0.25, 0.85), theme::muted, 0.07);
        limb(at(person, 1.32), at(person, 1.0), theme::muted, 0.27);
        limb(at(person - 0.09, 0.9), at(person - 0.10, 0.06), chart_colors::left, 0.10);
        limb(at(person + 0.09, 0.9), at(person + 0.10, 0.06), theme::line, 0.10);
        p.setPen(Qt::NoPen);
        p.setBrush(theme::muted);
        p.drawEllipse(at(person, 1.63), 0.10 * metre, 0.12 * metre);

        // Measures.
        const auto arrow = [&](QPointF a, QPointF b) {
            const QLineF line(a, b);
            p.setPen(QPen(theme::text, 1.4));
            p.drawLine(line);
            for (const QLineF &end : {line, QLineF(b, a)}) {
                QLineF head(end.p1(), end.p2());
                head.setLength(7);
                for (double turn : {28.0, -28.0}) {
                    QLineF side = head;
                    side.setAngle(head.angle() + turn);
                    p.drawLine(side);
                }
            }
        };
        const double below = 15.0 / metre;
        arrow(at(0.1, -below), at(person, -below));
        p.drawText(QRectF(at(0.1, -below), QSizeF((person - 0.1) * metre, 24)), Qt::AlignCenter,
                   QObject::tr("2.5 to 3 m"));
        arrow(at(0.5, 0.02), at(0.5, 0.95));
        p.drawText(QRectF(at(0.55, 0.62), QSizeF(1.3 * metre, 34)),
                   Qt::AlignLeft | Qt::AlignVCenter, QObject::tr("hip height"));
    }
};

QLabel *paragraph(const QString &text, bool muted = false)
{
    auto *label = new QLabel(text);
    label->setWordWrap(true);
    label->setTextFormat(Qt::RichText);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    if (muted) {
        label->setProperty("role", "muted");
    }
    return label;
}

} // namespace

CameraGuide::CameraGuide(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Camera guide"));
    resize(620, 580); // fits on 1366 x 768 at 125 %

    auto *placing = new QWidget;
    auto *steps = new QVBoxLayout(placing);
    steps->addWidget(new RoomDrawing, 1);
    steps->addWidget(paragraph(tr(
        "<ol style='margin-left:-18px'>"
        "<li>Put the camera <b>2.5 to 3 m</b> beside the person, at about hip height, level.</li>"
        "<li>The person stands with one side to the camera. The leg nearer to the camera is "
        "measured.</li>"
        "<li>Head to feet must be in the picture, at least shoulders to feet. With the legs alone "
        "the person was found in only 8 of 90 pictures.</li>"
        "<li>Leave room above the head and in front of the knees for the whole movement.</li>"
        "<li>Light the person, not the camera. A dim room lowers 30 pictures per second to 10 to "
        "15.</li>"
        "<li>Nobody else in the picture; the knee is bare or in tight clothes.</li>"
        "<li>A <b>second camera</b> goes to the other side in the same way and measures the other "
        "leg.</li>"
        "</ol>")));
    steps->addWidget(paragraph(tr("Turning away from the side view makes the angle wrong: at 30 "
                                  "degrees, a knee bent by 45 degrees is measured as about 41. The figure can "
                                  "be shown from the front all the same: switch Side | Front."),
                               true));

    // TODO(issues 56, 68-73): show the result here once the cameras are calibrated.
    auto *calibration = new QWidget;
    auto *parts = new QVBoxLayout(calibration);
    const auto heading = [parts](const QString &text) {
        auto *label = new QLabel(text);
        label->setProperty("role", "heading");
        parts->addWidget(label);
    };
    heading(tr("Encoders: set the zero"));
    parts->addWidget(paragraph(tr(
        "<ol style='margin-left:-18px'>"
        "<li>Put on the brace; the encoder lies on the axis of the knee.</li>"
        "<li>Stand with both knees straight and press <b>Zero (Z)</b>.</li>"
        "<li>Stand still. The program waits until both knees have not moved for one second, "
        "sets the zero and checks that both read 0 degrees.</li>"
        "</ol>")));
    parts->addWidget(paragraph(
        tr("Do this again after every connection, when the brace has slipped, and when the "
           "filter, the ratio or a direction was changed. The main window shows when the zero "
           "was set."),
        true));
    parts->addSpacing(10);
    heading(tr("Camera: nothing to set"));
    parts->addWidget(paragraph(
        tr("One camera measures the angle in its picture, so what counts is that it stands "
           "exactly beside the person: see Placing the camera. With two cameras each one measures "
           "the leg on its side, so they need not know about each other. The program does not "
           "calibrate them."),
        true));
    parts->addStretch(1);

    auto *tabs = new QTabWidget;
    tabs->addTab(placing, tr("Placing the camera"));
    tabs->addTab(calibration, tr("Calibration"));
    auto *close = new QPushButton(tr("Close"));
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(tabs, 1);
    layout->addWidget(close, 0, Qt::AlignRight);
}
