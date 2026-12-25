/**
 * @file port_box.hpp
 * @brief A list that is filled again each time it is opened.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_APP_PORT_BOX_HPP
#define KG_DESKTOP_APP_PORT_BOX_HPP

#include <QComboBox>

class PortBox : public QComboBox {
    Q_OBJECT

public:
    using QComboBox::QComboBox;

    void showPopup() override
    {
        emit aboutToOpen();
        QComboBox::showPopup();
    }

signals:
    void aboutToOpen();
};

#endif // KG_DESKTOP_APP_PORT_BOX_HPP
