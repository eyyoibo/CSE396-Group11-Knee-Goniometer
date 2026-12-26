/**
 * @file test_app_dialogs.cpp
 * @brief The dialogs around a measurement: a person is measured, found again in
 * People and Recordings, and exported with and without the name.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <QCheckBox>
#include <QDir>
#include <QMessageBox>
#include <QRadioButton>
#include <QSettings>
#include <QTableWidget>
#include <QTimer>

#include "app/camera_guide.hpp"
#include "app/export_dialog.hpp"
#include "app/people_dialog.hpp"
#include "app/recordings_dialog.hpp"
#include "app/settings_dialog.hpp"
#include "app/theme.hpp"
#include "window_check.hpp"

namespace {

const QString kName = QStringLiteral("Ayşe Yılmaz");
constexpr QSize kSmallScreen(1092, 590); // 1366 x 768 at 125 %, without the task bar

Profile addPerson(const QString &root)
{
    ProfileStore store(root);
    Profile person;
    person.code = "KG-01";
    person.name = kName;
    person.heightCm = 168.0;
    const auto saved = store.create(person);
    CHECK(saved.has_value());
    return saved.value_or(person);
}

/** Measures the person with the simulated board; returns the recording. */
QString record(const QTemporaryDir &folder, const QString &personId)
{
    QSettings(folder.filePath("settings.ini"), QSettings::IniFormat)
        .setValue("recording/person", personId);
    MainWindow window(environment(folder));
    window.show();
    window.measureWithSimulator();
    CHECK(waitFor([&] { return window.measurement().lastCamera(0).has_value(); }));
    CHECK(waitFor([&] { return !window.isZeroing(); }));
    window.setRecording(true);
    CHECK(waitFor([&] { return window.recorder().rowCount() >= 150; }));
    const QString path = window.recorder().path();
    window.setRecording(false);
    return path;
}

void showAndCheck(QDialog &dialog, const QString &picture)
{
    dialog.show();
    QTest::qWait(300);
    checkLayout(dialog, kSmallScreen);
    savePicture(dialog, picture);
}

/** Exports as text and returns the report. */
QString exportText(const QString &csv, const ProfileStore &people, bool withName)
{
    QTemporaryDir target;
    ExportDialog dialog(csv, people, target.path());
    dialog.show();
    QCheckBox *name = nullptr;
    for (QCheckBox *box : dialog.findChildren<QCheckBox *>()) {
        name = box->text().contains("name") ? box : name;
    }
    CHECK(name != nullptr && !name->isEnabled()); // the CSV never contains the name
    for (QRadioButton *format : dialog.findChildren<QRadioButton *>()) {
        if (format->text().startsWith("Text")) {
            format->click();
        }
    }
    CHECK(name != nullptr && name->isEnabled() && name->isChecked());
    if (name != nullptr) {
        name->setChecked(withName);
    }
    showAndCheck(dialog, "dialog_export.png");

    QTimer closeMessage; // "1 file written" waits for the user
    QObject::connect(&closeMessage, &QTimer::timeout, [] {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            box->button(QMessageBox::Close)->click();
        }
    });
    closeMessage.start(50);
    buttonWith(dialog, "Export")->click();
    CHECK(waitFor([&] { return dialog.result() == QDialog::Accepted; }, 15000));

    const QStringList files = QDir(target.path()).entryList({"*.txt"});
    CHECK(files.size() == 1);
    CHECK(files.join(' ').contains("KG-01") && !files.join(' ').contains(kName));
    QFile file(target.filePath(files.value(0)));
    CHECK(file.open(QIODevice::ReadOnly));
    return QString::fromUtf8(file.readAll());
}

void test_person_from_recording_to_export()
{
    QTemporaryDir folder;
    const Profile person = addPerson(folder.path());
    const QString csv = record(folder, person.id);
    ProfileStore store(folder.path());
    AppSettings settings;

    CHECK(csv.contains(person.id) && csv.contains("KG-01") && !csv.contains(kName));
    {
        PeopleDialog people(&store, person.id, {}, &settings.exportFolder);
        showAndCheck(people, "dialog_people.png");
        const auto *table = people.findChild<QTableWidget *>();
        CHECK(table != nullptr && table->rowCount() == 1);
    }
    {
        RecordingsDialog recordings(&store, &settings, {});
        showAndCheck(recordings, "dialog_recordings.png");
        const auto *table = recordings.findChild<QTableWidget *>();
        CHECK(table != nullptr && table->rowCount() == 1);
    }
    {
        /* Recorded without a person: it is in the list that opens first. */
        const QString unassigned = record(folder, {});
        CHECK(unassigned.contains("unassigned"));
        RecordingsDialog recordings(&store, &settings, {});
        recordings.show();
        const auto *table = recordings.findChild<QTableWidget *>();
        CHECK(table != nullptr && table->rowCount() == 2);
    }
    CHECK(exportText(csv, store, true).contains(kName));
    const QString anonymous = exportText(csv, store, false);
    CHECK(!anonymous.contains(kName) && anonymous.contains("KG-01"));
}

void test_guide_and_settings()
{
    CameraGuide guide;
    showAndCheck(guide, "dialog_guide.png");
    for (int page = 0; page < 3; page++) {
        SettingsDialog settings(AppSettings(), true, false, SettingsDialog::Page(page));
        showAndCheck(settings, QStringLiteral("dialog_settings_%1.png").arg(page));
    }
}

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);

    theme::apply(app);
    test_person_from_recording_to_export();
    test_guide_and_settings();
    return kg_test_result("test_app_dialogs");
}
