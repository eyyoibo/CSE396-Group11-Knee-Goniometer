/**
 * @file settings_dialog.cpp
 * @brief See settings_dialog.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "app/settings_dialog.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

#include "app/theme.hpp"
#include "kg/commands.h"

namespace {

void select(QComboBox *combo, const QVariant &data)
{
    const int index = combo->findData(data);
    combo->setCurrentIndex(index < 0 ? 0 : index);
}

} // namespace

SettingsDialog::SettingsDialog(const AppSettings &settings, bool connected, bool cameraOn,
                               Page page, QWidget *parent)
    : QDialog(parent), start_(settings)
{
    setWindowTitle(tr("Settings"));

    auto *tabs = new QTabWidget;
    tabs->addTab(buildDevicePage(connected), tr("Device"));
    tabs->addTab(buildCameraPage(cameraOn), tr("Camera"));
    tabs->addTab(buildViewPage(), tr("View"));
    tabs->setCurrentIndex(page);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto *save = buttons->addButton(tr("Save settings"), QDialogButtonBox::AcceptRole);
    save->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(tabs, 1);
    layout->addWidget(buttons);
    setMinimumWidth(430);
}

QWidget *SettingsDialog::buildDevicePage(bool connected)
{
    auto *page = new QWidget;
    auto *form = new QFormLayout(page);

    startAfterConnecting_ = new QCheckBox(tr("Start the stream after connecting"));
    startAfterConnecting_->setChecked(start_.startAfterConnecting);
    startAfterConnecting_->setToolTip(tr("Sends S as soon as the board answers"));

    rate_ = new QSpinBox;
    rate_->setRange(KG_RATE_MIN_HZ, KG_RATE_MAX_HZ);
    rate_->setSuffix(tr(" Hz"));
    rate_->setValue(start_.device.rateHz);
    rate_->setToolTip(tr("Packets per second. 50 Hz is the default; lower it if the Bluetooth\n"
                         "link cannot keep up."));
    filter_ = new QSpinBox;
    filter_->setRange(KG_FILTER_MIN_NS, KG_FILTER_MAX_NS);
    filter_->setSingleStep(100);
    filter_->setSuffix(tr(" ns"));
    filter_->setValue(start_.device.filterNs);
    filter_->setToolTip(tr("Pulses shorter than this are ignored by the counter (contact bounce,\n"
                           "noise). 0 turns it off. Press Zero afterwards: a change can move the\n"
                           "raw count."));
    ratio_ = new QDoubleSpinBox;
    ratio_->setRange(KG_RATIO_MIN, KG_RATIO_MAX);
    ratio_->setSingleStep(0.1);
    ratio_->setDecimals(2);
    ratio_->setLocale(QLocale::c());
    ratio_->setValue(start_.device.ratio);
    ratio_->setToolTip(tr("Knee angle per angle of the encoder: 1.0 for a brace with one hinge,\n"
                          "2.0 for a brace with two geared hinges."));
    leftDirection_ = new QComboBox;
    rightDirection_ = new QComboBox;
    for (QComboBox *combo : {leftDirection_, rightDirection_}) {
        combo->addItem(tr("Normal"), 1);
        combo->addItem(tr("Reversed"), -1);
        combo->setToolTip(tr("The encoders are mounted as mirror images, so one of them usually\n"
                             "counts down when the knee bends. Reverse that one."));
    }
    select(leftDirection_, start_.device.leftDirection);
    select(rightDirection_, start_.device.rightDirection);
    clamp_ = new QCheckBox(tr("Limit angles to 0 to 180 degrees"));
    clamp_->setChecked(start_.device.clamp);
    clamp_->setToolTip(tr("Normally off: small negative angles show that the zero has drifted or\n"
                          "that the knee is stretched beyond straight."));

    apply_ = new QPushButton(tr("Apply to device"));
    apply_->setAutoDefault(false);
    apply_->setEnabled(connected);
    apply_->setToolTip(tr("Sends these values to the board. It forgets them when it is switched\n"
                         "off; they are sent again with the next connection."));
    deviceStatus_ = new QLabel(connected ? QString() : tr("Not connected."));
    deviceStatus_->setWordWrap(true);
    deviceStatus_->setMinimumHeight(2 * deviceStatus_->fontMetrics().lineSpacing());
    deviceStatus_->setAlignment(Qt::AlignLeft | Qt::AlignTop);

    form->addRow(startAfterConnecting_);
    form->addRow(tr("Packet rate"), rate_);
    form->addRow(tr("Glitch filter"), filter_);
    form->addRow(tr("Brace ratio"), ratio_);
    form->addRow(tr("Left encoder"), leftDirection_);
    form->addRow(tr("Right encoder"), rightDirection_);
    form->addRow(clamp_);
    form->addRow(apply_);
    form->addRow(deviceStatus_);
    connect(apply_, &QPushButton::clicked, this, [this] { emit applyToDevice(deviceSettings()); });
    return page;
}

QWidget *SettingsDialog::buildCameraPage(bool cameraOn)
{
    auto *page = new QWidget;
    auto *form = new QFormLayout(page);

    latency_ = new QSpinBox;
    latency_->setRange(0, 300);
    latency_->setSingleStep(10);
    latency_->setSuffix(tr(" ms"));
    latency_->setValue(start_.latencyMs);
    latency_->setToolTip(tr("How much later the camera is than the encoder. Raise it during a\n"
                            "movement until the RMSE is lowest."));
    exposure_ = new QComboBox;
    exposure_->addItem(tr("Lock after settling"), true);
    exposure_->addItem(tr("Automatic"), false);
    select(exposure_, start_.lockControls);
    exposure_->setToolTip(tr("Lock: exposure, white balance and focus settle for 1.5 s and are then\n"
                             "held, so the brightness does not change while you move."));
    backend_ = new QComboBox;
    backend_->addItem(tr("Automatic"), QStringLiteral("auto"));
    backend_->addItem(tr("Media Foundation"), QStringLiteral("msmf"));
    backend_->addItem(tr("DirectShow"), QStringLiteral("dshow"));
    select(backend_, start_.backend);
    backend_->setToolTip(tr("How Windows opens the camera. Change it if the picture stays black or\n"
                            "the camera does not start."));
    rotation_ = new QComboBox;
    rotation_->addItem(tr("None"), 0);
    rotation_->addItem(tr("Upside down (180 degrees)"), 180);
    rotation_->addItem(tr("90 degrees clockwise"), 90);
    rotation_->addItem(tr("90 degrees counter-clockwise"), 270);
    select(rotation_, start_.rotation);
    rotation_->setToolTip(tr("Turns the picture if the camera is mounted another way round"));
    metric_ = new QComboBox;
    metric_->addItem(tr("Raw camera angle"), false);
    metric_->addItem(tr("Smoothed camera angle"), true);
    select(metric_, start_.compareSmoothed);
    metric_->setToolTip(tr("Which camera angle is compared with the encoder. Raw is the true\n"
                           "accuracy. Smoothed has less noise but is late: raise the delay by\n"
                           "about 100 ms."));

    form->addRow(tr("Delay"), latency_);
    form->addRow(tr("Compare"), metric_);
    form->addRow(tr("Exposure"), exposure_);
    form->addRow(tr("Windows interface"), backend_);
    form->addRow(tr("Rotate picture"), rotation_);
    auto *note = new QLabel(cameraOn ? tr("Exposure, interface and rotation change when the camera "
                                          "is started again.")
                                     : QString());
    note->setProperty("role", "muted");
    note->setWordWrap(true);
    form->addRow(note);
    return page;
}

QWidget *SettingsDialog::buildViewPage()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);

    encoderKnees_ = new QCheckBox(tr("Bend the figure's knees by the encoders"));
    encoderKnees_->setChecked(start_.kneesFromEncoders);
    encoderKnees_->setToolTip(tr("On: the knees show the encoder angles and the camera's leg is drawn\n"
                                 "dashed. Off: the whole figure follows the camera."));
    picture_ = new QCheckBox(tr("Show the camera picture"));
    picture_->setChecked(start_.showPicture);
    picture_->setToolTip(tr("Hide it to make the figure larger. The camera keeps measuring."));
    layout->addWidget(encoderKnees_);
    layout->addWidget(picture_);
    layout->addStretch(1);
    return page;
}

DeviceSettings SettingsDialog::deviceSettings() const
{
    DeviceSettings d = start_.device;

    d.rateHz = rate_->value();
    d.filterNs = filter_->value();
    d.ratio = ratio_->value();
    d.leftDirection = leftDirection_->currentData().toInt();
    d.rightDirection = rightDirection_->currentData().toInt();
    d.clamp = clamp_->isChecked();
    return d;
}

AppSettings SettingsDialog::settings() const
{
    AppSettings s = start_;

    s.startAfterConnecting = startAfterConnecting_->isChecked();
    s.device = deviceSettings();
    s.latencyMs = latency_->value();
    s.lockControls = exposure_->currentData().toBool();
    s.backend = backend_->currentData().toString();
    s.rotation = rotation_->currentData().toInt();
    s.compareSmoothed = metric_->currentData().toBool();
    s.kneesFromEncoders = encoderKnees_->isChecked();
    s.showPicture = picture_->isChecked();
    return s;
}

void SettingsDialog::lockDevice(const QString &reason)
{
    for (QWidget *w : std::initializer_list<QWidget *>{rate_, filter_, ratio_, leftDirection_,
                                                       rightDirection_, clamp_, apply_}) {
        w->setEnabled(false);
        w->setToolTip(reason);
    }
    theme::setTextColor(deviceStatus_, {});
    deviceStatus_->setText(reason);
}

void SettingsDialog::setDeviceStatus(const QString &text, bool failed)
{
    theme::setTextColor(deviceStatus_, failed ? theme::bad : theme::good);
    deviceStatus_->setText(text);
}
