/**
 * @file library_page.hpp
 * @brief The list of movements, and the chosen one with its figure.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_MOVEMENT_LIBRARY_PAGE_HPP
#define KG_DESKTOP_MOVEMENT_LIBRARY_PAGE_HPP

#include <QWidget>

#include "movement/movement_store.hpp"

class MovementFigure;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

class LibraryPage : public QWidget {
    Q_OBJECT

public:
    LibraryPage(MovementStore *store, const QString &characterFile, QWidget *parent = nullptr);

    /** Shows the store again, with this movement chosen if it is there. */
    void reload(const QString &id = QString());
    /** Id of the chosen movement, empty = none. */
    QString chosen() const;

signals:
    void tryRequested(const QString &id);
    void recordRequested();

private:
    void fillList();
    void showChosen();
    void editText();
    void removeChosen();
    void openFile();
    void saveFile();

    MovementStore *store_;
    QLineEdit *search_;
    QListWidget *list_;
    QLabel *problems_;
    MovementFigure *figure_;
    QLabel *name_;
    QLabel *description_;
    QLabel *facts_;
    QPushButton *try_;
    QPushButton *edit_;
    QPushButton *remove_;
    QPushButton *save_;
    QString fileFolder_; ///< Where the last file was opened or saved
};

#endif // KG_DESKTOP_MOVEMENT_LIBRARY_PAGE_HPP
