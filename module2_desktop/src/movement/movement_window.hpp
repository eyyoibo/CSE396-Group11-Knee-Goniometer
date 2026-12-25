/**
 * @file movement_window.hpp
 * @brief Movements to copy: choose one, record a new one, or do one and get points.
 *
 * The window only shows samples; the main window sends them and starts the camera.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_MOVEMENT_MOVEMENT_WINDOW_HPP
#define KG_DESKTOP_MOVEMENT_MOVEMENT_WINDOW_HPP

#include <QDialog>

#include "kg/movement.h"
#include "movement/movement_store.hpp"

class LibraryPage;
class QLabel;
class QPushButton;
class QStackedWidget;
class RecordPage;
class TryPage;

class MovementWindow : public QDialog {
    Q_OBJECT

public:
    /**
     * @param store Must live longer than the window.
     * @param characterFile The character of the 3D figure.
     */
    MovementWindow(MovementStore *store, const QString &characterFile, QWidget *parent = nullptr);

    /** One moment of the person, about 30 to 50 a second. */
    void addSample(const kg_movement_sample_t &sample);
    /** Whether the device sends angles, and whether the camera runs. */
    void setLiveState(bool device, bool camera);
    /** Seconds before a recording or a try, 3 if it is not changed. */
    void setCountdown(int seconds);

    void showLibrary();
    void showRecord();
    void showTry(const QString &id);

public slots:
    /** Esc: back to the list, and from there closes the window. */
    void reject() override;

signals:
    /** The user wants the camera; setLiveState() tells when it runs. */
    void cameraRequested();

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    /** Asks if a recording that was not saved may be lost. */
    bool mayLeave();
    void showPage(QWidget *page, const QString &title);

    MovementStore *store_;
    QStackedWidget *pages_;
    LibraryPage *library_;
    RecordPage *record_;
    TryPage *try_;
    QLabel *title_;
    QPushButton *back_;
};

#endif // KG_DESKTOP_MOVEMENT_MOVEMENT_WINDOW_HPP
