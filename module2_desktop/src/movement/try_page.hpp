/**
 * @file try_page.hpp
 * @brief Copy a movement: the template beside the person, a score for each
 * repetition and the result at the end.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_MOVEMENT_TRY_PAGE_HPP
#define KG_DESKTOP_MOVEMENT_TRY_PAGE_HPP

#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>
#include <deque>
#include <memory>
#include <vector>

#include "kg/movement.h"

class MovementFigure;
class PlotWidget;
class QGridLayout;
class QLabel;
class QProgressBar;
class QPushButton;

class TryPage : public QWidget {
    Q_OBJECT

public:
    enum class State { Ready, Countdown, Running, Finished };

    explicit TryPage(const QString &characterFile, QWidget *parent = nullptr);

    void setMovement(const kg_movement_t &movement);
    void addSample(const kg_movement_sample_t &sample);
    void setLiveState(bool device, bool camera);
    void setCountdown(int seconds) { countdownSeconds_ = seconds; }
    void stop();
    State state() const { return state_; }

signals:
    void cameraRequested();

private:
    void start();
    void tick();
    void finish();
    void setState(State state);
    void refresh();
    void refreshData();
    void showRepetition();
    void showTotal();
    void showLive();
    void startCurve(double elapsed, double now);
    void setScore(const QString &score, const QString &caption);
    void prepareChart();

    kg_movement_t movement_{};
    std::unique_ptr<kg_scorer_t> scorer_;
    State state_ = State::Ready;
    int countdownSeconds_ = 3;
    int left_ = 0;
    bool device_ = false;
    bool camera_ = false;
    bool measured_ = false; ///< The last sample had a knee that counts
    QElapsedTimer lastSample_;
    std::deque<kg_movement_sample_t> recent_; ///< The last seconds, for the start of a curve
    std::vector<double> x_;
    std::vector<double> y_[2];
    QTimer countdown_;
    QTimer watch_; ///< Repaints the curve and notices that no data arrive

    MovementFigure *template_;
    MovementFigure *person_;
    QLabel *status_;
    QLabel *score_;
    QLabel *scoreCaption_;
    QLabel *advice_;
    QLabel *match_;
    QProgressBar *progress_;
    QWidget *parts_;
    QLabel *partName_[KG_PART_COUNT];
    QLabel *partPoints_[KG_PART_COUNT];
    PlotWidget *curve_;
    QPushButton *cameraButton_;
    QPushButton *start_;
    QPushButton *stop_;
};

#endif // KG_DESKTOP_MOVEMENT_TRY_PAGE_HPP
