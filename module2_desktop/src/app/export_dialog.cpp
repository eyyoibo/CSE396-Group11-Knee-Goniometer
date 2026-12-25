/**
 * @file export_dialog.cpp
 * @brief See export_dialog.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "app/export_dialog.hpp"

#include <QCheckBox>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QStandardPaths>
#include <QThread>
#include <QUrl>
#include <QVBoxLayout>
#include <memory>

#include "app/theme.hpp"

ExportDialog::ExportDialog(const QString &csvPath, const ProfileStore &people,
                           const QString &folder, QWidget *parent)
    : QDialog(parent), csvPath_(csvPath), csv_(new QRadioButton(tr("CSV, the recording as it is"))),
      txt_(new QRadioButton(tr("Text, a report with results and data"))),
      xlsx_(new QRadioButton(tr("Excel, with data, results and charts"))),
      graphs_(new QCheckBox(tr("Also save the graphs as PNG and PDF"))),
      withName_(new QCheckBox(tr("Write the name of the person into the report"))),
      folder_(new QLineEdit(folder)), status_(new QLabel),
      buttons_(new QDialogButtonBox(QDialogButtonBox::Cancel))
{
    setWindowTitle(tr("Export recording"));
    setMinimumWidth(460);
    csv_->setChecked(true);
    for (const Profile &person : people.profiles()) {
        names_.insert(person.id, person.name);
    }
    withName_->setChecked(true);
    withName_->setEnabled(false);
    withName_->setToolTip(
        tr("Text and Excel only. Without it the report contains the code of the person."));
    connect(csv_, &QRadioButton::toggled, withName_, &QWidget::setDisabled);
    if (folder.isEmpty()) {
        folder_->setText(QDir::toNativeSeparators(
            QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)));
    }
    folder_->setAccessibleName(tr("Folder"));
    folder_->setToolTip(tr("The files are written here. Existing files are never replaced."));
    graphs_->setToolTip(tr("Knee angles over time and, with camera data, the Bland-Altman plot"));
    status_->setWordWrap(true);

    auto *browse = new QPushButton(tr("Choose..."));
    browse->setAutoDefault(false); // Enter exports
    auto *start = buttons_->addButton(tr("Export"), QDialogButtonBox::AcceptRole);
    start->setDefault(true);

    auto *folderRow = new QHBoxLayout;
    folderRow->addWidget(folder_, 1);
    folderRow->addWidget(browse);
    auto *layout = new QVBoxLayout(this);
    auto *name = new QLabel(QFileInfo(csvPath).fileName());
    name->setProperty("role", "muted");
    name->setWordWrap(true);
    layout->addWidget(name);
    layout->addWidget(csv_);
    layout->addWidget(txt_);
    layout->addWidget(xlsx_);
    layout->addSpacing(6);
    layout->addWidget(graphs_);
    layout->addWidget(withName_);
    layout->addSpacing(6);
    layout->addWidget(new QLabel(tr("Folder")));
    layout->addLayout(folderRow);
    layout->addWidget(status_);
    layout->addStretch(1);
    layout->addWidget(buttons_);

    connect(browse, &QPushButton::clicked, this, &ExportDialog::chooseFolder);
    connect(start, &QPushButton::clicked, this, &ExportDialog::run);
    connect(buttons_, &QDialogButtonBox::rejected, this, &ExportDialog::reject);
}

ExportOptions ExportDialog::options() const
{
    ExportOptions options;

    options.format = xlsx_->isChecked()  ? ExportFormat::Xlsx
                     : txt_->isChecked() ? ExportFormat::Txt
                                         : ExportFormat::Csv;
    options.includeGraphs = graphs_->isChecked();
    options.folder = QDir::fromNativeSeparators(folder_->text().trimmed());
    return options;
}

void ExportDialog::chooseFolder()
{
    const QString folder =
        QFileDialog::getExistingDirectory(this, tr("Folder for the export"), folder_->text());
    if (!folder.isEmpty()) {
        folder_->setText(QDir::toNativeSeparators(folder));
    }
}

void ExportDialog::run()
{
    if (options().folder.isEmpty()) {
        status_->setText(tr("Choose a folder first."));
        return;
    }
    running_ = true;
    buttons_->setEnabled(false);
    theme::setTextColor(status_, {});
    status_->setText(tr("Exporting..."));

    auto result = std::make_shared<ExportResult>();
    QThread *thread = QThread::create([result, path = csvPath_, options = options(),
                                        names = withName_->isChecked() ? names_
                                                                       : decltype(names_)()] {
        QString error;
        if (const auto session = loadSession(path, &error)) {
            ExportOptions named = options;
            named.personName = names.value(session->info.profileId);
            *result = exportSession(*session, named);
        } else {
            result->error = error;
        }
    });
    connect(thread, &QThread::finished, this, [this, thread, result] {
        thread->deleteLater();
        running_ = false;
        buttons_->setEnabled(true);
        if (!result->error.isEmpty()) {
            theme::setTextColor(status_, theme::bad);
            status_->setText(result->error);
            return;
        }
        accept();
        QMessageBox done(QMessageBox::Information, tr("Export recording"),
                         tr("%n file(s) written", nullptr, int(result->files.size())),
                         QMessageBox::Close, parentWidget());
        QStringList names;
        for (const QString &file : result->files) {
            names << QFileInfo(file).fileName();
        }
        done.setInformativeText(names.join(QLatin1Char('\n')));
        auto *open = done.addButton(tr("Open folder"), QMessageBox::AcceptRole);
        done.exec();
        if (done.clickedButton() == open) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(options().folder));
        }
    });
    thread->start();
}

void ExportDialog::closeEvent(QCloseEvent *event)
{
    if (running_) {
        event->ignore();
    } else {
        QDialog::closeEvent(event);
    }
}

void ExportDialog::reject()
{
    if (!running_) {
        QDialog::reject();
    }
}

void exportWithDialog(const QString &csvPath, const ProfileStore &people, QString *folder,
                      QWidget *parent)
{
    ExportDialog dialog(csvPath, people, *folder, parent);

    if (dialog.exec() == QDialog::Accepted) {
        *folder = QDir::toNativeSeparators(dialog.options().folder);
    }
}
