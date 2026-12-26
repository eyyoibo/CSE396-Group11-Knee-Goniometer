/**
 * @file library_page.cpp
 * @brief See library_page.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "movement/library_page.hpp"

#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include "movement/movement_figure.hpp"
#include "movement/movement_text.hpp"

namespace {

QPushButton *button(const QString &text, const QString &tip, const char *name)
{
    auto *result = new QPushButton(text);
    result->setToolTip(tip);
    result->setObjectName(name);
    result->setAutoDefault(false);
    return result;
}

/** Text of a file: never read as HTML. */
QLabel *plainLabel()
{
    auto *label = new QLabel;
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    return label;
}

} // namespace

LibraryPage::LibraryPage(MovementStore *store, const QString &characterFile, QWidget *parent)
    : QWidget(parent), store_(store), search_(new QLineEdit), list_(new QListWidget),
      problems_(plainLabel()),
      figure_(new MovementFigure(tr("How it is done"), characterFile, true)), name_(plainLabel()),
      description_(plainLabel()), facts_(plainLabel()),
      try_(button(tr("Try it"), tr("Do this movement and get points"), "tryIt")),
      edit_(button(tr("Edit text..."), QString(), "editText")),
      remove_(button(tr("Delete..."), QString(), "deleteMovement")),
      save_(button(tr("Save file..."), tr("Save this movement as a file for somebody else"),
                   "saveFile"))
{
    auto *open = button(tr("Open file..."),
                        tr("Add a movement from a file, for example from the phone app"),
                        "openFile");
    auto *record = button(tr("Record new"), tr("Do a movement yourself and keep it here"),
                          "recordNew");

    search_->setObjectName("search");
    search_->setPlaceholderText(tr("Search"));
    search_->setClearButtonEnabled(true);
    search_->setToolTip(tr("Show only movements with this text in the name or description"));
    search_->setAccessibleName(tr("Search movements"));
    list_->setObjectName("list");
    list_->setAccessibleName(tr("Movements"));
    list_->setToolTip(tr("Enter or a double click: try the movement"));
    problems_->setProperty("role", "muted");
    problems_->setObjectName("problems");
    facts_->setProperty("role", "muted");
    facts_->setObjectName("facts");
    name_->setObjectName("name");
    description_->setObjectName("description");
    QFont font = name_->font();
    font.setPointSizeF(font.pointSizeF() * 1.5);
    font.setBold(true);
    name_->setFont(font);
    try_->setProperty("role", "primary");

    auto *left = new QVBoxLayout;
    left->addWidget(search_);
    left->addWidget(list_, 1);
    left->addWidget(problems_);
    auto *add = new QHBoxLayout;
    add->addWidget(record, 1);
    add->addWidget(open);
    left->addLayout(add);

    auto *text = new QWidget;
    auto *textLayout = new QVBoxLayout(text);
    textLayout->setContentsMargins(0, 0, 6, 0);
    textLayout->setSpacing(10);
    textLayout->addWidget(name_);
    textLayout->addWidget(description_);
    textLayout->addWidget(facts_);
    textLayout->addStretch(1);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFocusPolicy(Qt::NoFocus);
    scroll->setWidget(text);

    auto *buttons = new QHBoxLayout;
    buttons->addWidget(edit_);
    buttons->addWidget(remove_);
    buttons->addWidget(save_);
    buttons->addStretch(1);
    auto *right = new QVBoxLayout;
    right->addWidget(scroll, 1);
    right->addWidget(try_);
    right->addLayout(buttons);

    auto *layout = new QHBoxLayout(this);
    layout->setSpacing(16);
    layout->addLayout(left, 4);
    layout->addWidget(figure_, 6);
    layout->addLayout(right, 5);

    connect(search_, &QLineEdit::textChanged, this, &LibraryPage::fillList);
    connect(list_, &QListWidget::currentItemChanged, this, &LibraryPage::showChosen);
    connect(list_, &QListWidget::itemActivated, this, [this] { emit tryRequested(chosen()); });
    connect(try_, &QPushButton::clicked, this, [this] { emit tryRequested(chosen()); });
    connect(record, &QPushButton::clicked, this, &LibraryPage::recordRequested);
    connect(edit_, &QPushButton::clicked, this, &LibraryPage::editText);
    connect(open, &QPushButton::clicked, this, &LibraryPage::openFile);
    connect(save_, &QPushButton::clicked, this, &LibraryPage::saveFile);
    connect(remove_, &QPushButton::clicked, this, &LibraryPage::removeChosen);
    reload();
}

QString LibraryPage::chosen() const
{
    const QListWidgetItem *item = list_->currentItem();
    return item != nullptr ? item->data(Qt::UserRole).toString() : QString();
}

void LibraryPage::reload(const QString &id)
{
    if (!id.isEmpty()) {
        search_->clear(); // it must not be hidden by an old search
    }
    problems_->setText(store_->problems().join('\n'));
    problems_->setVisible(!store_->problems().isEmpty());
    fillList();
    for (int row = 0; !id.isEmpty() && row < list_->count(); row++) {
        if (list_->item(row)->data(Qt::UserRole).toString() == id) {
            list_->setCurrentRow(row);
        }
    }
    showChosen();
}

void LibraryPage::fillList()
{
    const QString before = chosen();
    const QString wanted = search_->text().trimmed();
    int row = 0;
    {
        const QSignalBlocker quiet(list_);

        list_->clear();
        for (const kg_movement_t &movement : store_->movements()) {
            const QString name = QString::fromUtf8(movement.name);

            if (!name.contains(wanted, Qt::CaseInsensitive)
                && !QString::fromUtf8(movement.description).contains(wanted,
                                                                     Qt::CaseInsensitive)) {
                continue;
            }
            auto *item = new QListWidgetItem(name, list_);
            item->setData(Qt::UserRole, QString::fromLatin1(movement.id));
            if (before == movement.id) {
                row = list_->count() - 1;
            }
        }
        list_->setCurrentRow(row);
    }
    if (chosen() != before || before.isEmpty()) {
        showChosen();
    }
}

void LibraryPage::showChosen()
{
    const QString id = chosen();
    const kg_movement_t *movement = store_->find(id);
    const bool own = movement != nullptr && !MovementStore::isExample(id);

    try_->setEnabled(movement != nullptr);
    save_->setEnabled(movement != nullptr);
    edit_->setEnabled(own);
    remove_->setEnabled(own);
    const QString fixed = tr("The example belongs to the program and stays as it is");
    edit_->setToolTip(own || movement == nullptr ? tr("Change the name and the description")
                                                 : fixed);
    remove_->setToolTip(own || movement == nullptr ? tr("Delete this movement for good") : fixed);
    if (movement == nullptr) {
        name_->clear();
        description_->setText(tr("No movement has this text."));
        facts_->clear();
        figure_->showNobody(QString());
        return;
    }
    name_->setText(QString::fromUtf8(movement->name));
    description_->setText(QString::fromUtf8(movement->description));
    facts_->setText(movement_text::facts(*movement));
    figure_->play(*movement);
}

void LibraryPage::editText()
{
    const kg_movement_t *movement = store_->find(chosen());
    if (movement == nullptr) {
        return;
    }
    const QString id = QString::fromLatin1(movement->id);
    QDialog dialog(this);
    auto *name = new QLineEdit(QString::fromUtf8(movement->name));
    auto *description = new QPlainTextEdit(QString::fromUtf8(movement->description));
    auto *error = plainLabel();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);

    dialog.setObjectName("editDialog");
    dialog.setWindowTitle(tr("Edit text"));
    dialog.resize(460, 300);
    name->setObjectName("editName");
    name->setToolTip(tr("Every movement has its own name"));
    description->setObjectName("editDescription");
    description->setToolTip(tr("How the movement should be done"));
    description->setTabChangesFocus(true);
    error->hide();
    auto *layout = new QFormLayout(&dialog);
    layout->addRow(tr("Name"), name);
    layout->addRow(tr("How to do it"), description);
    layout->addRow(error);
    layout->addRow(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (store_->setText(id, name->text(), description->toPlainText())) {
            dialog.accept();
        } else {
            error->setText(store_->lastError());
            error->show();
        }
    });
    if (dialog.exec() == QDialog::Accepted) {
        reload(id);
    }
}

void LibraryPage::removeChosen()
{
    const kg_movement_t *movement = store_->find(chosen());
    if (movement == nullptr) {
        return;
    }
    const QString id = QString::fromLatin1(movement->id);
    QMessageBox question(QMessageBox::Question, tr("Delete movement"),
                         tr("Delete \"%1\"? This cannot be undone.")
                             .arg(QString::fromUtf8(movement->name)),
                         QMessageBox::Cancel, this);
    question.setTextFormat(Qt::PlainText);
    QPushButton *yes = question.addButton(tr("Delete"), QMessageBox::DestructiveRole);
    question.setDefaultButton(QMessageBox::Cancel);
    question.exec();
    if (question.clickedButton() != yes) {
        return;
    }
    if (!store_->remove(id)) {
        QMessageBox::warning(this, tr("Delete movement"), store_->lastError());
    }
    reload();
}

void LibraryPage::openFile()
{
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Open movement"), fileFolder_,
        tr("Movements (*%1)").arg(QStringLiteral(KG_MOVEMENT_FILE_EXTENSION)));
    if (path.isEmpty()) {
        return;
    }
    fileFolder_ = QFileInfo(path).absolutePath();
    const QString id = store_->importFile(path);
    if (id.isEmpty()) {
        QMessageBox::warning(this, tr("Open movement"), store_->lastError());
        return;
    }
    reload(id);
}

void LibraryPage::saveFile()
{
    const kg_movement_t *movement = store_->find(chosen());
    if (movement == nullptr) {
        return;
    }
    const QString id = QString::fromLatin1(movement->id);
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Save movement"), QDir(fileFolder_).filePath(MovementStore::fileName(*movement)),
        tr("Movements (*%1)").arg(QStringLiteral(KG_MOVEMENT_FILE_EXTENSION)));
    if (path.isEmpty()) {
        return;
    }
    fileFolder_ = QFileInfo(path).absolutePath();
    if (!store_->exportFile(id, path)) {
        QMessageBox::warning(this, tr("Save movement"), store_->lastError());
    }
}
