/**
 * @file recordings_dialog.cpp
 * @brief See recordings_dialog.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "app/recordings_dialog.hpp"

#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>

#include "app/session_list.hpp"

namespace {

enum Group { Everybody, Unassigned, OldFolder };

} // namespace

RecordingsDialog::RecordingsDialog(ProfileStore *store, AppSettings *settings,
                                   const QString &busyPath, QWidget *parent)
    : QDialog(parent), store_(store), settings_(settings), group_(new QComboBox),
      folder_(new QLabel), sessions_(new SessionList(store, &settings->exportFolder))
{
    setWindowTitle(tr("Recordings"));
    resize(860, 520);
    group_->addItem(tr("All recordings"), Everybody);
    group_->addItem(tr("Unassigned"), Unassigned);
    group_->addItem(tr("Folder of an earlier version"), OldFolder);
    group_->setToolTip(tr("Unassigned: recorded as Anonymous"));
    group_->setAccessibleName(tr("Which recordings"));
    folder_->setProperty("role", "muted");
    folder_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    sessions_->setBusyPath(busyPath);
    auto *choose = new QPushButton(tr("Choose folder..."));
    choose->setToolTip(tr("Show the CSV files of another folder, for example \"recordings\" of "
                          "the Python version. They are only read."));
    choose->setAutoDefault(false);

    auto *top = new QHBoxLayout;
    top->addWidget(group_);
    top->addWidget(folder_, 1);
    top->addWidget(choose);
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(top);
    layout->addWidget(sessions_, 1);

    connect(group_, &QComboBox::currentIndexChanged, this, &RecordingsDialog::load);
    connect(choose, &QPushButton::clicked, this, &RecordingsDialog::chooseOldFolder);
    connect(sessions_, &SessionList::sessionDeleted, this, &RecordingsDialog::load);
    load();
}

void RecordingsDialog::load()
{
    const int group = group_->currentData().toInt();
    std::vector<SessionInfo> all;
    const auto add = [&all](const QString &folder) {
        const auto some = listSessions(folder);
        all.insert(all.end(), some.begin(), some.end());
    };

    folder_->clear();
    if (group == Everybody) {
        for (const Profile &p : store_->profiles()) {
            add(store_->sessionsFolder(p.id));
        }
        for (const QString &folder : store_->unassignedFolders()) {
            add(folder);
        }
        sessions_->setEmptyText(tr("No recordings yet. Connect, then press Record."));
    } else if (group == Unassigned) {
        for (const QString &folder : store_->unassignedFolders()) {
            add(folder);
        }
        sessions_->setEmptyText(tr("Nothing was recorded as Anonymous."));
    } else {
        if (!settings_->oldRecordings.isEmpty()) {
            add(settings_->oldRecordings);
            folder_->setText(QDir::toNativeSeparators(settings_->oldRecordings));
        }
        sessions_->setEmptyText(settings_->oldRecordings.isEmpty()
                                    ? tr("Choose the folder with the CSV files.")
                                    : tr("There is no recording in this folder."));
    }
    std::stable_sort(all.begin(), all.end(), [](const SessionInfo &a, const SessionInfo &b) {
        return a.start > b.start;
    });
    sessions_->setSessions(std::move(all));
}

void RecordingsDialog::chooseOldFolder()
{
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Folder with recordings"),
                                                             settings_->oldRecordings);
    if (folder.isEmpty()) {
        return;
    }
    settings_->oldRecordings = folder;
    if (group_->currentData().toInt() == OldFolder) {
        load();
    } else {
        group_->setCurrentIndex(group_->findData(OldFolder));
    }
}
