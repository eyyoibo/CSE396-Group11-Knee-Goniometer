/**
 * @file record_page.hpp
 * @brief Records a movement: describe it, do it, look at the result, save it.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_MOVEMENT_RECORD_PAGE_HPP
#define KG_DESKTOP_MOVEMENT_RECORD_PAGE_HPP

#include <QTimer>
#include <QWidget>
#include <memory>
#include <optional>
#include <vector>

#include "movement/movement_store.hpp"

class MovementFigure;
class PlotWidget;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;

class RecordPage : public QWidget {
    Q_OBJECT

public:
    enum class State { Form, Countdown, Recording, Preview };

    RecordPage(MovementStore *store, const QString &characterFile, QWidget *parent = nullptr);

    void addSample(const kg_movement_sample_t &sample);
    void setLiveState(bool device, bool camera);
    void setCountdown(int seconds) { countdownSeconds_ = seconds; }

    /** An empty form. */
    void begin();
    /** Stops everything and forgets the recording. */
    void stop();
    State state() const { return state_; }
    /** A recording that was not saved would be lost. */
    bool hasUnsaved() const { return state_ == State::Preview && movement_.has_value(); }

signals:
    void cameraRequested();
    void saved(const QString &id);

private:
    void start();
    void tick();
    void finish();
    void build();
    void save();
    bool checkName();
    void setState(State state);
    void refresh();
    void refreshCurve();

    MovementStore *store_;
    int countdownSeconds_ = 3;
    int left_ = 0;
    State state_ = State::Form;
    bool device_ = false;
    bool camera_ = false;
    std::vector<kg_movement_sample_t> samples_;
    std::unique_ptr<kg_movement_work_t> work_;
    std::optional<kg_movement_t> movement_;
    QTimer countdown_;
    QTimer curveTimer_;

    QLineEdit *name_;
    QPlainTextEdit *description_;
    QComboBox *kind_;
    QComboBox *legs_;
    QSpinBox *repetitions_;
    QSpinBox *hold_;
    QLabel *status_;
    QLabel *details_;
    QPushButton *cameraButton_;
    QPushButton *start_;
    QPushButton *stop_;
    QPushButton *again_;
    QPushButton *save_;
    MovementFigure *figure_;
    PlotWidget *curve_;
};

#endif // KG_DESKTOP_MOVEMENT_RECORD_PAGE_HPP
