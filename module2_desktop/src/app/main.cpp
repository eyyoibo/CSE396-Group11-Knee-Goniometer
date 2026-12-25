/**
 * @file main.cpp
 * @brief Starts the desktop program.
 *
 * Options: --data FOLDER uses another folder for persons, recordings and
 * settings; --screenshot FILE [--seconds N] runs a measurement with the
 * simulated board and camera and saves a picture of the window.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QStandardPaths>
#include <QSurfaceFormat>
#include <QTimer>

#include "app/main_window.hpp"
#include "app/theme.hpp"
#include "view3d/figure3d_widget.hpp"

int main(int argc, char **argv)
{
    /* The 3D figures of the main and the movement window share their shaders. */
    QSurfaceFormat::setDefaultFormat(Figure3DWidget::requiredFormat());
    QApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QApplication app(argc, argv);
    QApplication::setApplicationName("Knee Goniometer");
    QApplication::setOrganizationName("CSE396 Group 11");

    QCommandLineParser parser;
    const QCommandLineOption data("data", "Folder for persons, recordings and settings.", "folder");
    const QCommandLineOption picture("screenshot", "Measure with the simulator, save a picture.",
                                     "file");
    const QCommandLineOption seconds("seconds", "Seconds until the picture.", "n", "8");
    const QCommandLineOption size("size", "Size of the window.", "WxH", "1280x760");
    parser.addHelpOption();
    parser.addOptions({data, picture, seconds, size});
    parser.process(app);

    theme::apply(app);
    MainWindow::Environment environment;
    environment.dataFolder =
        parser.isSet(data) ? QFileInfo(parser.value(data)).absoluteFilePath()
                           : QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (!QDir().mkpath(environment.dataFolder)) {
        QMessageBox::critical(nullptr, "Knee Goniometer",
                              MainWindow::tr("Cannot create the folder %1")
                                  .arg(QDir::toNativeSeparators(environment.dataFolder)));
        return 1;
    }
    environment.characterFile = ":/character.kgm";
    environment.openCamera = kg_vision::make_pose_stream;
    if (!parser.isSet(picture)) {
        environment.listCameras = [](int maxIndex) { return kg_vision::list_cameras(maxIndex); };
    }

    MainWindow window(environment);
    window.show();
    if (parser.isSet(picture)) {
        const QStringList wh = parser.value(size).split('x');
        window.resize(wh.value(0).toInt(), wh.value(1).toInt());
        window.measureWithSimulator();
        QTimer::singleShot(int(parser.value(seconds).toDouble() * 1000), &window, [&] {
            const bool saved = window.grab().save(parser.value(picture));
            window.setRecording(false);
            window.close();
            QApplication::exit(saved ? 0 : 1);
        });
    }
    return QApplication::exec();
}
