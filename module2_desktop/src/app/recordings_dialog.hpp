/**
 * @file recordings_dialog.hpp
 * @brief All recordings: of every person, without a person, of an old folder.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_APP_RECORDINGS_DIALOG_HPP
#define KG_DESKTOP_APP_RECORDINGS_DIALOG_HPP

#include <QDialog>

#include "app/app_settings.hpp"
#include "session/profile_store.hpp"

class QComboBox;
class QLabel;
class SessionList;

class RecordingsDialog : public QDialog {
    Q_OBJECT

public:
    /** @param settings Folder of the old recordings and of the exports; updated. */
    RecordingsDialog(ProfileStore *store, AppSettings *settings, const QString &busyPath,
                     QWidget *parent = nullptr);

private:
    void load();
    void chooseOldFolder();

    ProfileStore *store_;
    AppSettings *settings_;
    QComboBox *group_;
    QLabel *folder_;
    SessionList *sessions_;
};

#endif // KG_DESKTOP_APP_RECORDINGS_DIALOG_HPP
