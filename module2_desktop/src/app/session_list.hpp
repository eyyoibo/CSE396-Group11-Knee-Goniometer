/**
 * @file session_list.hpp
 * @brief A table of recordings with the buttons Show, Export and Delete, and the
 * window that shows one recording.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_APP_SESSION_LIST_HPP
#define KG_DESKTOP_APP_SESSION_LIST_HPP

#include <QDialog>
#include <QTimer>
#include <QWidget>
#include <vector>

#include "session/session_store.hpp"

class ProfileStore;
class QLabel;
class QPushButton;
class QTableWidget;

class SessionList : public QWidget {
    Q_OBJECT

public:
    /** @param people Names for the exported reports.
     *  @param exportFolder Folder the export dialog starts with; it is updated. */
    SessionList(const ProfileStore *people, QString *exportFolder, QWidget *parent = nullptr);

    /** Shows these recordings; results missing in the list are read one by one. */
    void setSessions(std::vector<SessionInfo> sessions);
    /** Shown instead of an empty table. */
    void setEmptyText(const QString &text);
    /** With a column for the person. */
    void setPersonVisible(bool visible);
    /** This recording is still running and cannot be deleted. */
    void setBusyPath(const QString &csvPath);

    const std::vector<SessionInfo> &sessions() const { return sessions_; }

signals:
    void sessionDeleted();
    /** Results that were missing have been read. */
    void sessionsCompleted();

private:
    void fillRow(int row);
    void loadNextSummary();
    void updateButtons();
    int currentRow() const;
    void showCurrent();
    void exportCurrent();
    void deleteCurrent();

    const ProfileStore *people_;
    QString *exportFolder_;
    std::vector<SessionInfo> sessions_;
    std::size_t nextSummary_ = 0;
    QString busyPath_;
    QTimer loader_;
    QTableWidget *table_;
    QLabel *empty_;
    QPushButton *show_;
    QPushButton *export_;
    QPushButton *delete_;
};

/** One recording: curves, Bland-Altman plot and results. */
class SessionWindow : public QDialog {
    Q_OBJECT

public:
    SessionWindow(const Session &session, QWidget *parent = nullptr);
};

/** Reads a recording and shows it, or says why that is not possible. */
void showSession(const QString &csvPath, QWidget *parent);

/** "24 Dec 2026, 16:05" */
QString sessionDate(const QDateTime &time);

#endif // KG_DESKTOP_APP_SESSION_LIST_HPP
