/**
 * @file export_dialog.hpp
 * @brief Asks for format, graphs and folder, and exports one recording.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_APP_EXPORT_DIALOG_HPP
#define KG_DESKTOP_APP_EXPORT_DIALOG_HPP

#include <QDialog>
#include <QHash>

#include "session/exporter.hpp"
#include "session/profile_store.hpp"

class QCheckBox;
class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QRadioButton;

class ExportDialog : public QDialog {
    Q_OBJECT

public:
    ExportDialog(const QString &csvPath, const ProfileStore &people, const QString &folder,
                 QWidget *parent = nullptr);

    ExportOptions options() const;

private:
    void chooseFolder();
    /** Reads and writes in another thread; closes the dialog when it worked. */
    void run();

    const QString csvPath_;
    QHash<QString, QString> names_; /**< Profile id to name, for the other thread */
    QRadioButton *csv_;
    QRadioButton *txt_;
    QRadioButton *xlsx_;
    QCheckBox *graphs_;
    QCheckBox *withName_;
    QLineEdit *folder_;
    QLabel *status_;
    QDialogButtonBox *buttons_;
    bool running_ = false;

protected:
    void closeEvent(QCloseEvent *event) override;
    void reject() override;
};

/** @param folder Folder to start with; changed to the one that was used. */
void exportWithDialog(const QString &csvPath, const ProfileStore &people, QString *folder,
                      QWidget *parent);

#endif // KG_DESKTOP_APP_EXPORT_DIALOG_HPP
