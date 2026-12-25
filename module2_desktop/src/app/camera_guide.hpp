/**
 * @file camera_guide.hpp
 * @brief Explains where the camera and the person have to be.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_APP_CAMERA_GUIDE_HPP
#define KG_DESKTOP_APP_CAMERA_GUIDE_HPP

#include <QDialog>

class CameraGuide : public QDialog {
    Q_OBJECT

public:
    explicit CameraGuide(QWidget *parent = nullptr);
};

#endif // KG_DESKTOP_APP_CAMERA_GUIDE_HPP
