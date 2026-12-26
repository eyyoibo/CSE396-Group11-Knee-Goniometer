/**
 * @file main_window.hpp
 * @brief The main window: everything a measurement needs. The other functions
 * are in panels and dialogs (docs/module2_ui_map.md).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_APP_MAIN_WINDOW_HPP
#define KG_DESKTOP_APP_MAIN_WINDOW_HPP

#include <QMainWindow>
#include <QPointer>
#include <QTimer>
#include <limits>
#include <memory>
#include <optional>

#include "app/app_settings.hpp"
#include "app/measurement.hpp"
#include "device/camera_worker.hpp"
#include "device/device_link.hpp"
#include "kg/side_pose.h"
#include "kg/zeroing.h"
#include "plot/chart_painter.hpp"
#include "session/profile_store.hpp"
#include "session/recorder.hpp"

class AnalysisPanel;
class CameraPanel;
class DevicePanel;
class Figure2DWidget;
class Figure3DWidget;
class KneeReading;
class QSplitter;
class MovementStore;
class MovementWindow;
class PictureView;
class PlotWidget;
class PortBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QTabWidget;
class QToolButton;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    /** What the window gets from outside, so that tests need no hardware. */
    struct Environment {
        QString dataFolder;    ///< Profiles, recordings, movements, settings
        QString characterFile; ///< character.kgm
        CameraWorker::Factory openCamera;
        CameraScanner::Lister listCameras; ///< Empty: no search at the start
    };

    explicit MainWindow(Environment environment, QWidget *parent = nullptr);
    ~MainWindow() override;

    const Measurement &measurement() const { return data_; }
    const Recorder &recorder() const { return recorder_; }
    bool isZeroing() const { return kg_zeroing_active(&zeroing_) != 0; }

public slots:
    void connectDevice();
    void disconnectDevice();
    /** "S", "P" or "Z". */
    void sendCommand(const QString &command);
    /** Waits until both knees keep still, then sets the zero; again = cancel. */
    void toggleZeroing();
    void toggleCamera();
    void stopCamera();
    void setRecording(bool on);
    /** Connects the simulated board and starts the simulated camera. */
    void measureWithSimulator();

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    /* construction */
    QWidget *buildHeader();
    QWidget *buildReadings();
    QWidget *buildFigure();
    QWidget *buildPicture();
    QWidget *buildPlots();
    QWidget *buildDrawer();
    QWidget *buildNotice();
    QWidget *buildCommandBar();
    void buildStatusBar();
    void addShortcuts();

    /* device */
    void fillPorts();
    void onConnected();
    void onPackets(const QVector<TelemetryPacket> &packets);
    void onConnectionFailed(const QString &message);
    void onConnectionLost();
    void dropLink();
    void followZeroing(kg_zero_state_t state);
    bool sendDeviceSettings(const DeviceSettings &settings, QString *status);
    void updateConnection();

    /* camera */
    void startCamera();
    void scanCameras();
    void onCameraFrame(const PoseFramePtr &frame);
    void onCameraFailed(const QString &message);
    bool cameraOn() const;
    /** What is written to the recording; empty while the camera is off. */
    std::optional<CameraSettings> cameraSettings() const;
    void updateCamera();

    /* dialogs */
    /** File of the running recording, or empty. */
    QString busyPath() const;
    void openPeople();
    void openRecordings();
    void openMovements();
    void openGuide();
    void openSettings(int page);
    void openDrawer(int page, bool open);

    /* view */
    void show3D(bool on);
    void fillPeople();
    void applyPerson();
    void applyViewSettings();
    void refresh();
    void refreshFigure(double now);
    void refreshPlots();
    void refreshComparison();
    void refreshStatus(double now);
    void refreshBlandAltman();
    ChartSpec blandAltman(std::size_t maxPoints) const;
    void saveBlandAltman();
    void showNotice(const QString &text, const QString &csvPath);
    void message(const QString &text, int milliseconds = 6000);

    const Environment environment_;
    const QString iniFile_;
    AppSettings settings_;
    ProfileStore people_;
    Recorder recorder_;
    Measurement data_;
    std::unique_ptr<MovementStore> movements_;

    DeviceLink *link_ = nullptr;
    bool connected_ = false;
    bool streaming_ = false;
    double connectedSince_ = 0.0;
    kg_zeroing_t zeroing_{};
    QString zeroSince_; ///< Time of the last zero, empty = none since connecting
    std::optional<DeviceSettings> sentSettings_; ///< What the board is known to use

    CameraWorker *camera_ = nullptr;
    SimulatedCamera *simulatedCamera_ = nullptr;
    CameraScanner *scanner_ = nullptr;
    PoseFramePtr newFrame_; ///< Not yet given to the figure
    double lastFrameTime_ = std::numeric_limits<double>::quiet_NaN(); ///< Arrival
    double lastPersonTime_ = 0.0; ///< The camera followed somebody
    int cameraClosing_ = 0; ///< Old camera threads that have not ended yet
    kg_side_pose_t pose_;
    kg_agreement_t session_;
    int tick_ = 0;
    QTimer timer_;

    /* header */
    QComboBox *person_;
    QLineEdit *task_;
    QToolButton *drawerButton_[3];
    /* readings */
    KneeReading *reading_[2];
    QLabel *zeroState_;
    QLabel *compare_[6];
    /* figure and picture */
    QPushButton *figure2DButton_;
    QPushButton *figure3DButton_;
    QComboBox *posture_;
    QStackedWidget *figures_;
    Figure2DWidget *figure2D_;
    Figure3DWidget *figure3D_ = nullptr; ///< Empty without OpenGL 3.3
    QString figure3DProblem_;
    PictureView *picture_;
    QWidget *pictureBox_;
    /* plots */
    QSplitter *split_;
    QWidget *upper_; ///< Everything above the charts
    QTabWidget *plots_;
    QToolButton *enlarge_;
    PlotWidget *anglePlot_;
    PlotWidget *differencePlot_;
    PlotWidget *anklePlot_;
    PlotWidget *countPlot_;
    PlotWidget *speedPlot_;
    PlotWidget *agreementPlot_;
    /* drawer */
    QWidget *drawer_;
    QStackedWidget *pages_;
    CameraPanel *cameraPanel_;
    DevicePanel *devicePanel_;
    AnalysisPanel *analysisPanel_;
    /* notice */
    QWidget *notice_;
    QLabel *noticeText_;
    QPushButton *noticeShow_;
    QPushButton *noticeExport_;
    QString noticePath_;
    /* command bar */
    PortBox *port_;
    QPushButton *connect_;
    QPushButton *start_;
    QPushButton *pause_;
    QPushButton *zero_;
    QPushButton *cameraButton_;
    QPushButton *record_;
    /* status bar */
    QLabel *linkState_;
    QLabel *cameraState_;
    QLabel *recordState_;
    QLabel *personState_;

    QPointer<MovementWindow> movementWindow_;
};

#endif // KG_DESKTOP_APP_MAIN_WINDOW_HPP
