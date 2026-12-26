/**
 * @file people_dialog.cpp
 * @brief See people_dialog.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "app/people_dialog.hpp"

#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "app/session_list.hpp"
#include "app/theme.hpp"
#include "plot/plot_widget.hpp"

namespace {

QString numberText(const std::optional<double> &value)
{
    return value ? QString::number(*value, 'g', 6) : QString();
}

/** Empty = no value; a comma is accepted as decimal point. */
bool readNumber(const QString &text, std::optional<double> *out)
{
    const QString clean = text.trimmed().replace(QLatin1Char(','), QLatin1Char('.'));
    bool ok = true;

    out->reset();
    if (!clean.isEmpty()) {
        const double value = clean.toDouble(&ok);
        if (ok) {
            *out = value;
        }
    }
    return ok;
}

} // namespace

PeopleDialog::PeopleDialog(ProfileStore *store, const QString &selected, const QString &busyPath,
                           QString *exportFolder, QWidget *parent)
    : QDialog(parent), store_(store), busyPath_(busyPath), search_(new QLineEdit),
      list_(new QListWidget), tabs_(new QTabWidget), title_(new QLabel), sex_(new QComboBox),
      affected_(new QComboBox), notes_(new QPlainTextEdit), message_(new QLabel),
      save_(new QPushButton(tr("Save"))), use_(new QPushButton(tr("Measure this person"))),
      backup_(new QPushButton(tr("Back up..."))), delete_(new QPushButton(tr("Delete..."))),
      sessions_(new SessionList(store, exportFolder)), progress_(new PlotWidget),
      progressNote_(new QLabel)
{
    setWindowTitle(tr("People"));
    resize(900, 560);

    search_->setPlaceholderText(tr("Search code or name"));
    search_->setClearButtonEnabled(true);
    search_->setAccessibleName(tr("Search"));
    list_->setAccessibleName(tr("People"));
    auto *add = new QPushButton(tr("New person"));
    add->setToolTip(tr("Enter somebody who is not in the list yet"));

    auto *left = new QVBoxLayout;
    left->addWidget(search_);
    left->addWidget(list_, 1);
    left->addWidget(add);

    sessions_->setPersonVisible(false);
    sessions_->setBusyPath(busyPath);
    sessions_->setEmptyText(tr("No recordings of this person yet. Choose \"Measure this person\", "
                               "then record in the main window."));
    progressNote_->setProperty("role", "muted");
    progressNote_->setWordWrap(true);
    auto *progressPage = new QWidget;
    auto *progressLayout = new QVBoxLayout(progressPage);
    progressLayout->setContentsMargins(0, 6, 0, 0);
    progressLayout->addWidget(progress_, 1);
    progressLayout->addWidget(progressNote_);

    tabs_->addTab(buildForm(), tr("Details"));
    tabs_->addTab(sessions_, tr("Recordings"));
    tabs_->addTab(progressPage, tr("Progress"));

    title_->setProperty("role", "heading");
    message_->setWordWrap(true);
    use_->setProperty("role", "primary");
    use_->setToolTip(tr("Select this person in the main window and close this one"));
    if (!busyPath_.isEmpty()) {
        use_->setEnabled(false);
        use_->setToolTip(tr("Stop the recording first: it belongs to the person of the main window"));
    }
    backup_->setToolTip(tr("Copy this person with all recordings to a folder"));
    delete_->setToolTip(tr("Delete this person with all recordings from this computer"));
    save_->setAutoDefault(false);
    auto *close = new QPushButton(tr("Close"));

    auto *buttons = new QHBoxLayout;
    buttons->addWidget(delete_);
    buttons->addWidget(backup_);
    buttons->addStretch(1);
    buttons->addWidget(save_);
    buttons->addWidget(use_);
    buttons->addWidget(close);

    auto *right = new QVBoxLayout;
    right->addWidget(title_);
    right->addWidget(tabs_, 1);
    right->addWidget(message_);
    right->addLayout(buttons);

    auto *layout = new QHBoxLayout(this);
    layout->addLayout(left, 1);
    layout->addLayout(right, 3);

    for (QPushButton *button : findChildren<QPushButton *>()) {
        button->setAutoDefault(false); // Enter in a field must not press one of them
    }

    connect(search_, &QLineEdit::textChanged, this, &PeopleDialog::applyFilter);
    connect(list_, &QListWidget::currentRowChanged, this, &PeopleDialog::selectionChanged);
    connect(add, &QPushButton::clicked, this, [this] {
        if (leaveForm()) {
            newPerson();
        }
    });
    connect(save_, &QPushButton::clicked, this, [this] { save(); });
    connect(use_, &QPushButton::clicked, this, [this] {
        if (save()) {
            chosen_ = current_.id;
            accept();
        }
    });
    connect(backup_, &QPushButton::clicked, this, &PeopleDialog::backup);
    connect(delete_, &QPushButton::clicked, this, &PeopleDialog::remove);
    connect(close, &QPushButton::clicked, this, &PeopleDialog::reject);
    connect(sessions_, &SessionList::sessionDeleted, this, &PeopleDialog::loadSessions);
    connect(sessions_, &SessionList::sessionsCompleted, this, &PeopleDialog::updateProgress);

    fillList(selected);
    if (!store_->problems().isEmpty()) {
        theme::setTextColor(message_, theme::warning);
        message_->setText(store_->problems().join(QLatin1Char('\n')));
    }
}

QWidget *PeopleDialog::buildForm()
{
    auto *form = new QWidget;
    auto *grid = new QGridLayout(form);
    int row = 0;
    const auto addRow = [&](const QString &label, QWidget *widget, const QString &tip) {
        auto *name = new QLabel(label);
        name->setBuddy(widget);
        name->setToolTip(tip);
        widget->setToolTip(tip);
        grid->addWidget(name, row, 0);
        grid->addWidget(widget, row, 1);
    };
    const auto addField = [&](const QString &key, const QString &label, const QString &tip) {
        auto *edit = new QLineEdit;
        auto *error = new QLabel;
        addRow(label, edit, tip);
        theme::setTextColor(error, theme::bad);
        error->setWordWrap(true);
        error->hide();
        grid->addWidget(error, row + 1, 1);
        fields_[key] = edit;
        errors_[key] = error;
        row += 2;
    };

    addField("code", tr("Code"), tr("Required, for example KG-01. It is part of the file names."));
    addField("name", tr("Name (optional)"), tr("Leave it empty to keep the person anonymous."));
    addField("birthYear", tr("Year of birth"), tr("For example 1998"));
    sex_->addItem(tr("Not given"), int(Sex::Unspecified));
    sex_->addItem(tr("Female"), int(Sex::Female));
    sex_->addItem(tr("Male"), int(Sex::Male));
    sex_->addItem(tr("Other"), int(Sex::Other));
    addRow(tr("Sex"), sex_, tr("Optional"));
    row++;
    addField("heightCm", tr("Height (cm)"), tr("Optional"));
    addField("weightKg", tr("Weight (kg)"), tr("Optional"));
    addField("thighCm", tr("Thigh length (cm)"),
             tr("Hip joint to knee joint. Used for the proportions of the 2D figure."));
    addField("shankCm", tr("Shank length (cm)"),
             tr("Knee joint to ankle. Used for the proportions of the 2D figure."));
    affected_->addItem(tr("Not given"), int(AffectedSide::Unspecified));
    affected_->addItem(tr("None"), int(AffectedSide::None));
    affected_->addItem(tr("Left"), int(AffectedSide::Left));
    affected_->addItem(tr("Right"), int(AffectedSide::Right));
    affected_->addItem(tr("Both"), int(AffectedSide::Both));
    addRow(tr("Affected knee"), affected_, tr("Optional"));
    row++;
    notes_->setFixedHeight(64);
    notes_->setTabChangesFocus(true);
    addRow(tr("Notes"), notes_, tr("Optional"));
    row++;
    auto *privacy = new QLabel(tr("Everything entered here stays on this computer."));
    privacy->setProperty("role", "muted");
    grid->addWidget(privacy, row++, 1);
    grid->setRowStretch(row, 1);
    grid->setColumnStretch(1, 1);

    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setWidget(form);
    return scroll;
}

void PeopleDialog::fillList(const QString &select)
{
    const QSignalBlocker block(list_);
    int index = -1;

    list_->clear();
    for (const Profile &p : store_->profiles()) {
        auto *item = new QListWidgetItem(p.name.isEmpty() ? p.code : p.code + "  " + p.name);
        item->setData(Qt::UserRole, p.id);
        list_->addItem(item);
        if (p.id == select) {
            index = list_->count() - 1;
        }
    }
    applyFilter();
    if (index < 0 && list_->count() > 0 && select.isEmpty()) {
        index = 0;
    }
    list_->setCurrentRow(index);
    if (index >= 0) {
        showPerson(*store_->find(list_->item(index)->data(Qt::UserRole).toString()));
    } else {
        newPerson();
    }
}

void PeopleDialog::applyFilter()
{
    for (int i = 0; i < list_->count(); i++) {
        list_->item(i)->setHidden(
            !list_->item(i)->text().contains(search_->text().trimmed(), Qt::CaseInsensitive));
    }
}

void PeopleDialog::selectionChanged()
{
    const QListWidgetItem *item = list_->currentItem();
    if (item == nullptr) {
        return;
    }
    const QString id = item->data(Qt::UserRole).toString();
    if (id == current_.id) {
        return;
    }
    if (!leaveForm()) {
        const QSignalBlocker block(list_);
        int back = -1;
        for (int i = 0; i < list_->count(); i++) {
            back = list_->item(i)->data(Qt::UserRole).toString() == current_.id ? i : back;
        }
        list_->setCurrentRow(back);
        return;
    }
    // Saving the old person may have sorted the list again.
    fillList(id);
}

void PeopleDialog::showPerson(const Profile &person)
{
    current_ = person;
    const bool saved = !person.id.isEmpty();

    title_->setText(saved ? (person.name.isEmpty() ? person.code
                                                   : person.code + ", " + person.name)
                          : tr("New person"));
    fields_["code"]->setText(person.code);
    fields_["name"]->setText(person.name);
    fields_["birthYear"]->setText(person.birthYear ? QString::number(*person.birthYear)
                                                   : QString());
    fields_["heightCm"]->setText(numberText(person.heightCm));
    fields_["weightKg"]->setText(numberText(person.weightKg));
    fields_["thighCm"]->setText(numberText(person.thighCm));
    fields_["shankCm"]->setText(numberText(person.shankCm));
    sex_->setCurrentIndex(sex_->findData(int(person.sex)));
    affected_->setCurrentIndex(affected_->findData(int(person.affectedSide)));
    notes_->setPlainText(person.notes);
    showErrors({});
    message_->clear();

    tabs_->setTabEnabled(1, saved);
    tabs_->setTabEnabled(2, saved);
    backup_->setEnabled(saved);
    delete_->setEnabled(saved);
    shown_.clear();
    formChanged();
    loadSessions();
}

void PeopleDialog::newPerson()
{
    {
        const QSignalBlocker block(list_);
        list_->setCurrentRow(-1);
        list_->clearSelection();
    }
    showPerson({});
    tabs_->setCurrentIndex(0);
    fields_["code"]->setFocus();
}

bool PeopleDialog::readForm(Profile *person)
{
    std::vector<FieldError> errors;
    const auto number = [&](const char *key, std::optional<double> *out) {
        if (!readNumber(fields_[key]->text(), out)) {
            errors.push_back({key, tr("Enter a number or leave it empty.")});
        }
    };

    *person = current_;
    person->code = fields_["code"]->text().trimmed();
    person->name = fields_["name"]->text().trimmed();
    std::optional<double> year;
    number("birthYear", &year);
    person->birthYear.reset();
    if (year) {
        if (*year != std::floor(*year) || std::fabs(*year) > 1e6) {
            errors.push_back({"birthYear", tr("Enter a year, for example 1998.")});
        } else {
            person->birthYear = int(*year);
        }
    }
    number("heightCm", &person->heightCm);
    number("weightKg", &person->weightKg);
    number("thighCm", &person->thighCm);
    number("shankCm", &person->shankCm);
    person->sex = Sex(sex_->currentData().toInt());
    person->affectedSide = AffectedSide(affected_->currentData().toInt());
    person->notes = notes_->toPlainText();

    const auto more = store_->validate(*person);
    errors.insert(errors.end(), more.begin(), more.end());
    showErrors(errors);
    return errors.empty();
}

void PeopleDialog::showErrors(const std::vector<FieldError> &errors)
{
    QLineEdit *first = nullptr;
    QStringList other;

    for (auto &[key, label] : errors_) {
        label->hide();
    }
    for (const FieldError &e : errors) {
        const auto label = errors_.find(e.field);
        if (label == errors_.end()) {
            other << e.message;
            continue;
        }
        label->second->setText(e.message);
        label->second->show();
        if (first == nullptr) {
            first = fields_[e.field];
        }
    }
    if (first != nullptr) {
        tabs_->setCurrentIndex(0);
        first->setFocus();
    }
    theme::setTextColor(message_, theme::bad);
    message_->setText(other.join(QLatin1Char('\n')));
}

bool PeopleDialog::formChanged()
{
    QString now;
    for (const auto &[key, edit] : fields_) {
        now += edit->text() + QLatin1Char('\n');
    }
    now += QString::number(sex_->currentIndex()) + QString::number(affected_->currentIndex()) +
           notes_->toPlainText();
    if (shown_.isEmpty()) {
        shown_ = now;
    }
    return now != shown_;
}

bool PeopleDialog::save()
{
    Profile person;
    const bool isNew = current_.id.isEmpty();

    if (!isNew && !formChanged()) {
        return true;
    }
    if (!readForm(&person)) {
        return false;
    }
    if (isNew) {
        const auto created = store_->create(person);
        if (created) {
            person = *created;
        } else {
            showErrors({{QString(), store_->lastError()}});
            return false;
        }
    } else if (!store_->update(person)) {
        showErrors({{QString(), store_->lastError()}});
        return false;
    }
    search_->clear();
    fillList(person.id);
    theme::setTextColor(message_, theme::good);
    message_->setText(tr("Saved %1.").arg(person.code));
    return true;
}

bool PeopleDialog::leaveForm()
{
    if (!formChanged()) {
        return true;
    }
    QMessageBox question(QMessageBox::Question, tr("People"),
                         tr("Save the changes to this person?"),
                         QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
    const int answer = question.exec();
    if (answer == QMessageBox::Save) {
        return save();
    }
    if (answer == QMessageBox::Discard) {
        shown_.clear();
        formChanged(); // the form counts as unchanged from now on
        return true;
    }
    return false;
}

void PeopleDialog::reject()
{
    if (leaveForm()) {
        QDialog::reject();
    }
}

void PeopleDialog::backup()
{
    const QString folder = QFileDialog::getExistingDirectory(
        this, tr("Folder for the backup of %1").arg(current_.code));
    if (folder.isEmpty()) {
        return;
    }
    const QString written = store_->exportTo(current_.id, folder);
    theme::setTextColor(message_, written.isEmpty() ? theme::bad : theme::good);
    message_->setText(written.isEmpty() ? store_->lastError()
                                        : tr("Copied to %1").arg(QDir::toNativeSeparators(written)));
}

void PeopleDialog::remove()
{
    if (!busyPath_.isEmpty() && busyPath_.startsWith(store_->sessionsFolder(current_.id))) {
        theme::setTextColor(message_, theme::warning);
        message_->setText(tr("This person is being recorded. Stop the recording first."));
        return;
    }
    const int recordings = int(sessions_->sessions().size());
    const int files = int(store_->filesOf(current_.id).size());
    QMessageBox question(QMessageBox::Warning, tr("Delete person"),
                         tr("Delete %1 and %n recording(s)?", nullptr, recordings)
                             .arg(current_.code),
                         QMessageBox::Cancel, this);
    question.setInformativeText(tr("%n file(s) will be deleted from this computer. "
                                   "This cannot be undone.", nullptr, files));
    auto *confirm = question.addButton(tr("Delete person"), QMessageBox::DestructiveRole);
    question.setDefaultButton(QMessageBox::Cancel);
    question.exec();
    if (question.clickedButton() != confirm) {
        return;
    }
    const QString code = current_.code;
    if (!store_->remove(current_.id)) {
        theme::setTextColor(message_, theme::bad);
        message_->setText(store_->lastError());
        return;
    }
    current_ = {};
    shown_.clear();
    fillList({});
    theme::setTextColor(message_, theme::good);
    message_->setText(tr("Deleted %1.").arg(code));
}

void PeopleDialog::loadSessions()
{
    sessions_->setSessions(current_.id.isEmpty()
                               ? std::vector<SessionInfo>{}
                               : listSessions(store_->sessionsFolder(current_.id)));
    tabs_->setTabText(1, tr("Recordings (%1)").arg(sessions_->sessions().size()));
    updateProgress();
}

/** Range of motion per recording, oldest first. */
void PeopleDialog::updateProgress()
{
    ChartSpec spec;
    ChartSeries left{tr("Left range"), chart_colors::left, false, 2, false, {}, {}};
    ChartSeries right{tr("Right range"), chart_colors::right, false, 2, false, {}, {}};
    ChartSeries peakLeft{tr("Left peak"), chart_colors::left, true, 1.5, false, {}, {}};
    ChartSeries peakRight{tr("Right peak"), chart_colors::right, true, 1.5, false, {}, {}};
    const auto &all = sessions_->sessions();
    double number = 0;

    for (auto s = all.rbegin(); s != all.rend(); ++s) {
        if (!s->summary) {
            continue;
        }
        number++;
        const auto add = [number](ChartSeries &series, double value) {
            series.x.push_back(number);
            series.y.push_back(value);
        };
        add(left, s->summary->leg[KG_LEFT].rom);
        add(right, s->summary->leg[KG_RIGHT].rom);
        add(peakLeft, s->summary->leg[KG_LEFT].max);
        add(peakRight, s->summary->leg[KG_RIGHT].max);
    }
    spec.title = tr("Range of motion and largest flexion");
    spec.xLabel = tr("Recording, oldest first");
    spec.yLabel = tr("Degrees");
    // A line needs two recordings; a single one is shown as a point.
    left.points = right.points = peakLeft.points = peakRight.points = number < 2;
    spec.xRange = std::make_pair(number < 2 ? 0.0 : 1.0, std::max(2.0, number));
    spec.series = {left, right, peakLeft, peakRight};
    progress_->setSpec(spec);
    progressNote_->setText(
        number < 2 ? tr("The curve starts with the second recording of this person.")
                   : tr("From %1 to %2").arg(sessionDate(all.back().start),
                                             sessionDate(all.front().start)));
}
