/**
 * @file panels.hpp
 * @brief The three panels at the right edge: camera, link health, analysis.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_APP_PANELS_HPP
#define KG_DESKTOP_APP_PANELS_HPP

#include <QWidget>
#include <optional>
#include <vector>

#include "app/app_settings.hpp"
#include "app/measurement.hpp"

class QComboBox;
class QLabel;
class QPushButton;

/** "12.3°", with a sign if wanted, or a dash without a value. */
QString degreeText(double value, bool sign = false);

/** Names with values below each other; a value never changes the width. */
class ValueList : public QWidget {
public:
    explicit ValueList(QWidget *parent = nullptr);
    /** Returns the label of the value. */
    QLabel *add(const QString &name, const QString &tip);
};

class CameraPanel : public QWidget {
    Q_OBJECT

public:
    explicit CameraPanel(const AppSettings &settings, QWidget *parent = nullptr);

    /** Camera index, or empty for the simulated camera. */
    std::optional<int> source() const;
    QString sourceName() const;
    /** The camera for the other leg: no value = none is chosen, else like source(). */
    std::optional<std::optional<int>> secondSource() const;
    QString secondSourceName() const;
    /** For the settings: also a camera that is not plugged in at the moment. */
    int secondChoice() const { return wantedSecond_; }
    /** A recording has room for the second camera or not, from its first row on. */
    void setSecondLocked(bool locked);
    void setCameras(const std::vector<kg_vision::CameraInfo> &cameras);
    /** Chooses the simulated camera, and no second one. */
    void selectSimulated();
    void setScanning(bool scanning);
    void setRunning(bool running);
    void setStatus(const QString &text);

    kg_vision::SideMode leg() const;
    Smoothing smoothing() const;

signals:
    void scanRequested();
    void secondSourceChanged();
    void legChanged();
    void smoothingChanged();
    void guideRequested();
    void moreSettings();

private:
    void updateButtons();
    void fillSecond();

    QComboBox *source_;
    QComboBox *second_;
    int wantedSecond_; ///< Kept when a search does not find it at the moment
    QPushButton *scan_;
    QComboBox *leg_;
    QComboBox *smoothing_;
    QLabel *status_;
    bool scanning_ = false;
    bool searched_ = false; ///< False: no search has ended yet
    bool running_ = false;
    bool secondLocked_ = false;
};

class DevicePanel : public QWidget {
    Q_OBJECT

public:
    explicit DevicePanel(QWidget *parent = nullptr);

    /** @param link Empty without a connection; @p streaming colours a missing stream. */
    void show(const kg_link_snapshot_t &stats, const DeviceLink *link, bool streaming,
              std::optional<quint32> lastSeq, int targetHz);

signals:
    void resetRequested();
    void moreSettings();

private:
    QLabel *rate_;
    QLabel *received_;
    QLabel *lost_;
    QLabel *crc_;
    QLabel *discarded_;
    QLabel *restarts_;
    QLabel *spacing_;
    QLabel *age_;
    QLabel *seq_;
};

class AnalysisPanel : public QWidget {
    Q_OBJECT

public:
    explicit AnalysisPanel(QWidget *parent = nullptr);

    /** @param bias Texts, because there may be two cameras. */
    void showWindow(const QString &bias, std::size_t valid, double validShare, std::size_t pairs,
                    const QString &ankle);
    void showSession(const kg_agreement_t &session);
    void setExportStatus(const QString &text);

signals:
    void resetRequested();
    void exportRequested();
    void moreSettings();

private:
    QLabel *bias_;
    QLabel *valid_;
    QLabel *limits_;
    QLabel *pairs_;
    QLabel *peak_;
    QLabel *ankle_;
    QLabel *exportStatus_;
};

#endif // KG_DESKTOP_APP_PANELS_HPP
