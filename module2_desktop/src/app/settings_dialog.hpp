/**
 * @file settings_dialog.hpp
 * @brief The choices that are made once per computer, brace or camera.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_APP_SETTINGS_DIALOG_HPP
#define KG_DESKTOP_APP_SETTINGS_DIALOG_HPP

#include <QDialog>

#include "app/app_settings.hpp"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QSpinBox;

class SettingsDialog : public QDialog {
    Q_OBJECT

public:
    enum Page { DevicePage, CameraPage, ViewPage };

    SettingsDialog(const AppSettings &settings, bool connected, bool cameraOn, Page page,
                   QWidget *parent = nullptr);

    /** The settings with the choices of the dialog. */
    AppSettings settings() const;

    /** The device settings cannot be changed now; @p reason says why. */
    void lockDevice(const QString &reason);

    /** Result of sending the device settings. */
    void setDeviceStatus(const QString &text, bool failed);

signals:
    /** "Apply to device" was pressed. */
    void applyToDevice(const DeviceSettings &settings);

private:
    QWidget *buildDevicePage(bool connected);
    QWidget *buildCameraPage(bool cameraOn);
    QWidget *buildViewPage();
    DeviceSettings deviceSettings() const;

    const AppSettings start_;
    QCheckBox *startAfterConnecting_;
    QSpinBox *rate_;
    QSpinBox *filter_;
    QDoubleSpinBox *ratio_;
    QComboBox *leftDirection_;
    QComboBox *rightDirection_;
    QCheckBox *clamp_;
    QPushButton *apply_;
    QLabel *deviceStatus_;
    QSpinBox *latency_;
    QComboBox *exposure_;
    QComboBox *backend_;
    QComboBox *rotation_;
    QComboBox *metric_;
    QCheckBox *encoderKnees_;
    QCheckBox *picture_;
};

#endif // KG_DESKTOP_APP_SETTINGS_DIALOG_HPP
