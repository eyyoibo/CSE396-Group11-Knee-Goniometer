/**
 * @file movement_window.cpp
 * @brief See movement_window.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "movement/movement_window.hpp"

#include <QCloseEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QStackedWidget>
#include <QVBoxLayout>

#include "movement/library_page.hpp"
#include "movement/record_page.hpp"
#include "movement/try_page.hpp"

namespace {

/* Fits a laptop screen of 1092 x 590 free points, title bar included. */
constexpr QSize kSmallest(960, 540);
constexpr QSize kUsual(1080, 590);
constexpr int kTitleBar = 40;

} // namespace

MovementWindow::MovementWindow(MovementStore *store, const QString &characterFile,
                               QWidget *parent)
    : QDialog(parent), store_(store), pages_(new QStackedWidget),
      library_(new LibraryPage(store, characterFile)),
      record_(new RecordPage(store, characterFile)), try_(new TryPage(characterFile)),
      title_(new QLabel), back_(new QPushButton(tr("Back to the list")))
{
    setWindowTitle(tr("Movements"));
    setWindowFlag(Qt::WindowMaximizeButtonHint);
    setModal(false);
    back_->setObjectName("back");
    back_->setToolTip(tr("Leave this page (Esc)"));
    back_->setAutoDefault(false);
    title_->setObjectName("title");
    title_->setTextFormat(Qt::PlainText);
    title_->setProperty("role", "heading");
    for (QWidget *page : {static_cast<QWidget *>(library_), static_cast<QWidget *>(record_),
                          static_cast<QWidget *>(try_)}) {
        page->layout()->setContentsMargins(0, 0, 0, 0);
        pages_->addWidget(page);
    }
    auto *top = new QHBoxLayout;
    top->addWidget(back_);
    top->addWidget(title_, 1);
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(top);
    layout->addWidget(pages_, 1);

    connect(back_, &QPushButton::clicked, this, &MovementWindow::reject);
    connect(library_, &LibraryPage::recordRequested, this, &MovementWindow::showRecord);
    connect(library_, &LibraryPage::tryRequested, this, &MovementWindow::showTry);
    connect(record_, &RecordPage::saved, this, [this](const QString &id) {
        library_->reload(id);
        showLibrary();
    });
    connect(record_, &RecordPage::cameraRequested, this, &MovementWindow::cameraRequested);
    connect(try_, &TryPage::cameraRequested, this, &MovementWindow::cameraRequested);
    setMinimumSize(kSmallest);
    /* Qt alone would open it at two thirds of a small screen */
    const QSize free = screen()->availableSize() - QSize(0, kTitleBar);
    resize(kUsual.boundedTo(free).expandedTo(kSmallest));
    showLibrary();
}

void MovementWindow::showPage(QWidget *page, const QString &title)
{
    title_->setText(title);
    back_->setVisible(page != library_);
    pages_->setCurrentWidget(page);
}

void MovementWindow::showLibrary()
{
    record_->stop();
    try_->stop();
    showPage(library_, tr("Choose a movement, or record a new one"));
}

void MovementWindow::showRecord()
{
    showPage(record_, tr("Record a movement"));
    record_->begin();
}

void MovementWindow::showTry(const QString &id)
{
    const kg_movement_t *movement = store_->find(id);

    if (movement != nullptr) {
        try_->setMovement(*movement);
        showPage(try_, QString::fromUtf8(movement->name));
    }
}

void MovementWindow::addSample(const kg_movement_sample_t &sample)
{
    if (pages_->currentWidget() == record_) {
        record_->addSample(sample);
    } else if (pages_->currentWidget() == try_) {
        try_->addSample(sample);
    }
}

void MovementWindow::setLiveState(bool device, bool camera)
{
    record_->setLiveState(device, camera);
    try_->setLiveState(device, camera);
}

void MovementWindow::setCountdown(int seconds)
{
    record_->setCountdown(seconds);
    try_->setCountdown(seconds);
}

bool MovementWindow::mayLeave()
{
    if (pages_->currentWidget() != record_ || !record_->hasUnsaved()) {
        return true;
    }
    QMessageBox question(QMessageBox::Question, tr("Recording not saved"),
                         tr("The recorded movement is not saved. Leave it?"), QMessageBox::Cancel,
                         this);
    QPushButton *leave = question.addButton(tr("Leave without saving"),
                                            QMessageBox::DestructiveRole);
    question.setDefaultButton(QMessageBox::Cancel);
    question.exec();
    return question.clickedButton() == leave;
}

void MovementWindow::reject()
{
    if (!mayLeave()) {
        return;
    }
    if (pages_->currentWidget() != library_) {
        showLibrary();
    } else {
        QDialog::reject();
    }
}

/* QDialog would call reject(), which only goes back to the list. */
void MovementWindow::closeEvent(QCloseEvent *event)
{
    if (mayLeave()) {
        showLibrary();
        event->accept();
    } else {
        event->ignore();
    }
}
