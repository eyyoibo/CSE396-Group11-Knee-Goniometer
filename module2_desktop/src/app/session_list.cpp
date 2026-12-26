/**
 * @file session_list.cpp
 * @brief See session_list.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "app/session_list.hpp"

#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <cmath>

#include "app/export_dialog.hpp"
#include "plot/plot_widget.hpp"
#include "session/exporter.hpp"
#include "kg_report/session_report.h"

namespace {

enum Column { Date, Person, Task, Duration, RomLeft, RomRight, Rmse, ColumnCount };

const QChar kDegree(0x00B0);
const QChar kNoValue(0x2013);

QString degrees(double value)
{
    return std::isfinite(value) ? QString::number(value, 'f', 1) + kDegree : QString(kNoValue);
}

QString duration(double seconds)
{
    if (!std::isfinite(seconds)) {
        return kNoValue;
    }
    const int s = int(std::lround(seconds));
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

} // namespace

QString sessionDate(const QDateTime &time)
{
    return time.isValid() ? QLocale::c().toString(time.toLocalTime(), "d MMM yyyy, HH:mm")
                          : QString(kNoValue);
}

SessionList::SessionList(const ProfileStore *people, QString *exportFolder, QWidget *parent)
    : QWidget(parent), people_(people), exportFolder_(exportFolder), table_(new QTableWidget(0, ColumnCount)),
      empty_(new QLabel), show_(new QPushButton(tr("Show"))),
      export_(new QPushButton(tr("Export..."))), delete_(new QPushButton(tr("Delete...")))
{
    table_->setHorizontalHeaderLabels({tr("Recorded"), tr("Person"), tr("Task"), tr("Duration"),
                                       tr("Left range"), tr("Right range"), tr("Camera RMSE")});
    table_->horizontalHeaderItem(RomLeft)->setToolTip(
        tr("Range of motion of the left knee: largest minus smallest angle"));
    table_->horizontalHeaderItem(RomRight)->setToolTip(
        tr("Range of motion of the right knee: largest minus smallest angle"));
    table_->horizontalHeaderItem(Rmse)->setToolTip(
        tr("Root mean square difference between camera and encoder"));
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(Task, QHeaderView::Stretch);
    table_->verticalHeader()->hide();
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setShowGrid(false);
    table_->setAccessibleName(tr("Recordings"));

    empty_->setAlignment(Qt::AlignCenter);
    empty_->setWordWrap(true);
    empty_->setProperty("role", "muted");
    setEmptyText(tr("No recordings yet."));


    auto *buttons = new QHBoxLayout;
    buttons->addWidget(show_);
    buttons->addWidget(export_);
    buttons->addStretch(1);
    buttons->addWidget(delete_);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(table_, 1);
    layout->addWidget(empty_, 1);
    layout->addLayout(buttons);

    connect(table_, &QTableWidget::itemSelectionChanged, this, &SessionList::updateButtons);
    connect(table_, &QTableWidget::cellDoubleClicked, this, [this] { showCurrent(); });
    connect(show_, &QPushButton::clicked, this, &SessionList::showCurrent);
    connect(export_, &QPushButton::clicked, this, &SessionList::exportCurrent);
    connect(delete_, &QPushButton::clicked, this, &SessionList::deleteCurrent);
    connect(&loader_, &QTimer::timeout, this, &SessionList::loadNextSummary);
    setSessions({});
}

void SessionList::setEmptyText(const QString &text)
{
    empty_->setText(text);
}

void SessionList::setPersonVisible(bool visible)
{
    table_->setColumnHidden(Person, !visible);
}

void SessionList::setBusyPath(const QString &csvPath)
{
    busyPath_ = csvPath;
    updateButtons();
}

void SessionList::setSessions(std::vector<SessionInfo> sessions)
{
    sessions_ = std::move(sessions);
    table_->setRowCount(int(sessions_.size()));
    for (int row = 0; row < table_->rowCount(); row++) {
        fillRow(row);
    }
    table_->setVisible(!sessions_.empty());
    empty_->setVisible(sessions_.empty());
    if (!sessions_.empty()) {
        table_->selectRow(0);
    }
    nextSummary_ = 0;
    loader_.start(0);
    updateButtons();
}

void SessionList::fillRow(int row)
{
    const SessionInfo &s = sessions_[std::size_t(row)];
    const auto set = [&](int column, const QString &text) {
        auto *item = new QTableWidgetItem(text);
        item->setToolTip(QFileInfo(s.csvPath).fileName());
        if (column >= Duration) {
            item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        }
        table_->setItem(row, column, item);
    };

    set(Date, sessionDate(s.start));
    set(Person, s.profileCode.isEmpty() ? tr("Anonymous") : s.profileCode);
    set(Task, s.task);
    set(Duration, s.summary ? duration(s.summary->duration_s) : QString());
    set(RomLeft, s.summary ? degrees(s.summary->leg[KG_LEFT].rom) : QString());
    set(RomRight, s.summary ? degrees(s.summary->leg[KG_RIGHT].rom) : QString());
    set(Rmse, s.summary ? degrees(s.summary->agreement.rmse) : QString());
}

/** One file per call, so that the window stays usable with many old recordings. */
void SessionList::loadNextSummary()
{
    while (nextSummary_ < sessions_.size()) {
        SessionInfo &info = sessions_[nextSummary_++];
        if (info.summary || info.csvPath == busyPath_) {
            continue;
        }
        QString error;
        if (const auto session = loadSession(info.csvPath, &error)) {
            info.summary = session->info.summary;
            fillRow(int(nextSummary_ - 1));
            return;
        }
    }
    loader_.stop();
    emit sessionsCompleted();
}

int SessionList::currentRow() const
{
    const auto rows = table_->selectionModel()->selectedRows();
    return rows.isEmpty() ? -1 : rows.first().row();
}

void SessionList::updateButtons()
{
    const int row = currentRow();
    const bool any = row >= 0 && row < int(sessions_.size());
    const bool busy = any && !busyPath_.isEmpty() && sessions_[std::size_t(row)].csvPath == busyPath_;

    show_->setEnabled(any && !busy);
    export_->setEnabled(any && !busy);
    delete_->setEnabled(any && !busy);
    const QString running = tr("This recording is still running. Stop it first.");
    show_->setToolTip(busy ? running : tr("Curves and results of the selected recording"));
    export_->setToolTip(
        busy ? running : tr("Write the selected recording as CSV, text or Excel file"));
    delete_->setToolTip(
        busy ? running : tr("Delete the selected recording from this computer"));
}

void SessionList::showCurrent()
{
    if (show_->isEnabled()) {
        showSession(sessions_[std::size_t(currentRow())].csvPath, this);
    }
}

void SessionList::exportCurrent()
{
    exportWithDialog(sessions_[std::size_t(currentRow())].csvPath, *people_,
                     exportFolder_, this);
}

void SessionList::deleteCurrent()
{
    const SessionInfo info = sessions_[std::size_t(currentRow())];
    QMessageBox question(QMessageBox::Warning, tr("Delete recording"),
                         tr("Delete the recording of %1?").arg(sessionDate(info.start)),
                         QMessageBox::Cancel, this);

    question.setInformativeText(
        tr("%1\n\nThis cannot be undone.").arg(QFileInfo(info.csvPath).fileName()));
    auto *confirm = question.addButton(tr("Delete recording"), QMessageBox::DestructiveRole);
    question.setDefaultButton(QMessageBox::Cancel);
    question.exec();
    if (question.clickedButton() != confirm) {
        return;
    }
    QString error;
    if (!deleteSession(info, &error)) {
        QMessageBox::warning(this, tr("Delete recording"), error);
    }
    emit sessionDeleted();
}

SessionWindow::SessionWindow(const Session &session, QWidget *parent) : QDialog(parent)
{
    const SessionInfo &info = session.info;
    setWindowTitle(tr("Recording of %1").arg(sessionDate(info.start)));
    resize(980, 560);

    auto *tabs = new QTabWidget;
    auto *angles = new PlotWidget;
    angles->setSpec(angleChart(session));
    tabs->addTab(angles, tr("Angles"));
    if (const auto chart = blandAltmanChart(session)) {
        auto *agreement = new PlotWidget;
        agreement->setSpec(*chart);
        tabs->addTab(agreement, tr("Bland-Altman"));
    }

    kg_report_result_t results[KG_REPORT_RESULTS_MAX];
    const int count = int(kg_report_results(&session.summary(), results));
    auto *table = new QTableWidget(count, 3);
    table->setHorizontalHeaderLabels({tr("Result"), tr("Left"), tr("Right")});
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionMode(QAbstractItemView::NoSelection);
    table->setShowGrid(false);
    for (int row = 0; row < count; row++) {
        const kg_report_result_t &r = results[row];
        const auto cell = [&](int column, double value) {
            auto *item = new QTableWidgetItem(std::isfinite(value)
                                                  ? QString::number(value, 'f', r.decimals)
                                                  : QString(kNoValue));
            item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            table->setItem(row, column, item);
        };
        table->setItem(row, 0, new QTableWidgetItem(QString::fromUtf8(r.label)));
        cell(1, r.value[0]);
        if (r.per_leg) {
            cell(2, r.value[1]);
        } else {
            table->setSpan(row, 1, 1, 2);
        }
    }
    table->setMinimumWidth(330);

    auto *row = new QHBoxLayout(this);
    auto *side = new QVBoxLayout;
    auto *heading = new QLabel(tr("%1, task %2")
                                   .arg(info.profileCode.isEmpty() ? tr("Anonymous")
                                                                   : info.profileCode,
                                        info.task.isEmpty() ? QString(kNoValue) : info.task));
    heading->setProperty("role", "heading");
    heading->setWordWrap(true);
    side->addWidget(heading);
    if (!info.complete && info.hasMetadata) {
        auto *note = new QLabel(tr("The program ended during this recording. Everything up to "
                                   "that moment is here."));
        note->setWordWrap(true);
        side->addWidget(note);
    }
    if (session.damagedRows > 0) {
        side->addWidget(new QLabel(tr("%n damaged row(s) left out", nullptr,
                                      int(session.damagedRows))));
    }
    side->addWidget(table, 1);
    row->addWidget(tabs, 1);
    row->addLayout(side);
}

void showSession(const QString &csvPath, QWidget *parent)
{
    QString error;
    const auto session = loadSession(csvPath, &error);

    if (!session) {
        QMessageBox::warning(parent, SessionList::tr("Recording"), error);
        return;
    }
    auto *window = new SessionWindow(*session, parent);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->show();
}
