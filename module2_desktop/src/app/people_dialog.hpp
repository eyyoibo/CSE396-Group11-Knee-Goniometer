/**
 * @file people_dialog.hpp
 * @brief The measured persons: form, recordings, progress, backup, deletion.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_APP_PEOPLE_DIALOG_HPP
#define KG_DESKTOP_APP_PEOPLE_DIALOG_HPP

#include <QDialog>
#include <map>

#include "session/profile_store.hpp"

class PlotWidget;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QTabWidget;
class SessionList;

class PeopleDialog : public QDialog {
    Q_OBJECT

public:
    /**
     * @param selected     Person to start with, empty = a new one if there is nobody.
     * @param busyPath     The recording that is running, or empty.
     * @param exportFolder See SessionList.
     */
    PeopleDialog(ProfileStore *store, const QString &selected, const QString &busyPath,
                 QString *exportFolder, QWidget *parent = nullptr);

    /** The person to measure next; empty = keep the current choice. */
    QString chosen() const { return chosen_; }

    void reject() override;

private:
    QWidget *buildForm();
    void fillList(const QString &select);
    void applyFilter();
    void selectionChanged();
    void showPerson(const Profile &person);
    void newPerson();
    /** The form as a person; false if a number cannot be read. */
    bool readForm(Profile *person);
    void showErrors(const std::vector<FieldError> &errors);
    bool save();
    bool formChanged();
    /** Asks what to do with unsaved changes; false = stay here. */
    bool leaveForm();
    void backup();
    void remove();
    void loadSessions();
    void updateProgress();

    ProfileStore *store_;
    QString busyPath_;
    QString chosen_;
    Profile current_; ///< As saved; without an id for a new person
    QString shown_;   ///< The form right after it was filled

    QLineEdit *search_;
    QListWidget *list_;
    QTabWidget *tabs_;
    QLabel *title_;
    std::map<QString, QLineEdit *> fields_;
    std::map<QString, QLabel *> errors_;
    QComboBox *sex_;
    QComboBox *affected_;
    QPlainTextEdit *notes_;
    QLabel *message_;
    QPushButton *save_;
    QPushButton *use_;
    QPushButton *backup_;
    QPushButton *delete_;
    SessionList *sessions_;
    PlotWidget *progress_;
    QLabel *progressNote_;
};

#endif // KG_DESKTOP_APP_PEOPLE_DIALOG_HPP
