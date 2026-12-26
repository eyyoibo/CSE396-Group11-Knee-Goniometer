/**
 * @file panels.cpp
 * @brief See panels.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "app/panels.hpp"

#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "app/measurement.hpp"
#include "app/theme.hpp"

namespace {

constexpr int kSimulated = AppSettings::kSimulated;
constexpr int kNoCamera = AppSettings::kNoCamera;
constexpr int kListedWithoutScan = 4; // indices offered while nothing was found
constexpr double kStaleSeconds = 0.5;

const QChar kDegree(0x00B0);
const QChar kNoValue(0x2013);

QString number(quint64 value)
{
    return QLocale::c().toString(value);
}

void set(QLabel *label, const QString &text, const QColor &color = {})
{
    label->setText(text);
    theme::setTextColor(label, color);
}

QLabel *heading(const QString &text)
{
    auto *label = new QLabel(text);
    label->setProperty("role", "heading");
    return label;
}

QPushButton *button(const QString &text, const QString &tip)
{
    auto *b = new QPushButton(text);
    b->setToolTip(tip);
    return b;
}

/** Room for several lines from the start, so that nothing below it jumps. */
QLabel *textBlock(int lines)
{
    auto *label = new QLabel;
    label->setWordWrap(true);
    label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    label->setMinimumHeight(lines * label->fontMetrics().lineSpacing() + 2);
    label->setMinimumWidth(1);
    label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return label;
}

} // namespace

QString degreeText(double value, bool sign)
{
    if (!std::isfinite(value)) {
        return kNoValue;
    }
    const QString text = QString::number(value, 'f', 1) + kDegree;
    return sign && value >= 0 ? QLatin1Char('+') + text : text;
}

ValueList::ValueList(QWidget *parent) : QWidget(parent)
{
    auto *form = new QFormLayout(this);
    form->setContentsMargins(0, 0, 0, 0);
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(4);
}

QLabel *ValueList::add(const QString &name, const QString &tip)
{
    auto *label = new QLabel(name);
    auto *value = new QLabel(kNoValue);

    label->setProperty("role", "muted");
    label->setToolTip(tip);
    value->setToolTip(tip);
    value->setMinimumWidth(1);
    value->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    static_cast<QFormLayout *>(layout())->addRow(label, value);
    return value;
}

/* ------------------------------------------------------------------ camera */

CameraPanel::CameraPanel(const AppSettings &settings, QWidget *parent)
    : QWidget(parent), source_(new QComboBox), second_(new QComboBox),
      wantedSecond_(settings.secondCamera),
      scan_(button(tr("Search again"), tr("Looks for cameras; takes a few seconds"))),
      leg_(new QComboBox), smoothing_(new QComboBox), status_(textBlock(4))
{
    source_->setToolTip(tr("Only cameras that delivered a picture are listed. Search again after\n"
                           "plugging one in, or when another program was using it."));
    source_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    source_->setMinimumContentsLength(14);
    second_->setObjectName("secondSource");
    second_->setToolTip(tr("A camera on the other side of the person. It always measures the leg\n"
                           "that the first camera does not measure, so both knees are compared.\n"
                           "Plug the two cameras into different USB ports of the computer."));
    second_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    second_->setMinimumContentsLength(14);
    leg_->addItem(tr("Automatic (nearer leg)"), int(kg_vision::SideMode::Auto));
    leg_->addItem(tr("Left"), int(kg_vision::SideMode::Left));
    leg_->addItem(tr("Right"), int(kg_vision::SideMode::Right));
    leg_->setCurrentIndex(leg_->findData(int(settings.leg)));
    leg_->setToolTip(tr("The leg whose knee is measured by the camera.\n"
                        "A second camera always measures the other one."));
    for (Smoothing s : {Smoothing::Off, Smoothing::Light, Smoothing::Medium, Smoothing::Strong}) {
        smoothing_->addItem(smoothingName(s), int(s));
    }
    smoothing_->setCurrentIndex(smoothing_->findData(int(settings.smoothing)));
    smoothing_->setToolTip(tr("Smoothing of the shown camera angle. Stronger is steadier but later.\n"
                              "The raw angle is always kept."));

    auto *form = new QFormLayout;
    form->setRowWrapPolicy(QFormLayout::WrapAllRows);
    form->addRow(tr("Source"), source_);
    form->addRow(tr("Second source"), second_);
    form->addRow(scan_);
    form->addRow(tr("Leg"), leg_);
    form->addRow(tr("Smoothing"), smoothing_);
    auto *guide = button(tr("Camera guide"), tr("Where to put the camera and what it must see"));
    auto *more = button(tr("Camera settings..."),
                        tr("Delay, exposure, rotation and the Windows interface"));

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(heading(tr("Camera")));
    layout->addLayout(form);
    layout->addWidget(status_);
    layout->addWidget(guide);
    layout->addWidget(more);
    layout->addStretch(1);

    connect(scan_, &QPushButton::clicked, this, &CameraPanel::scanRequested);
    connect(source_, &QComboBox::currentIndexChanged, this, &CameraPanel::fillSecond);
    connect(second_, &QComboBox::currentIndexChanged, this, [this] {
        wantedSecond_ = second_->currentData().toInt();
        emit secondSourceChanged();
    });
    connect(leg_, &QComboBox::currentIndexChanged, this, &CameraPanel::legChanged);
    connect(smoothing_, &QComboBox::currentIndexChanged, this, &CameraPanel::smoothingChanged);
    connect(guide, &QPushButton::clicked, this, &CameraPanel::guideRequested);
    connect(more, &QPushButton::clicked, this, &CameraPanel::moreSettings);
    setCameras({});
}

std::optional<int> CameraPanel::source() const
{
    const int index = source_->currentData().toInt();
    return index == kSimulated ? std::nullopt : std::optional<int>(index);
}

QString CameraPanel::sourceName() const
{
    return source_->currentText();
}

std::optional<std::optional<int>> CameraPanel::secondSource() const
{
    const int index = second_->currentData().toInt();

    if (index == kNoCamera) {
        return std::nullopt;
    }
    return index == kSimulated ? std::optional<int>() : std::optional<int>(index);
}

QString CameraPanel::secondSourceName() const
{
    return secondSource() ? second_->currentText() : QString();
}

/** The same choice as above, but not the camera that is chosen there. */
void CameraPanel::fillSecond()
{
    {
        const QSignalBlocker block(second_);
        const int taken = source_->currentData().toInt();

        second_->clear();
        second_->addItem(tr("None"), kNoCamera);
        for (int i = 0; i < source_->count(); i++) {
            const int index = source_->itemData(i).toInt();
            if (index != taken || index == kSimulated) {
                second_->addItem(source_->itemText(i), index);
            }
        }
        second_->setCurrentIndex(std::max(0, second_->findData(wantedSecond_)));
    }
    emit secondSourceChanged();
}

void CameraPanel::setSecondLocked(bool locked)
{
    secondLocked_ = locked;
    updateButtons();
}

void CameraPanel::setCameras(const std::vector<kg_vision::CameraInfo> &cameras)
{
    const QVariant before = source_->currentData();
    const QSignalBlocker block(source_); // the second list is filled once, at the end

    searched_ = searched_ || scanning_;
    source_->clear();
    for (const kg_vision::CameraInfo &camera : cameras) {
        source_->addItem(QString::fromStdString(camera.label), camera.index);
    }
    if (cameras.empty()) {
        for (int index = 0; index < kListedWithoutScan; index++) {
            source_->addItem((searched_ ? tr("Camera %1 (not found)") : tr("Camera %1")).arg(index),
                             index);
        }
    }
    source_->addItem(tr("Simulated camera"), kSimulated);
    const int again = source_->findData(before);
    source_->setCurrentIndex(again < 0 ? 0 : again);
    fillSecond();
}

void CameraPanel::selectSimulated()
{
    wantedSecond_ = kNoCamera;
    source_->setCurrentIndex(source_->findData(kSimulated));
    fillSecond();
}

void CameraPanel::setScanning(bool scanning)
{
    scanning_ = scanning;
    updateButtons();
}

void CameraPanel::setRunning(bool running)
{
    running_ = running;
    updateButtons();
}

void CameraPanel::updateButtons()
{
    scan_->setEnabled(!scanning_ && !running_);
    scan_->setText(scanning_ ? tr("Searching...") : tr("Search again"));
    source_->setEnabled(!running_);
    second_->setEnabled(!running_ && !secondLocked_);
}

void CameraPanel::setStatus(const QString &text)
{
    status_->setText(text);
}

kg_vision::SideMode CameraPanel::leg() const
{
    return kg_vision::SideMode(leg_->currentData().toInt());
}

Smoothing CameraPanel::smoothing() const
{
    return Smoothing(smoothing_->currentData().toInt());
}

/* ------------------------------------------------------------------ device */

DevicePanel::DevicePanel(QWidget *parent) : QWidget(parent)
{
    auto *values = new ValueList;
    rate_ = values->add(tr("Packet rate"), tr("Packets per second"));
    received_ = values->add(tr("Received"), tr("Valid packets since the last reset"));
    lost_ = values->add(tr("Lost"), tr("Missing sequence numbers"));
    crc_ = values->add(tr("CRC errors"), tr("Damaged packets that were left out"));
    discarded_ = values->add(tr("Skipped bytes"), tr("Bytes skipped to find the next packet"));
    restarts_ = values->add(tr("Restarts"), tr("How often the board started again"));
    spacing_ = values->add(tr("Spacing"), tr("Time between two packets on the board: mean / largest"));
    age_ = values->add(tr("Last packet"), tr("Time since the last valid packet"));
    seq_ = values->add(tr("Number"), tr("Sequence number of the last packet"));

    auto *reset = button(tr("Reset counters"), tr("Counts from zero again; the stream goes on"));
    auto *more = button(tr("Device settings..."), tr("Packet rate, filter, brace ratio, directions"));
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(heading(tr("Link to the board")));
    layout->addWidget(values);
    layout->addWidget(reset);
    layout->addWidget(more);
    layout->addStretch(1);
    connect(reset, &QPushButton::clicked, this, &DevicePanel::resetRequested);
    connect(more, &QPushButton::clicked, this, &DevicePanel::moreSettings);
}

void DevicePanel::show(const kg_link_snapshot_t &s, const DeviceLink *link, bool streaming,
                       std::optional<quint32> lastSeq, int targetHz)
{
    const quint64 crc = link != nullptr ? link->crcErrors() : 0;
    const quint64 skipped = link != nullptr ? link->bytesDiscarded() : 0;
    const double share = s.rate_hz / std::max(targetHz, 1);

    set(rate_, tr("%1 of %2 Hz").arg(s.rate_hz, 0, 'f', 1).arg(targetHz),
        !streaming       ? QColor()
        : share >= 0.94 ? theme::good
        : share >= 0.8  ? theme::warning
                        : theme::bad);
    set(received_, number(s.received));
    set(lost_, tr("%1 (%2 %)").arg(number(s.lost)).arg(s.loss_percent, 0, 'f', 2),
        s.lost == 0 ? QColor() : s.loss_percent < 1 ? theme::warning : theme::bad);
    set(crc_, number(crc), crc == 0 ? QColor() : theme::warning);
    set(discarded_, number(skipped));
    set(restarts_, number(s.restarts), s.restarts == 0 ? QColor() : theme::bad);
    if (std::isfinite(s.spacing_mean_ms)) {
        set(spacing_, tr("%1 / %2 ms").arg(s.spacing_mean_ms, 0, 'f', 1).arg(s.spacing_max_ms, 0, 'f', 0),
            s.spacing_max_ms > 2000.0 / std::max(targetHz, 1) ? theme::warning : QColor());
    } else {
        set(spacing_, kNoValue);
    }
    if (std::isfinite(s.age_s)) {
        set(age_, tr("%1 s ago").arg(s.age_s, 0, 'f', 1),
            streaming && s.age_s > Measurement::patience(kStaleSeconds, targetHz) ? theme::bad : QColor());
    } else {
        set(age_, kNoValue);
    }
    set(seq_, lastSeq ? number(*lastSeq) : QString(kNoValue));
}

/* ---------------------------------------------------------------- analysis */

AnalysisPanel::AnalysisPanel(QWidget *parent) : QWidget(parent), exportStatus_(textBlock(3))
{
    auto *recent = new ValueList;
    bias_ = recent->add(tr("Bias"), tr("Mean of camera minus encoder"));
    valid_ = recent->add(tr("Valid pairs"), tr("Pictures in which both angles were available"));
    ankle_ = recent->add(tr("Ankle"), tr("From the camera: + toes up, - toes down"));
    auto *session = new ValueList;
    pairs_ = session->add(tr("Pairs"), tr("Camera angles compared with the encoder"));
    limits_ = session->add(tr("Limits"),
                           tr("95 % limits of agreement: most differences lie between them"));
    peak_ = session->add(tr("At the deepest point"),
                         tr("Camera minus encoder at the largest encoder angle"));

    auto *reset = button(tr("Reset comparison"), tr("Starts the comparison from zero"));
    auto *save = button(tr("Save Bland-Altman plot"),
                        tr("Writes the plot of this comparison as a PNG picture"));
    auto *more = button(tr("Comparison settings..."), tr("Camera delay, raw or smoothed angle"));
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(heading(tr("Last 5 seconds")));
    layout->addWidget(recent);
    layout->addSpacing(8);
    layout->addWidget(heading(tr("Since the last reset")));
    layout->addWidget(session);
    layout->addWidget(reset);
    layout->addWidget(save);
    layout->addWidget(exportStatus_);
    layout->addWidget(more);
    layout->addStretch(1);
    connect(reset, &QPushButton::clicked, this, &AnalysisPanel::resetRequested);
    connect(save, &QPushButton::clicked, this, &AnalysisPanel::exportRequested);
    connect(more, &QPushButton::clicked, this, &AnalysisPanel::moreSettings);
}

void AnalysisPanel::showWindow(const QString &bias, std::size_t valid, double validShare,
                               std::size_t pairs, const QString &ankle)
{
    bias_->setText(bias);
    valid_->setText(valid > 0 ? tr("%1 (%2 %)").arg(valid).arg(100 * validShare, 0, 'f', 0)
                              : QString(kNoValue));
    ankle_->setText(ankle);
    pairs_->setText(number(pairs));
}

void AnalysisPanel::showSession(const kg_agreement_t &s)
{
    limits_->setText(s.n > 1 ? tr("%1 to %2").arg(degreeText(s.lower_loa, true),
                                                   degreeText(s.upper_loa, true))
                             : QString(kNoValue));
    peak_->setText(std::isfinite(s.peak_flexion)
                       ? tr("%1 at %2").arg(degreeText(s.peak_discrepancy, true),
                                            degreeText(s.peak_flexion))
                       : QString(kNoValue));
}

void AnalysisPanel::setExportStatus(const QString &text)
{
    exportStatus_->setText(text);
}
